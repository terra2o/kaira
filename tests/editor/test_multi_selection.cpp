// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "componentdescriptors.h"
#include "componentregistry.h"
#include "selectionutils.h"
#include "undocommands.h"

#include <kaira/shared/scene.hpp>

#include <QCoreApplication>
#include <QUndoStack>

#include <cmath>
#include <iostream>
#include <vector>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

bool near(float a, float b, float eps = 1e-4f)
{
    return std::abs(a - b) <= eps;
}

void testNormalizeSelection()
{
    const auto normalized = SelectionUtils::normalizeSelection({0, 2, 1, 2, 0, 3, 1});
    check(normalized == std::vector<kaira::shared::EntityId>{2, 1, 3}, "normalizeSelection should drop invalid ids and duplicates while preserving order");
}

void testFilterTopLevelEntities()
{
    kaira::shared::Scene scene;
    const auto parentId = scene.createEntity("Parent").id;
    const auto childId = scene.createEntity("Child", parentId).id;
    const auto grandChildId = scene.createEntity("GrandChild", childId).id;
    const auto siblingId = scene.createEntity("Sibling").id;

    check(SelectionUtils::isDescendantOf(scene, grandChildId, parentId), "grandchild should descend from parent");
    check(!SelectionUtils::isDescendantOf(scene, parentId, childId), "parent should not descend from child");
    check(!SelectionUtils::isDescendantOf(scene, parentId, parentId), "entity should not descend from itself");

    const auto filtered = SelectionUtils::filterTopLevelEntities(scene, {parentId, childId, grandChildId, siblingId, 999});
    check(filtered == std::vector<kaira::shared::EntityId>{parentId, siblingId},
          "filterTopLevelEntities should keep only top-level existing selected entities");
}

void testSetTransformsCommandMerge()
{
    kaira::shared::Scene scene;
    const auto idA = scene.createEntity("A").id;
    const auto idB = scene.createEntity("B").id;

    kaira::shared::Transform2D tA0{};
    tA0.position = {1.0f, 2.0f};
    kaira::shared::Transform2D tB0{};
    tB0.position = {3.0f, 4.0f};
    scene.findEntity(idA)->transform = tA0;
    scene.findEntity(idB)->transform = tB0;

    kaira::shared::Transform2D tA1 = tA0;
    tA1.position.x = 10.0f;
    kaira::shared::Transform2D tB1 = tB0;
    tB1.position.x = 10.0f;

    kaira::shared::Transform2D tA2 = tA1;
    tA2.position.x = 25.0f;
    kaira::shared::Transform2D tB2 = tB1;
    tB2.position.x = 25.0f;

    QUndoStack stack;
    stack.push(new SetTransformsCommand(&scene, {{idA, tA0, tA1}, {idB, tB0, tB1}}, QStringLiteral("Change Position X"), nullptr));
    stack.push(new SetTransformsCommand(&scene, {{idA, tA1, tA2}, {idB, tB1, tB2}}, QStringLiteral("Change Position X"), nullptr));

    check(stack.count() == 1, "consecutive SetTransformsCommand edits on same ids and label should merge");
    check(near(scene.findEntity(idA)->transform.position.x, 25.0f) && near(scene.findEntity(idB)->transform.position.x, 25.0f),
          "merged redo should apply latest x");
    check(near(scene.findEntity(idA)->transform.position.y, 2.0f) && near(scene.findEntity(idB)->transform.position.y, 4.0f),
          "merged transform edit should preserve untouched y");

    // different label must not merge
    kaira::shared::Transform2D tA3 = tA2;
    tA3.position.y = 9.0f;
    kaira::shared::Transform2D tB3 = tB2;
    tB3.position.y = 9.0f;
    stack.push(new SetTransformsCommand(&scene, {{idA, tA2, tA3}, {idB, tB2, tB3}}, QStringLiteral("Change Position Y"), nullptr));
    check(stack.count() == 2, "SetTransformsCommand with different label should not merge");

    stack.undo();
    check(near(scene.findEntity(idA)->transform.position.y, 2.0f) && near(scene.findEntity(idB)->transform.position.y, 4.0f), "undo should restore y");
    stack.undo();
    check(near(scene.findEntity(idA)->transform.position.x, 1.0f) && near(scene.findEntity(idB)->transform.position.x, 3.0f), "undo should restore original x");

    // non-merging commands (used by committed gizmo drags) must stay separate even with identical label and ids
    QUndoStack gizmoStack;
    gizmoStack.push(new SetTransformsCommand(&scene, {{idA, tA0, tA1}, {idB, tB0, tB1}}, QStringLiteral("Change Transform (2 Entities)"), nullptr, false));
    gizmoStack.push(new SetTransformsCommand(&scene, {{idA, tA1, tA2}, {idB, tB1, tB2}}, QStringLiteral("Change Transform (2 Entities)"), nullptr, false));
    check(gizmoStack.count() == 2, "SetTransformsCommand with allowMerge=false should not merge consecutive drags");
    gizmoStack.undo();
    check(near(scene.findEntity(idA)->transform.position.x, 10.0f) && near(scene.findEntity(idB)->transform.position.x, 10.0f),
          "undo of second non-merging drag should restore intermediate transform");
    gizmoStack.undo();
    check(near(scene.findEntity(idA)->transform.position.x, 1.0f) && near(scene.findEntity(idB)->transform.position.x, 3.0f),
          "undo of first non-merging drag should restore original transform");
}

