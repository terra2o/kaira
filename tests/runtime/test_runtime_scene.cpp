// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/runtime_scene.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <cmath>
#include <filesystem>
#include <iostream>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

bool approxEqual(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testInstantiateAndWorldTransforms()
{
    kaira::shared::Scene sharedScene;
    sharedScene.name = "Test Scene";

    auto &parent = sharedScene.createEntity("Parent");
    const auto parentId = parent.id;
    parent.transform.position = {10.0f, 20.0f};
    parent.transform.scale = {2.0f, 2.0f};

    auto &child = sharedScene.createEntity("Child", parentId);
    const auto childId = child.id;
    child.transform.position = {3.0f, -5.0f};

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.empty());
    CHECK(runtimeScene.instantiate(sharedScene));
    CHECK(!runtimeScene.empty());
    CHECK(runtimeScene.name() == "Test Scene");

    runtimeScene.updateWorldTransforms();

    const entt::entity childHandle = runtimeScene.findEntity(childId);
    CHECK(childHandle != entt::null);
    if (childHandle != entt::null) {
        const auto &wt = runtimeScene.registry().get<kaira::runtime::WorldTransformComponent>(childHandle);
        const glm::vec3 origin = wt.world * glm::vec3(0.0f, 0.0f, 1.0f);
        CHECK(approxEqual(origin.x, 16.0f));
        CHECK(approxEqual(origin.y, 10.0f));
    }

    runtimeScene.clear();
    CHECK(runtimeScene.empty());
    CHECK(runtimeScene.findEntity(parentId) == entt::null);
}

void testPrimaryCamera()
{
    kaira::shared::Scene sharedScene;
    auto &camEntity = sharedScene.createEntity("Main Camera");
    const auto camId = camEntity.id;
    camEntity.transform.position = {4.0f, -2.0f};

    kaira::shared::Camera2DComponent camComp;
    camComp.zoom = 2.0f;
    camComp.nearPlane = -5.0f;
    camComp.farPlane = 5.0f;
    camComp.primary = true;
    camEntity.setComponent(camComp);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(sharedScene));
    runtimeScene.updateWorldTransforms();

    CHECK(runtimeScene.findPrimaryCamera() == runtimeScene.findEntity(camId));

    const auto built = runtimeScene.buildPrimaryCamera(800.0f, 600.0f);
    CHECK(built.has_value());
    if (built.has_value()) {
        CHECK(approxEqual(built->position.x, 4.0f));
        CHECK(approxEqual(built->position.y, -2.0f));
        CHECK(approxEqual(built->zoom, 2.0f));
        CHECK(approxEqual(built->viewportWidth, 800.0f));
        CHECK(approxEqual(built->viewportHeight, 600.0f));
    }
}

void testSpriteTexturePathPreserved()
{
    kaira::shared::Scene sharedScene;
    auto &spriteEntity = sharedScene.createEntity("Sprite");
    const auto spriteId = spriteEntity.id;

    kaira::shared::SpriteComponent spriteComp;
    spriteComp.texturePath = "textures/player.png";
    spriteComp.size = {64.0f, 32.0f};
    spriteComp.layer = 3;
    spriteComp.flipX = true;
    spriteEntity.setComponent(spriteComp);

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(sharedScene));

    const auto handle = runtimeScene.findEntity(spriteId);
    CHECK(handle != entt::null);
    const auto *runtimeSprite = runtimeScene.registry().try_get<kaira::runtime::SpriteComponent>(handle);
    CHECK(runtimeSprite != nullptr);
    if (runtimeSprite != nullptr) {
        CHECK(runtimeSprite->texturePath == "textures/player.png");
        CHECK(approxEqual(runtimeSprite->size.x, 64.0f));
        CHECK(approxEqual(runtimeSprite->size.y, 32.0f));
        CHECK(runtimeSprite->layer == 3);
        CHECK(runtimeSprite->flipX);
    }
}

