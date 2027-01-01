// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/shared/scene_resolver.hpp>

#include <cmath>
#include <iostream>
#include <string>
#include <unordered_map>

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

bool approxEqual(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

kaira::shared::SceneLoadCallback makeMapLoader(const std::unordered_map<std::string, kaira::shared::Scene> &scenes)
{
    return [&scenes](const std::string &path, kaira::shared::Scene &outScene) -> kaira::shared::SceneIoResult {
        const auto it = scenes.find(path);
        if (it == scenes.end()) {
            return {false, "scene not found: " + path};
        }
        outScene = it->second;
        return {true, {}};
    };
}

void testNestedResolutionAndOverrideLayering()
{
    kaira::shared::Scene leaf;
    leaf.name = "Leaf";
    auto &leafSpriteEntity = leaf.createEntity("LeafSprite");
    kaira::shared::SpriteComponent leafSprite;
    leafSprite.color = {0.1f, 0.2f, 0.3f, 1.0f};
    leafSprite.layer = 1;
    leafSpriteEntity.setComponent(leafSprite);
    kaira::shared::ScriptComponent leafScript;
    leafScript.scriptPath = "scripts/leaf.lua";
    leafScript.properties.push_back({"moveSpeed", 100.0f});
    leafScript.properties.push_back({"label", std::string{"LeafLabel"}});
    leafSpriteEntity.setComponent(leafScript);
    const auto leafId = leafSpriteEntity.id;

    kaira::shared::Scene mid;
    mid.name = "Mid";
    auto &midInst = mid.createEntity("LeafInstance");
    kaira::shared::SceneInstanceComponent midRef;
    midRef.scenePath = "leaf.kscene";
    kaira::shared::EntityOverride midOv;
    midOv.targetPath = {leafId};
    midOv.properties.push_back({"sprite.layer", 5});
    midOv.properties.push_back({"name", std::string{"MidName"}});
    midOv.properties.push_back({"script.moveSpeed", 200.0f});
    midRef.overrides.push_back(midOv);
    midInst.setComponent(midRef);
    const auto midInstId = midInst.id;

    kaira::shared::Scene root;
    root.name = "Root";
    auto &rootInst = root.createEntity("MidInstance");
    kaira::shared::SceneInstanceComponent rootRef;
    rootRef.scenePath = "mid.kscene";
    kaira::shared::EntityOverride rootOv;
    rootOv.targetPath = {midInstId, leafId};
    rootOv.properties.push_back({"sprite.layer", 9});
    rootOv.properties.push_back({"script.moveSpeed", 350.0f});
    rootRef.overrides.push_back(rootOv);
    rootInst.setComponent(rootRef);

    const std::unordered_map<std::string, kaira::shared::Scene> scenes{
        {"leaf.kscene", leaf},
        {"mid.kscene", mid},
    };

    const auto res = kaira::shared::resolveScene(root, makeMapLoader(scenes), "root.kscene");
    CHECK(res.ok);
    CHECK(res.resolved.scene.entities.size() == 3);

    bool foundLeaf = false;
    for (const auto &entity : res.resolved.scene.entities) {
        const auto *sprite = entity.getComponent<kaira::shared::SpriteComponent>();
        if (sprite != nullptr) {
            foundLeaf = true;
            // outer override wins on layer, inner override preserved on name
            CHECK(sprite->layer == 9);
            CHECK(entity.name == "MidName");
            CHECK(approxEqual(sprite->color.x, 0.1f));

            const auto *script = entity.getComponent<kaira::shared::ScriptComponent>();
            CHECK(script != nullptr);
            if (script != nullptr) {
                CHECK(script->properties.size() == 2);
                float resolvedSpeed = 0.0f;
                std::string resolvedLabel;
                for (const auto &prop : script->properties) {
                    if (prop.name == "moveSpeed") {
                        resolvedSpeed = std::get<float>(prop.value);
                    } else if (prop.name == "label") {
                        resolvedLabel = std::get<std::string>(prop.value);
                    }
                }
                CHECK(approxEqual(resolvedSpeed, 350.0f));
                CHECK(resolvedLabel == "LeafLabel");
            }
        }
    }
    CHECK(foundLeaf);
}

void testCycleDetection()
{
    kaira::shared::Scene sceneA;
    auto &aInst = sceneA.createEntity("ToB");
    kaira::shared::SceneInstanceComponent toB;
    toB.scenePath = "b.kscene";
    aInst.setComponent(toB);

    kaira::shared::Scene sceneB;
    auto &bInst = sceneB.createEntity("ToA");
    kaira::shared::SceneInstanceComponent toA;
    toA.scenePath = "a.kscene";
    bInst.setComponent(toA);

    const std::unordered_map<std::string, kaira::shared::Scene> scenes{
        {"a.kscene", sceneA},
        {"b.kscene", sceneB},
    };

    const auto res = kaira::shared::resolveScene(sceneA, makeMapLoader(scenes), "a.kscene");
    CHECK(!res.ok);
}

void testSignalConnectionRemapping()
{
    kaira::shared::Scene subScene;
    auto &pad = subScene.createEntity("Pad");
    const auto padId = pad.id;
    auto &door = subScene.createEntity("Door");
    const auto doorId = door.id;
    auto *padEntity = subScene.findEntity(padId);
    padEntity->signalConnections.push_back(kaira::shared::SignalConnection{
        .signal = "body_entered",
        .target = doorId,
        .method = "openDoor",
        .oneShot = false,
    });
    // dangling target outside sub-scene must be dropped during expansion
    padEntity->signalConnections.push_back(kaira::shared::SignalConnection{
        .signal = "body_exited",
        .target = 9999,
        .method = "closeDoor",
        .oneShot = false,
    });

    kaira::shared::Scene root;
    auto &rootFiller = root.createEntity("RootFiller");
    (void)rootFiller;
    auto &inst = root.createEntity("RoomInstance");
    kaira::shared::SceneInstanceComponent sc;
    sc.scenePath = "room.kscene";
    inst.setComponent(sc);

    const std::unordered_map<std::string, kaira::shared::Scene> scenes{
        {"room.kscene", subScene},
    };

    const auto res = kaira::shared::resolveScene(root, makeMapLoader(scenes));
    CHECK(res.ok);

    const kaira::shared::Entity *resolvedPad = nullptr;
    const kaira::shared::Entity *resolvedDoor = nullptr;
    for (const auto &entity : res.resolved.scene.entities) {
        if (entity.name == "Pad") {
            resolvedPad = &entity;
        } else if (entity.name == "Door") {
            resolvedDoor = &entity;
        }
    }
    CHECK(resolvedPad != nullptr && resolvedDoor != nullptr);
    if (resolvedPad != nullptr && resolvedDoor != nullptr) {
        CHECK(resolvedPad->signalConnections.size() == 1);
        if (resolvedPad->signalConnections.size() == 1) {
            const auto &c = resolvedPad->signalConnections[0];
            CHECK(c.signal == "body_entered");
            CHECK(c.target == resolvedDoor->id);
            CHECK(c.method == "openDoor");
        }
    }
}

void testAnimatedSprite2DOverrides()
{
    kaira::shared::Scene subScene;
    auto &hero = subScene.createEntity("Hero");
    kaira::shared::AnimatedSprite2DComponent anim;
    anim.columns = 2;
    anim.rows = 1;
    anim.defaultClip = "idle";
    anim.autoplay = false;
    hero.setComponent(anim);
    const auto heroId = hero.id;

    kaira::shared::Scene root;
    auto &inst = root.createEntity("HeroInstance");
    kaira::shared::SceneInstanceComponent ref;
    ref.scenePath = "hero.kscene";
    kaira::shared::EntityOverride ov;
    ov.targetPath = {heroId};
    ov.properties.push_back({"animated_sprite2d.columns", 4});
    ov.properties.push_back({"animated_sprite2d.rows", 2});
    ov.properties.push_back({"animated_sprite2d.defaultClip", std::string{"run"}});
    ov.properties.push_back({"animated_sprite2d.autoplay", true});
    ref.overrides.push_back(ov);
    inst.setComponent(ref);

    const std::unordered_map<std::string, kaira::shared::Scene> scenes{
        {"hero.kscene", subScene},
    };
    const auto res = kaira::shared::resolveScene(root, makeMapLoader(scenes), "root.kscene");
    CHECK(res.ok);

    bool found = false;
    for (const auto &entity : res.resolved.scene.entities) {
        if (const auto *resolvedAnim = entity.getComponent<kaira::shared::AnimatedSprite2DComponent>()) {
            found = true;
            CHECK(resolvedAnim->columns == 4);
            CHECK(resolvedAnim->rows == 2);
            CHECK(resolvedAnim->defaultClip == "run");
            CHECK(resolvedAnim->autoplay);
        }
    }
    CHECK(found);
}

void testAnimationPlayerTrackRemappingAndOverrides()
{
    kaira::shared::Scene subScene;
    auto &subRoot = subScene.createEntity("DoorRoot");
    const auto subRootId = subRoot.id;
    auto &subGlow = subScene.createEntity("Glow", subRootId);
    const auto subGlowId = subGlow.id;

    kaira::shared::AnimationPlayerComponent player;
    player.defaultClip = "open";
    player.autoplay = true;

    kaira::shared::PropertyAnimationClip clip;
    clip.name = "open";
    clip.duration = 1.0f;
    clip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "pos",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, kaira::shared::Vec2{0.0f, 0.0f}}},
    });
    clip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = subGlowId,
        .propertyPath = "sprite.visible",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Step,
        .keyframes = {{0.0f, true}},
    });
    clip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 99999,
        .propertyPath = "rot",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, 1.0f}},
    });
    player.clips.push_back(std::move(clip));
    subScene.findEntity(subRootId)->setComponent(std::move(player));

    kaira::shared::Scene rootScene;
    auto &inst = rootScene.createEntity("DoorInstance");
    kaira::shared::SceneInstanceComponent instanceComp;
    instanceComp.scenePath = "door.kscene";
    instanceComp.overrides.push_back(kaira::shared::EntityOverride{
        .targetPath = {subRootId},
        .properties =
            {
                {"animation_player.defaultClip", std::string("idle")},
                {"animation_player.autoplay", false},
            },
    });
    inst.setComponent(std::move(instanceComp));

    const auto res = kaira::shared::resolveScene(rootScene, [&](const std::string &path, kaira::shared::Scene &out) -> kaira::shared::SceneIoResult {
        if (path == "door.kscene") {
            out = subScene;
            return {true, {}};
        }
        return {false, "missing"};
    });
    check(res.ok, "resolveScene with AnimationPlayer succeeds", __LINE__);

    kaira::shared::EntityId resolvedRootId = kaira::shared::kInvalidEntityId;
    kaira::shared::EntityId resolvedGlowId = kaira::shared::kInvalidEntityId;
    for (const auto &entity : res.resolved.scene.entities) {
        if (entity.name == "DoorRoot") {
            resolvedRootId = entity.id;
        } else if (entity.name == "Glow") {
            resolvedGlowId = entity.id;
        }
    }
    check(resolvedRootId != kaira::shared::kInvalidEntityId && resolvedGlowId != kaira::shared::kInvalidEntityId, "resolved DoorRoot and Glow exist", __LINE__);

    const auto *resolvedRoot = res.resolved.scene.findEntity(resolvedRootId);
    const auto *resolvedPlayer = resolvedRoot ? resolvedRoot->getComponent<kaira::shared::AnimationPlayerComponent>() : nullptr;
    check(resolvedPlayer != nullptr, "resolved AnimationPlayerComponent exists", __LINE__);
    if (resolvedPlayer == nullptr) {
        return;
    }
    check(resolvedPlayer->defaultClip == "idle" && !resolvedPlayer->autoplay, "animation_player overrides applied", __LINE__);
    check(resolvedPlayer->clips.size() == 1 && resolvedPlayer->clips[0].tracks.size() == 2, "dangling track dropped and valid tracks kept", __LINE__);
    check(resolvedPlayer->clips[0].tracks[0].targetEntityId == 0, "owner track kept as 0", __LINE__);
    check(resolvedPlayer->clips[0].tracks[1].targetEntityId == resolvedGlowId, "child track targetEntityId remapped", __LINE__);
}