void testSetScriptBatchCommand()
{
    kaira::shared::Scene scene;
    const auto idA = scene.createEntity("A").id;
    const auto idB = scene.createEntity("B").id;
    scene.findEntity(idA)->setComponent(kaira::shared::ScriptComponent{"old.lua"});

    QUndoStack stack;
    stack.push(new SetScriptBatchCommand(&scene, {{idA, "old.lua", "shared.lua"}, {idB, "", "shared.lua"}}, QStringLiteral("Set Script"), nullptr));
    check(scene.findEntity(idA)->getComponent<kaira::shared::ScriptComponent>()->scriptPath == "shared.lua"
              && scene.findEntity(idB)->getComponent<kaira::shared::ScriptComponent>()->scriptPath == "shared.lua",
          "SetScriptBatchCommand should assign script to all target entities");

    stack.undo();
    check(scene.findEntity(idA)->getComponent<kaira::shared::ScriptComponent>()->scriptPath == "old.lua"
              && !scene.findEntity(idB)->hasComponent<kaira::shared::ScriptComponent>(),
          "undo SetScriptBatchCommand should restore prior script and remove newly added script");
}

void testFlagsAndComponentBatch()
{
    kaira::shared::Scene scene;
    const auto idA = scene.createEntity("A").id;
    const auto idB = scene.createEntity("B").id;
    scene.findEntity(idA)->visible = true;
    scene.findEntity(idA)->enabled = true;
    scene.findEntity(idB)->visible = false;
    scene.findEntity(idB)->enabled = false;

    kaira::shared::SpriteComponent spriteA{};
    spriteA.texturePath = "a.png";
    spriteA.layer = 1;
    kaira::shared::SpriteComponent spriteB{};
    spriteB.texturePath = "b.png";
    spriteB.layer = 3;
    scene.findEntity(idA)->setComponent(spriteA);
    scene.findEntity(idB)->setComponent(spriteB);

    QUndoStack stack;
    stack.push(new SetEntityFlagsBatchCommand(&scene,
                                              {{idA, true, true, true, true}, {idB, false, false, true, false}},
                                              QStringLiteral("Toggle Visibility"),
                                              nullptr));
    check(scene.findEntity(idA)->visible && scene.findEntity(idA)->enabled, "entity A flags should remain intact");
    check(scene.findEntity(idB)->visible && !scene.findEntity(idB)->enabled, "entity B should update visible while preserving enabled");

    kaira::shared::SpriteComponent nextA = spriteA;
    nextA.layer = 7;
    kaira::shared::SpriteComponent nextB = spriteB;
    nextB.layer = 7;
    stack.push(new SetComponentBatchCommand<kaira::shared::SpriteComponent>(&scene,
                                                                            {{idA, spriteA, nextA}, {idB, spriteB, nextB}},
                                                                            QStringLiteral("Edit Sprite"),
                                                                            nullptr));
    check(scene.findEntity(idA)->getComponent<kaira::shared::SpriteComponent>()->layer == 7
              && scene.findEntity(idB)->getComponent<kaira::shared::SpriteComponent>()->layer == 7,
          "batch sprite edit should update layer on both entities");
    check(scene.findEntity(idA)->getComponent<kaira::shared::SpriteComponent>()->texturePath == "a.png"
              && scene.findEntity(idB)->getComponent<kaira::shared::SpriteComponent>()->texturePath == "b.png",
          "batch sprite edit should preserve each entity's texturePath");

    stack.undo();
    check(scene.findEntity(idA)->getComponent<kaira::shared::SpriteComponent>()->layer == 1
              && scene.findEntity(idB)->getComponent<kaira::shared::SpriteComponent>()->layer == 3,
          "undo should restore each entity's original layer");

    stack.undo();
    check(!scene.findEntity(idB)->visible && !scene.findEntity(idB)->enabled, "undo should restore entity B original flags");
}