void testPrefabSpawnAndIdRemapping()
{
    kaira::shared::Scene base;
    auto &existing = base.createEntity("Existing");
    existing.transform.position = {1.0f, 1.0f};
    const auto existingId = existing.id;

    kaira::runtime::RuntimeScene runtimeScene;
    CHECK(runtimeScene.instantiate(base));

    kaira::shared::Scene prefab;
    const auto rootId = prefab.createEntity("BulletRoot").id;
    auto *rootPtr = prefab.findEntity(rootId);
    rootPtr->transform.position = {0.0f, 0.0f};
    const auto childId = prefab.createEntity("BulletChild", rootId).id;
    if (auto *childPtr = prefab.findEntity(childId)) {
        childPtr->transform.position = {2.0f, 0.0f};
    }

    rootPtr = prefab.findEntity(rootId);
    kaira::shared::SignalConnection conn;
    conn.signal = "hit";
    conn.target = childId;
    conn.method = "onHit";
    rootPtr->signalConnections.push_back(conn);

    kaira::shared::AnimationPlayerComponent player;
    kaira::shared::PropertyAnimationClip clip;
    clip.name = "pulse";
    clip.duration = 1.0;
    kaira::shared::PropertyAnimationTrack track;
    track.targetEntityId = childId;
    track.propertyPath = "sprite.visible";
    clip.tracks.push_back(track);
    player.clips.push_back(clip);
    rootPtr->setComponent(player);

    kaira::shared::Transform spawnTransform;
    spawnTransform.position = {10.0f, 5.0f};
    spawnTransform.rotation = 0.0f;

    const auto spawn1 = runtimeScene.instantiatePrefab(prefab, spawnTransform, true, existingId);
    const auto spawn2 = runtimeScene.instantiatePrefab(prefab, {{20.0f, 5.0f}, 0.0f, {1.0f, 1.0f}}, true);
    CHECK(spawn1.root != entt::null);
    CHECK(spawn2.root != entt::null);
    CHECK(spawn1.entities.size() == 2);
    CHECK(spawn2.entities.size() == 2);

    const auto &reg = runtimeScene.registry();
    const auto root1Id = reg.get<kaira::runtime::IdComponent>(spawn1.root).id;
    const auto root2Id = reg.get<kaira::runtime::IdComponent>(spawn2.root).id;
    CHECK(root1Id != existingId);
    CHECK(root2Id != root1Id);
    CHECK(reg.get<kaira::runtime::HierarchyComponent>(spawn1.root).parent == existingId);
    CHECK(reg.get<kaira::runtime::HierarchyComponent>(spawn2.root).parent == kaira::shared::kInvalidEntityId);

    const entt::entity child1 = spawn1.entities[1];
    const auto child1Id = reg.get<kaira::runtime::IdComponent>(child1).id;
    CHECK(reg.get<kaira::runtime::HierarchyComponent>(child1).parent == root1Id);

    const auto &sig1 = reg.get<kaira::runtime::SignalConnectionsComponent>(spawn1.root);
    CHECK(sig1.connections.size() == 1);
    CHECK(sig1.connections[0].target == child1Id);

    const auto &player1 = reg.get<kaira::runtime::AnimationPlayerComponent>(spawn1.root);
    CHECK(player1.clips.size() == 1);
    CHECK(player1.clips[0].tracks.size() == 1);
    CHECK(player1.clips[0].tracks[0].targetEntityId == child1Id);

    const auto &child1World = reg.get<kaira::runtime::WorldTransformComponent>(child1).world;
    // existing (1,1) + root1 local (10,5) + child1 local (2,0) = (13,6)
    CHECK(approxEqual(child1World[2][0], 13.0f));
    CHECK(approxEqual(child1World[2][1], 6.0f));

    const auto subtree = runtimeScene.collectSubtree(spawn1.root);
    CHECK(subtree.size() == 2);
    const auto removedIds = runtimeScene.destroyEntitySubtree(spawn1.root);
    CHECK(removedIds.size() == 2);
    CHECK(runtimeScene.findEntity(root1Id) == entt::null);
    CHECK(runtimeScene.findEntity(child1Id) == entt::null);
    CHECK(runtimeScene.findEntity(existingId) != entt::null);
    CHECK(runtimeScene.findEntity(root2Id) != entt::null);
}

void testPrefabSpawnFromFileNested()
{
    namespace fs = std::filesystem;
    const fs::path tempDir = fs::temp_directory_path() / "kaira_test_prefab_nested";
    std::error_code ec;
    fs::remove_all(tempDir, ec);
    fs::create_directories(tempDir, ec);

    kaira::shared::Scene leaf;
    auto &leafEntity = leaf.createEntity("Leaf");
    leafEntity.transform.position = {3.0f, 0.0f};
    CHECK(kaira::shared::saveScene(leaf, (tempDir / "leaf.kscene").string()).ok);

    kaira::shared::Scene parent;
    auto &parentRoot = parent.createEntity("PrefabRoot");
    kaira::shared::SceneInstanceComponent inst;
    inst.scenePath = "leaf.kscene";
    parentRoot.setComponent(inst);
    CHECK(kaira::shared::saveScene(parent, (tempDir / "prefab.kscene").string()).ok);

    kaira::runtime::RuntimeScene runtimeScene;
    std::string error;
    const auto spawned = runtimeScene.instantiatePrefabFromFile((tempDir / "prefab.kscene").string(),
                                                                {{5.0f, 4.0f}, 0.0f, {1.0f, 1.0f}},
                                                                true,
                                                                kaira::shared::kInvalidEntityId,
                                                                &error);
    CHECK(spawned.root != entt::null);
    CHECK(spawned.entities.size() == 2);

    const auto &rootWorld = runtimeScene.registry().get<kaira::runtime::WorldTransformComponent>(spawned.root).world;
    CHECK(approxEqual(rootWorld[2][0], 5.0f));
    CHECK(approxEqual(rootWorld[2][1], 4.0f));

    fs::remove_all(tempDir, ec);
}

} // namespace

int main()
{
    testInstantiateAndWorldTransforms();
    testPrimaryCamera();
    testSpriteTexturePathPreserved();
    testPrefabSpawnAndIdRemapping();
    testPrefabSpawnFromFileNested();
    return g_failures == 0 ? 0 : 1;
}