void testStructuralOverrides()
{
    kaira::shared::Scene prefab;
    auto &root = prefab.createEntity("Prop");
    kaira::shared::AudioSourceComponent audio;
    audio.audioPath = "sfx/hum.wav";
    root.setComponent(audio);

    kaira::shared::Scene mainScene;
    auto &instEntity = mainScene.createEntity("PropInstance");
    kaira::shared::SceneInstanceComponent instance;
    instance.scenePath = "prop.kscene";

    kaira::shared::EntityOverride entityOverride;
    entityOverride.targetPath = {root.id};
    entityOverride.removedComponents.push_back("audio_source");
    kaira::shared::SpriteComponent sprite;
    sprite.layer = 1;
    entityOverride.addedComponents.push_back(sprite);
    entityOverride.properties.push_back({"sprite.layer", 7});
    instance.overrides.push_back(std::move(entityOverride));
    instEntity.setComponent(std::move(instance));

    const auto loader = [&prefab](const std::string &path, kaira::shared::Scene &outScene) -> kaira::shared::SceneIoResult {
        if (path == "prop.kscene") {
            outScene = prefab;
            return {true, {}};
        }
        return {false, "missing: " + path};
    };

    const auto res = kaira::shared::resolveScene(mainScene, loader, "main.kscene");
    check(res.ok, "structural override resolve succeeds", __LINE__);
    if (!res.ok) {
        return;
    }

    const kaira::shared::Entity *resolvedProp = nullptr;
    for (const auto &entity : res.resolved.scene.entities) {
        if (entity.name == "Prop") {
            resolvedProp = &entity;
            break;
        }
    }
    check(resolvedProp != nullptr, "resolved Prop exists", __LINE__);
    if (resolvedProp == nullptr) {
        return;
    }
    check(!resolvedProp->hasComponent<kaira::shared::AudioSourceComponent>(), "audio_source removed by override", __LINE__);
    const auto *resolvedSprite = resolvedProp->getComponent<kaira::shared::SpriteComponent>();
    check(resolvedSprite != nullptr, "sprite added by override", __LINE__);
    if (resolvedSprite != nullptr) {
        check(resolvedSprite->layer == 7, "property override applied to added component", __LINE__);
    }
}

} // namespace

int main()
{
    testNestedResolutionAndOverrideLayering();
    testCycleDetection();
    testSignalConnectionRemapping();
    testAnimatedSprite2DOverrides();
    testAnimationPlayerTrackRemappingAndOverrides();
    testStructuralOverrides();
    return g_failures == 0 ? 0 : 1;
}