void testDeleteEntitiesCommand()
{
    kaira::shared::Scene scene;
    const auto parentId = scene.createEntity("Parent").id;
    const auto childId = scene.createEntity("Child", parentId).id;
    const auto otherId = scene.createEntity("Other").id;

    QUndoStack stack;
    stack.push(new DeleteEntitiesCommand(&scene, {parentId, childId}, nullptr));
    check(scene.entities.size() == 1 && scene.entities.front().id == otherId, "delete should remove parent subtree without affecting unrelated entities");

    stack.undo();
    check(scene.entities.size() == 3, "undo delete should restore parent and child once without duplicates");
    check(scene.findEntity(parentId) != nullptr && scene.findEntity(childId) != nullptr && scene.findEntity(childId)->parent == parentId,
          "restored hierarchy links should match original scene");
}

void testReparentEntitiesCommand()
{
    kaira::shared::Scene scene;
    const auto newParentId = scene.createEntity("NewParent").id;
    const auto idA = scene.createEntity("A").id;
    const auto idB = scene.createEntity("B").id;

    kaira::shared::Transform2D oldA{};
    oldA.position = {2.0f, 3.0f};
    kaira::shared::Transform2D newA{};
    newA.position = {1.0f, 1.0f};
    kaira::shared::Transform2D oldB{};
    oldB.position = {5.0f, 6.0f};
    kaira::shared::Transform2D newB{};
    newB.position = {4.0f, 4.0f};
    scene.findEntity(idA)->transform = oldA;
    scene.findEntity(idB)->transform = oldB;

    QUndoStack stack;
    stack.push(new ReparentEntitiesCommand(
        &scene,
        {
            {idA, kaira::shared::kInvalidEntityId, newParentId, idB, kaira::shared::kInvalidEntityId, oldA, newA},
            {idB, kaira::shared::kInvalidEntityId, newParentId, kaira::shared::kInvalidEntityId, kaira::shared::kInvalidEntityId, oldB, newB},
        },
        nullptr));

    check(scene.findEntity(idA)->parent == newParentId && scene.findEntity(idB)->parent == newParentId, "redo should reparent both entities");
    check(near(scene.findEntity(idA)->transform.position.x, 1.0f) && near(scene.findEntity(idB)->transform.position.x, 4.0f),
          "redo should apply new transforms");

    stack.undo();
    check(scene.findEntity(idA)->parent == kaira::shared::kInvalidEntityId && scene.findEntity(idB)->parent == kaira::shared::kInvalidEntityId,
          "undo should restore original parents");
    check(near(scene.findEntity(idA)->transform.position.x, 2.0f) && near(scene.findEntity(idB)->transform.position.x, 5.0f),
          "undo should restore original transforms");

    // verify sibling order is preserved on redo and undo when entries are ordered by scene position
    kaira::shared::Scene orderScene;
    const auto sA = orderScene.createEntity("A").id;
    const auto sB = orderScene.createEntity("B").id;
    const auto sC = orderScene.createEntity("C").id;
    const auto sD = orderScene.createEntity("D").id;
    const kaira::shared::Transform2D identity{};
    QUndoStack orderStack;
    orderStack.push(new ReparentEntitiesCommand(
        &orderScene,
        {
            {sA, kaira::shared::kInvalidEntityId, kaira::shared::kInvalidEntityId, sB, kaira::shared::kInvalidEntityId, identity, identity},
            {sB, kaira::shared::kInvalidEntityId, kaira::shared::kInvalidEntityId, sC, kaira::shared::kInvalidEntityId, identity, identity},
        },
        nullptr));
    check(orderScene.entities[0].id == sC && orderScene.entities[1].id == sD && orderScene.entities[2].id == sA && orderScene.entities[3].id == sB,
          "redo should keep moved siblings in order [C, D, A, B]");
    orderStack.undo();
    check(orderScene.entities[0].id == sA && orderScene.entities[1].id == sB && orderScene.entities[2].id == sC && orderScene.entities[3].id == sD,
          "undo should restore original sibling order [A, B, C, D]");
}

void testComponentDescriptors()
{
    // verify descriptor tables round-trip representative field types without drifting from component structs
    kaira::shared::Area2DComponent area{};
    const auto areaFields = ComponentDescriptors::area2D();
    check(areaFields.size() == 2 && areaFields[0].kind == PropertyKind::Bool, "area2D descriptor should expose two bool fields");
    areaFields[0].setBool(area, false);
    check(!area.monitoring && !areaFields[0].getBool(area), "area2D bool descriptor should read and write monitoring");

    kaira::shared::CharacterBody2DComponent cb{};
    const auto cbFields = ComponentDescriptors::characterBody2D();
    check(cbFields.size() == 8 && cbFields[0].kind == PropertyKind::Enum && cbFields[1].kind == PropertyKind::Vec2,
          "characterBody2D descriptor should start with enum motionMode and vec2 upDirection");
    cbFields[0].setInt(cb, static_cast<int>(kaira::shared::CharacterBody2DMotionMode::Floating));
    check(cb.motionMode == kaira::shared::CharacterBody2DMotionMode::Floating, "enum descriptor should update motionMode");
    cbFields[1].setVec2(cb, {0.5f, -0.5f});
    check(near(cb.upDirection.x, 0.5f) && near(cb.upDirection.y, -0.5f), "vec2 descriptor should update upDirection");

    kaira::shared::RigidBody2DComponent rb{};
    const auto rbFields = ComponentDescriptors::rigidBody2D();
    check(rbFields.size() == 10, "rigidBody2D descriptor should expose all 10 fields");
    rbFields[1].setFloat(rb, 4.5f);
    check(near(rb.mass, 4.5f) && near(rbFields[1].getFloat(rb), 4.5f), "float descriptor should read and write mass");

    kaira::shared::AudioSourceComponent audio{};
    const auto audioFields = ComponentDescriptors::audioSource();
    check(audioFields.size() == 5 && audioFields[0].kind == PropertyKind::AssetPath, "audioSource descriptor should expose assetPath first");
    audioFields[0].setString(audio, "audio/jump.wav");
    check(audio.audioPath == "audio/jump.wav", "assetPath descriptor should update audioPath");

    kaira::shared::PointLight2DComponent light{};
    const auto lightFields = ComponentDescriptors::pointLight2D();
    check(lightFields.size() == 6 && lightFields[2].kind == PropertyKind::ColorRgb, "pointLight2D descriptor should expose colorRgb field");
    lightFields[2].setColor(light, {0.2f, 0.4f, 0.8f, 1.0f});
    check(near(light.color.x, 0.2f) && near(light.color.y, 0.4f) && near(light.color.z, 0.8f), "color descriptor should update light color");

    check(ComponentDescriptors::staticBody2D().size() == 4, "staticBody2D descriptor should expose 4 fields");
    check(ComponentDescriptors::animatableBody2D().size() == 3, "animatableBody2D descriptor should expose 3 fields");
    check(ComponentDescriptors::directionalLight2D().size() == 3, "directionalLight2D descriptor should expose 3 fields");
}

void testComponentRegistry()
{
    const auto registry = ComponentRegistry::entries();
    check(registry.size() == 18, "component registry should list all 18 built-in components");

    int bodyCount = 0;
    for (const auto &entry : registry) {
        if (entry.isPhysicsBody) {
            ++bodyCount;
        }
    }
    check(bodyCount == 5, "component registry should mark exactly 5 mutually exclusive physics body types");

    kaira::shared::Scene scene;
    const auto idA = scene.createEntity("A").id;
    const auto idB = scene.createEntity("B").id;
    scene.findEntity(idA)->setComponent(kaira::shared::StaticBody2DComponent{});

    check(ComponentRegistry::hasPhysicsBody(*scene.findEntity(idA)), "entity A with StaticBody2D should report hasPhysicsBody");
    check(!ComponentRegistry::hasPhysicsBody(*scene.findEntity(idB)), "entity B without body should not report hasPhysicsBody");

    const auto rbIt = std::find_if(registry.begin(), registry.end(), [](const auto &entry) {
        return entry.label == QStringLiteral("Rigid Body 2D");
    });
    check(rbIt != registry.end() && static_cast<bool>(rbIt->add), "registry should contain Rigid Body 2D with an add callback");

    QUndoStack stack;
    rbIt->add(&scene, &stack, {idA, idB}, nullptr, nullptr);
    check(!scene.findEntity(idA)->hasComponent<kaira::shared::RigidBody2DComponent>(),
          "registry add should skip entity A because it already has a physics body");
    check(scene.findEntity(idB)->hasComponent<kaira::shared::RigidBody2DComponent>(), "registry add should attach RigidBody2D to eligible entity B");
    stack.undo();
    check(!scene.findEntity(idB)->hasComponent<kaira::shared::RigidBody2DComponent>(), "undo should remove RigidBody2D from entity B");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    testNormalizeSelection();
    testFilterTopLevelEntities();
    testSetTransformsCommandMerge();
    testSetScriptBatchCommand();
    testFlagsAndComponentBatch();
    testDeleteEntitiesCommand();
    testReparentEntitiesCommand();
    testComponentDescriptors();
    testComponentRegistry();

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    return 0;
}
