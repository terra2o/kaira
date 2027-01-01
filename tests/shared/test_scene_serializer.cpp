// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/shared/scene_serializer.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

struct TempFile {
    std::filesystem::path path;

    explicit TempFile(const std::string &name)
        : path(std::filesystem::temp_directory_path() / name)
    {
    }

    ~TempFile()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

    [[nodiscard]] std::string string() const
    {
        return path.string();
    }
};

void writeText(const std::filesystem::path &path, const std::string &content)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    out << content;
}

void testRoundTripWithComponentsAndHierarchy()
{
    TempFile tmp("kaira_test_scene_roundtrip.kscene");

    kaira::shared::Scene saved;
    saved.name = "Level 1";

    auto &root = saved.createEntity("Player");
    root.transform.position = {12.5f, -3.25f};
    root.transform.rotation = 0.5f;
    root.transform.scale = {2.0f, 3.0f};

    kaira::shared::SpriteComponent sprite;
    sprite.texturePath = "textures/player.png";
    sprite.color = {0.2f, 0.4f, 0.6f, 0.8f};
    sprite.size = {32.0f, 48.0f};
    sprite.layer = 5;
    sprite.flipX = true;
    sprite.flipY = false;
    sprite.visible = true;
    root.setComponent(sprite);

    kaira::shared::Collider2DComponent collider;
    collider.shape = kaira::shared::Collider2DShape::Circle;
    collider.offset = {1.0f, -2.0f};
    collider.size = {16.0f, 16.0f};
    collider.radius = 12.5f;
    collider.isTrigger = true;
    collider.hasDebugColor = true;
    collider.debugColor = {0.2f, 0.4f, 0.8f, 0.9f};
    root.setComponent(collider);

    kaira::shared::ScriptComponent script;
    script.scriptPath = "scripts/player.lua";
    script.properties.push_back({"moveSpeed", 320.5f});
    script.properties.push_back({"canDash", true});
    script.properties.push_back({"tag", std::string{"hero"}});
    root.setComponent(script);

    kaira::shared::Area2DComponent area;
    area.monitoring = true;
    area.monitorable = false;
    area.collisionLayer = 16u;
    area.collisionMask = 3u;
    root.setComponent(area);

    kaira::shared::CharacterBody2DComponent cb;
    cb.motionMode = kaira::shared::CharacterBody2DMotionMode::Floating;
    cb.upDirection = {0.0f, 1.0f};
    cb.floorMaxAngle = 35.0f;
    cb.floorSnapLength = 0.25f;
    cb.floorStopOnSlope = false;
    cb.slideOnCeiling = false;
    cb.wallMinSlideAngle = 10.0f;
    cb.safeMargin = 0.01f;
    cb.collisionLayer = 32u;
    cb.collisionMask = 7u;
    root.setComponent(cb);

    kaira::shared::StaticBody2DComponent sb;
    sb.friction = 0.8f;
    sb.restitution = 0.1f;
    sb.constantLinearVelocity = {2.0f, -1.0f};
    sb.constantAngularVelocity = 0.5f;
    sb.collisionLayer = 2u;
    sb.collisionMask = 3u;
    root.setComponent(sb);

    kaira::shared::AnimatableBody2DComponent ab;
    ab.friction = 0.5f;
    ab.restitution = 0.2f;
    ab.syncToPhysics = false;
    ab.collisionLayer = 4u;
    ab.collisionMask = 1u;
    root.setComponent(ab);

    kaira::shared::RigidBody2DComponent rb;
    rb.gravityScale = 0.5f;
    rb.mass = 2.5f;
    rb.linearDamping = 0.2f;
    rb.angularDamping = 0.3f;
    rb.friction = 0.4f;
    rb.restitution = 0.7f;
    rb.fixedRotation = true;
    rb.canSleep = false;
    rb.continuousCollision = true;
    rb.inertia = 1.5f;
    rb.collisionLayer = 8u;
    rb.collisionMask = 15u;
    root.setComponent(rb);

    kaira::shared::AudioSourceComponent audio;
    audio.audioPath = "audio/theme.ogg";
    audio.volume = 0.8f;
    audio.pitch = 1.2f;
    audio.loop = true;
    audio.playOnStart = true;
    root.setComponent(audio);

    kaira::shared::SceneInstanceComponent instance;
    instance.scenePath = "scenes/weapon.kscene";
    kaira::shared::EntityOverride ov;
    ov.targetPath = {2, 5};
    ov.properties.push_back({"pos", kaira::shared::Vec2{4.0f, -1.5f}});
    ov.properties.push_back({"sprite.color", kaira::shared::Vec4{1.0f, 0.25f, 0.5f, 1.0f}});
    ov.properties.push_back({"sprite.visible", false});
    ov.properties.push_back({"sprite.layer", 3});
    ov.properties.push_back({"rot", 1.25f});
    ov.properties.push_back({"name", std::string{"Laser"}});
    instance.overrides.push_back(ov);
    root.setComponent(instance);

    kaira::shared::TilemapComponent tilemap;
    tilemap.mapPath = "maps/level1.tmx";
    tilemap.pixelsPerUnit = 32.0f;
    tilemap.baseLayer = -2;
    tilemap.generateCollision = true;
    tilemap.visible = false;
    tilemap.tint = {0.9f, 0.8f, 0.7f, 0.6f};
    tilemap.textureFilter = kaira::shared::TextureFilterOverride::Nearest;
    root.setComponent(tilemap);

    const kaira::shared::EntityId rootId = root.id;
    auto &child = saved.createEntity("Main Camera", rootId);
    kaira::shared::Camera2DComponent cam;
    cam.zoom = 1.5f;
    cam.nearPlane = -2.0f;
    cam.farPlane = 10.0f;
    cam.primary = true;
    cam.ignoreRotation = true;
    cam.positionSmoothingEnabled = true;
    cam.positionSmoothingSpeed = 7.5f;
    cam.followOffset = {12.0f, -6.0f};
    cam.limitsEnabled = true;
    cam.limitLeft = -500.0f;
    cam.limitRight = 800.0f;
    cam.limitBottom = -300.0f;
    cam.limitTop = 400.0f;
    cam.shakeMaxOffset = 20.0f;
    cam.shakeMaxRotation = 0.08f;
    cam.shakeDecay = 2.5f;
    cam.followTarget = rootId;
    child.setComponent(cam);
    const kaira::shared::EntityId childId = child.id;

    const auto saveRes = kaira::shared::saveScene(saved, tmp.string());
    CHECK(saveRes.ok);

    kaira::shared::Scene loaded;
    const auto loadRes = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(loadRes.ok);
    CHECK(!loadRes.migrated);
    CHECK(loadRes.loadedVersion == kaira::shared::kSceneFormatVersion);
    CHECK(loaded.name == "Level 1");
    CHECK(loaded.entities.size() == 2);

    const auto *loadedRoot = loaded.findEntity(rootId);
    CHECK(loadedRoot != nullptr);
    if (loadedRoot != nullptr) {
        CHECK(loadedRoot->name == "Player");
        CHECK(loadedRoot->parent == kaira::shared::kInvalidEntityId);
        CHECK(approxEqual(loadedRoot->transform.position.x, 12.5f));
        CHECK(approxEqual(loadedRoot->transform.position.y, -3.25f));
        CHECK(approxEqual(loadedRoot->transform.rotation, 0.5f));
        CHECK(approxEqual(loadedRoot->transform.scale.x, 2.0f));
        CHECK(approxEqual(loadedRoot->transform.scale.y, 3.0f));

        const auto *ls = loadedRoot->getComponent<kaira::shared::SpriteComponent>();
        CHECK(ls != nullptr);
        if (ls != nullptr) {
            CHECK(ls->texturePath == "textures/player.png");
            CHECK(approxEqual(ls->color.x, 0.2f));
            CHECK(approxEqual(ls->color.w, 0.8f));
            CHECK(approxEqual(ls->size.x, 32.0f));
            CHECK(ls->layer == 5);
            CHECK(ls->flipX);
            CHECK(!ls->flipY);
            CHECK(ls->visible);
        }

        const auto *lc = loadedRoot->getComponent<kaira::shared::Collider2DComponent>();
        CHECK(lc != nullptr);
        if (lc != nullptr) {
            CHECK(lc->shape == kaira::shared::Collider2DShape::Circle);
            CHECK(approxEqual(lc->offset.x, 1.0f));
            CHECK(approxEqual(lc->radius, 12.5f));
            CHECK(lc->isTrigger);
            CHECK(lc->hasDebugColor);
            CHECK(approxEqual(lc->debugColor.r, 0.2f));
            CHECK(approxEqual(lc->debugColor.g, 0.4f));
            CHECK(approxEqual(lc->debugColor.b, 0.8f));
            CHECK(approxEqual(lc->debugColor.a, 0.9f));
        }

        const auto *lscript = loadedRoot->getComponent<kaira::shared::ScriptComponent>();
        CHECK(lscript != nullptr);
        if (lscript != nullptr) {
            CHECK(lscript->scriptPath == "scripts/player.lua");
            CHECK(lscript->properties.size() == 3);
            if (lscript->properties.size() == 3) {
                CHECK(lscript->properties[0].name == "moveSpeed");
                CHECK(approxEqual(std::get<float>(lscript->properties[0].value), 320.5f));
                CHECK(lscript->properties[1].name == "canDash");
                CHECK(std::get<bool>(lscript->properties[1].value));
                CHECK(lscript->properties[2].name == "tag");
                CHECK(std::get<std::string>(lscript->properties[2].value) == "hero");
            }
        }

        const auto *larea = loadedRoot->getComponent<kaira::shared::Area2DComponent>();
        CHECK(larea != nullptr);
        if (larea != nullptr) {
            CHECK(larea->monitoring);
            CHECK(!larea->monitorable);
            CHECK(larea->collisionLayer == 16u);
            CHECK(larea->collisionMask == 3u);
        }

        const auto *lcb = loadedRoot->getComponent<kaira::shared::CharacterBody2DComponent>();
        CHECK(lcb != nullptr);
        if (lcb != nullptr) {
            CHECK(lcb->motionMode == kaira::shared::CharacterBody2DMotionMode::Floating);
            CHECK(approxEqual(lcb->floorMaxAngle, 35.0f));
            CHECK(approxEqual(lcb->floorSnapLength, 0.25f));
            CHECK(!lcb->floorStopOnSlope);
            CHECK(!lcb->slideOnCeiling);
            CHECK(approxEqual(lcb->wallMinSlideAngle, 10.0f));
            CHECK(approxEqual(lcb->safeMargin, 0.01f));
            CHECK(lcb->collisionLayer == 32u);
            CHECK(lcb->collisionMask == 7u);
        }

        const auto *lsb = loadedRoot->getComponent<kaira::shared::StaticBody2DComponent>();
        CHECK(lsb != nullptr);
        if (lsb != nullptr) {
            CHECK(approxEqual(lsb->friction, 0.8f));
            CHECK(approxEqual(lsb->restitution, 0.1f));
            CHECK(approxEqual(lsb->constantLinearVelocity.x, 2.0f));
            CHECK(approxEqual(lsb->constantLinearVelocity.y, -1.0f));
            CHECK(approxEqual(lsb->constantAngularVelocity, 0.5f));
            CHECK(lsb->collisionLayer == 2u);
            CHECK(lsb->collisionMask == 3u);
        }

        const auto *lab = loadedRoot->getComponent<kaira::shared::AnimatableBody2DComponent>();
        CHECK(lab != nullptr);
        if (lab != nullptr) {
            CHECK(approxEqual(lab->friction, 0.5f));
            CHECK(approxEqual(lab->restitution, 0.2f));
            CHECK(!lab->syncToPhysics);
            CHECK(lab->collisionLayer == 4u);
            CHECK(lab->collisionMask == 1u);
        }

        const auto *lrb = loadedRoot->getComponent<kaira::shared::RigidBody2DComponent>();
        CHECK(lrb != nullptr);
        if (lrb != nullptr) {
            CHECK(approxEqual(lrb->gravityScale, 0.5f));
            CHECK(approxEqual(lrb->mass, 2.5f));
            CHECK(approxEqual(lrb->linearDamping, 0.2f));
            CHECK(approxEqual(lrb->angularDamping, 0.3f));
            CHECK(approxEqual(lrb->friction, 0.4f));
            CHECK(approxEqual(lrb->restitution, 0.7f));
            CHECK(lrb->fixedRotation);
            CHECK(!lrb->canSleep);
            CHECK(lrb->continuousCollision);
            CHECK(approxEqual(lrb->inertia, 1.5f));
            CHECK(lrb->collisionLayer == 8u);
            CHECK(lrb->collisionMask == 15u);
        }

        const auto *laudio = loadedRoot->getComponent<kaira::shared::AudioSourceComponent>();
        CHECK(laudio != nullptr);
        if (laudio != nullptr) {
            CHECK(laudio->audioPath == "audio/theme.ogg");
            CHECK(approxEqual(laudio->volume, 0.8f));
            CHECK(approxEqual(laudio->pitch, 1.2f));
            CHECK(laudio->loop);
            CHECK(laudio->playOnStart);
        }

        const auto *linst = loadedRoot->getComponent<kaira::shared::SceneInstanceComponent>();
        CHECK(linst != nullptr);
        if (linst != nullptr) {
            CHECK(linst->scenePath == "scenes/weapon.kscene");
            CHECK(linst->overrides.size() == 1);
            if (linst->overrides.size() == 1) {
                const auto &lov = linst->overrides[0];
                CHECK(lov.targetPath.size() == 2);
                CHECK(lov.targetPath[0] == 2);
                CHECK(lov.targetPath[1] == 5);
                CHECK(lov.properties.size() == 6);
            }
        }

        const auto *lmap = loadedRoot->getComponent<kaira::shared::TilemapComponent>();
        CHECK(lmap != nullptr);
        if (lmap != nullptr) {
            CHECK(lmap->mapPath == "maps/level1.tmx");
            CHECK(approxEqual(lmap->pixelsPerUnit, 32.0f));
            CHECK(lmap->baseLayer == -2);
            CHECK(lmap->generateCollision);
            CHECK(!lmap->visible);
            CHECK(approxEqual(lmap->tint.x, 0.9f));
            CHECK(approxEqual(lmap->tint.w, 0.6f));
            CHECK(lmap->textureFilter == kaira::shared::TextureFilterOverride::Nearest);
        }
    }

    const auto *loadedChild = loaded.findEntity(childId);
    CHECK(loadedChild != nullptr);
    if (loadedChild != nullptr) {
        CHECK(loadedChild->parent == rootId);
        const auto *lcam = loadedChild->getComponent<kaira::shared::Camera2DComponent>();
        CHECK(lcam != nullptr);
        if (lcam != nullptr) {
            CHECK(approxEqual(lcam->zoom, 1.5f));
            CHECK(approxEqual(lcam->nearPlane, -2.0f));
            CHECK(approxEqual(lcam->farPlane, 10.0f));
            CHECK(lcam->primary);
            CHECK(lcam->ignoreRotation);
            CHECK(lcam->positionSmoothingEnabled);
            CHECK(approxEqual(lcam->positionSmoothingSpeed, 7.5f));
            CHECK(approxEqual(lcam->followOffset.x, 12.0f));
            CHECK(approxEqual(lcam->followOffset.y, -6.0f));
            CHECK(lcam->limitsEnabled);
            CHECK(approxEqual(lcam->limitLeft, -500.0f));
            CHECK(approxEqual(lcam->limitRight, 800.0f));
            CHECK(approxEqual(lcam->limitBottom, -300.0f));
            CHECK(approxEqual(lcam->limitTop, 400.0f));
            CHECK(approxEqual(lcam->shakeMaxOffset, 20.0f));
            CHECK(approxEqual(lcam->shakeMaxRotation, 0.08f));
            CHECK(approxEqual(lcam->shakeDecay, 2.5f));
            CHECK(lcam->followTarget == rootId);
        }
    }

    // next allocated entity id should not collide with loaded ids
    auto &extra = loaded.createEntity("Extra");
    CHECK(extra.id != rootId);
    CHECK(extra.id != childId);
}

void testMigrateV1Scene()
{
    TempFile tmp("kaira_test_scene_v1.kscene");
    writeText(tmp.path,
              "kaira_scene 1\n"
              "name \"Legacy\"\n"
              "entity 1 0 \"Hero\"\n"
              "  pos 3 4\n"
              "  rot 0\n"
              "  scale 1 1\n");

    kaira::shared::Scene loaded;
    const auto res = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(!res.ok);
}

void testMigrateV2Scene()
{
    TempFile tmp("kaira_test_scene_v2.kscene");
    writeText(tmp.path,
              "kaira_scene 2\n"
              "name \"LegacyV2\"\n"
              "entity 1 0 \"Hero\"\n"
              "  pos 1 2\n"
              "  rot 0\n"
              "  scale 1 1\n");

    kaira::shared::Scene loaded;
    const auto res = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(!res.ok);
}

void testMigrateV5Scene()
{
    TempFile tmp("kaira_test_scene_v5.kscene");
    writeText(tmp.path,
              "kaira_scene 5\n"
              "name \"LegacyV5\"\n"
              "entity 1 0 \"Hero\"\n"
              "  pos 1 2\n"
              "  rot 0\n"
              "  scale 1 1\n");

    kaira::shared::Scene loaded;
    const auto res = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(res.ok);
    CHECK(res.migrated);
    CHECK(res.loadedVersion == 5);
    CHECK(loaded.name == "LegacyV5");
    CHECK(loaded.entities.size() == 1);
}

void testAnimationPlayerRoundTrip()
{
    kaira::shared::Scene scene;
    scene.name = "PropAnimScene";
    auto &door = scene.createEntity("Door");
    const auto doorId = door.id;
    auto &glow = scene.createEntity("Glow", doorId);
    const auto glowId = glow.id;

    kaira::shared::AnimationPlayerComponent player;
    player.autoplay = true;
    player.defaultClip = "open";

    kaira::shared::PropertyAnimationClip clip;
    clip.name = "open";
    clip.duration = 2.0f;
    clip.loop = false;
    clip.speed = 1.5f;
    clip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = 0,
        .propertyPath = "pos",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Linear,
        .keyframes = {{0.0f, kaira::shared::Vec2{0.0f, 0.0f}}, {2.0f, kaira::shared::Vec2{4.0f, -1.0f}}},
    });
    clip.tracks.push_back(kaira::shared::PropertyAnimationTrack{
        .targetEntityId = glowId,
        .propertyPath = "sprite.visible",
        .interpolation = kaira::shared::PropertyAnimationInterpolation::Step,
        .keyframes = {{0.0f, false}, {0.5f, true}},
    });
    player.clips.push_back(std::move(clip));
    scene.findEntity(doorId)->setComponent(std::move(player));

    TempFile tmp("kaira_test_animation_player_v10.kscene");
    const auto saveRes = kaira::shared::saveScene(scene, tmp.string());
    check(saveRes.ok, "saveScene AnimationPlayer succeeds", __LINE__);

    std::ifstream raw(tmp.path);
    std::string headerLine;
    std::getline(raw, headerLine);
    check(headerLine == "kaira_scene " + std::to_string(kaira::shared::kSceneFormatVersion), "saveScene writes current version header", __LINE__);

    kaira::shared::Scene loaded;
    const auto loadRes = kaira::shared::loadScene(tmp.string(), loaded);
    check(loadRes.ok, "loadScene AnimationPlayer succeeds", __LINE__);

    const auto *loadedDoor = loaded.findEntity(doorId);
    check(loadedDoor != nullptr, "loaded Door entity exists", __LINE__);
    if (loadedDoor == nullptr) {
        return;
    }
    const auto *loadedPlayer = loadedDoor->getComponent<kaira::shared::AnimationPlayerComponent>();
    check(loadedPlayer != nullptr, "loaded AnimationPlayerComponent exists", __LINE__);
    if (loadedPlayer == nullptr) {
        return;
    }
    check(loadedPlayer->autoplay && loadedPlayer->defaultClip == "open", "AnimationPlayer header fields round-tripped", __LINE__);
    check(loadedPlayer->clips.size() == 1, "one clip round-tripped", __LINE__);
    check(loadedPlayer->clips[0].tracks.size() == 2, "two tracks round-tripped", __LINE__);
    check(loadedPlayer->clips[0].tracks[0].targetEntityId == 0, "owner track targetEntityId == 0", __LINE__);
    check(loadedPlayer->clips[0].tracks[1].targetEntityId == glowId, "child track targetEntityId preserved", __LINE__);
    check(loadedPlayer->clips[0].tracks[1].interpolation == kaira::shared::PropertyAnimationInterpolation::Step, "step interpolation round-tripped", __LINE__);
    check(loadedPlayer->clips[0].tracks[1].keyframes.size() == 2, "keyframes round-tripped", __LINE__);
}

void testErrorCases()
{
    kaira::shared::Scene loaded;
    CHECK(!kaira::shared::loadScene("/nonexistent/path/scene.kscene", loaded).ok);

    TempFile tmpEmpty("kaira_test_scene_empty.kscene");
    writeText(tmpEmpty.path, "");
    CHECK(!kaira::shared::loadScene(tmpEmpty.string(), loaded).ok);

    TempFile tmpBadHeader("kaira_test_scene_badhdr.kscene");
    writeText(tmpBadHeader.path, "not_a_scene 2\n");
    CHECK(!kaira::shared::loadScene(tmpBadHeader.string(), loaded).ok);

    TempFile tmpBadVer("kaira_test_scene_badver.kscene");
    writeText(tmpBadVer.path, "kaira_scene 99\n");
    CHECK(!kaira::shared::loadScene(tmpBadVer.string(), loaded).ok);

    TempFile tmpOutside("kaira_test_scene_outside.kscene");
    writeText(tmpOutside.path, "kaira_scene 2\n  pos 1 2\n");
    CHECK(!kaira::shared::loadScene(tmpOutside.string(), loaded).ok);

    TempFile tmpZeroId("kaira_test_scene_zeroid.kscene");
    writeText(tmpZeroId.path, "kaira_scene 2\nentity 0 0 \"Bad\"\n");
    CHECK(!kaira::shared::loadScene(tmpZeroId.string(), loaded).ok);

    TempFile tmpBadShape("kaira_test_scene_badshape.kscene");
    writeText(tmpBadShape.path,
              "kaira_scene 2\n"
              "entity 1 0 \"BadShape\"\n"
              "  collider2d triangle 0 0 1 1 1 0\n");
    CHECK(!kaira::shared::loadScene(tmpBadShape.string(), loaded).ok);
}

void testSignalConnectionsRoundTripAndV7Migration()
{
    kaira::shared::Scene scene;
    scene.name = "SignalScene";
    auto &pad = scene.createEntity("Pad");
    const auto padId = pad.id;
    auto &door = scene.createEntity("Door");
    const auto doorId = door.id;

    scene.findEntity(padId)->signalConnections.push_back(kaira::shared::SignalConnection{
        .signal = "body_entered",
        .target = doorId,
        .method = "onPadEntered",
        .oneShot = true,
    });

    TempFile tmp("kaira_test_scene_signals.kscene");
    const auto saveRes = kaira::shared::saveScene(scene, tmp.string());
    CHECK(saveRes.ok);

    kaira::shared::Scene loaded;
    const auto loadRes = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(loadRes.ok);
    CHECK(!loadRes.migrated);
    CHECK(loadRes.loadedVersion == kaira::shared::kSceneFormatVersion);

    const auto *loadedPad = loaded.findEntity(padId);
    CHECK(loadedPad != nullptr);
    if (loadedPad != nullptr) {
        CHECK(loadedPad->signalConnections.size() == 1);
        if (loadedPad->signalConnections.size() == 1) {
            const auto &c = loadedPad->signalConnections[0];
            CHECK(c.signal == "body_entered");
            CHECK(c.target == doorId);
            CHECK(c.method == "onPadEntered");
            CHECK(c.oneShot);
        }
    }

    TempFile tmpV7("kaira_test_scene_v7.kscene");
    writeText(tmpV7.path,
              "kaira_scene 7\n"
              "name \"LegacyV7\"\n"
              "entity 1 0 \"Entity\"\n"
              "  pos 0 0\n"
              "  rot 0\n"
              "  scale 1 1\n");
    kaira::shared::Scene loadedV7;
    const auto resV7 = kaira::shared::loadScene(tmpV7.string(), loadedV7);
    CHECK(resV7.ok);
    CHECK(resV7.migrated);
    CHECK(resV7.loadedVersion == 7);
    CHECK(loadedV7.name == "LegacyV7");
}

void testAnimatedSprite2DRoundTripAndV8Migration()
{
    kaira::shared::Scene scene;
    scene.name = "AnimScene";
    auto &hero = scene.createEntity("Hero");
    kaira::shared::AnimatedSprite2DComponent anim;
    anim.columns = 4;
    anim.rows = 2;
    anim.defaultClip = "idle";
    anim.autoplay = true;
    anim.clips.push_back({"idle", 0, 1, 6.0f, true});
    anim.clips.push_back({"attack", 2, 5, 12.5f, false});
    hero.setComponent(anim);
    const auto heroId = hero.id;

    TempFile tmp("kaira_test_scene_v9_anim.kscene");
    const auto saveRes = kaira::shared::saveScene(scene, tmp.string());
    CHECK(saveRes.ok);

    kaira::shared::Scene loaded;
    const auto loadRes = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(loadRes.ok);
    CHECK(!loadRes.migrated);
    CHECK(loadRes.loadedVersion == kaira::shared::kSceneFormatVersion);

    const auto *loadedHero = loaded.findEntity(heroId);
    CHECK(loadedHero != nullptr);
    if (loadedHero != nullptr) {
        const auto *lanim = loadedHero->getComponent<kaira::shared::AnimatedSprite2DComponent>();
        CHECK(lanim != nullptr);
        if (lanim != nullptr) {
            CHECK(lanim->columns == 4);
            CHECK(lanim->rows == 2);
            CHECK(lanim->autoplay);
            CHECK(lanim->defaultClip == "idle");
            CHECK(lanim->clips.size() == 2);
            if (lanim->clips.size() == 2) {
                CHECK(lanim->clips[0].name == "idle");
                CHECK(lanim->clips[0].startFrame == 0);
                CHECK(lanim->clips[0].endFrame == 1);
                CHECK(approxEqual(lanim->clips[0].fps, 6.0f));
                CHECK(lanim->clips[0].loop);
                CHECK(lanim->clips[1].name == "attack");
                CHECK(lanim->clips[1].startFrame == 2);
                CHECK(lanim->clips[1].endFrame == 5);
                CHECK(approxEqual(lanim->clips[1].fps, 12.5f));
                CHECK(!lanim->clips[1].loop);
            }
        }
    }

    TempFile tmpV8("kaira_test_scene_v8.kscene");
    writeText(tmpV8.path,
              "kaira_scene 8\n"
              "name \"LegacyV8\"\n"
              "entity 1 0 \"Entity\"\n"
              "  pos 0 0\n"
              "  rot 0\n"
              "  scale 1 1\n");
    kaira::shared::Scene loadedV8;
    const auto resV8 = kaira::shared::loadScene(tmpV8.string(), loadedV8);
    CHECK(resV8.ok);
    CHECK(resV8.migrated);
    CHECK(resV8.loadedVersion == 8);
    CHECK(loadedV8.name == "LegacyV8");

    TempFile tmpBad("kaira_test_scene_bad_anim_clip.kscene");
    writeText(tmpBad.path,
              "kaira_scene 9\n"
              "name \"Bad\"\n"
              "entity 1 0 \"Entity\"\n"
              "  anim_clip \"idle\" 0 1 12 1\n");
    kaira::shared::Scene loadedBad;
    CHECK(!kaira::shared::loadScene(tmpBad.string(), loadedBad).ok);
}

void testSpriteShaderRoundTripAndV10Migration()
{
    TempFile tmp("kaira_test_sprite_shader.kscene");
    kaira::shared::Scene saved;
    saved.name = "ShaderScene";

    auto &e = saved.createEntity("GlowingSprite");
    kaira::shared::SpriteComponent sprite;
    sprite.texturePath = "textures/hero.png";
    sprite.shaderPath = "shaders/pulse.spv";
    sprite.shaderParams.push_back({"speed", 3.5f});
    sprite.shaderParams.push_back({"offset", kaira::shared::Vec2{0.25f, -0.5f}});
    sprite.shaderParams.push_back({"tint", kaira::shared::Vec4{1.0f, 0.4f, 0.2f, 0.9f}});
    sprite.useAtlas = true;
    sprite.atlasRegion = {32.0f, 64.0f, 16.0f, 24.0f};
    e.setComponent(sprite);

    const auto saveRes = kaira::shared::saveScene(saved, tmp.string());
    CHECK(saveRes.ok);

    kaira::shared::Scene loaded;
    const auto loadRes = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(loadRes.ok);
    CHECK(!loadRes.migrated);
    CHECK(loadRes.loadedVersion == kaira::shared::kSceneFormatVersion);
    CHECK(loaded.entities.size() == 1);

    const auto *loadedSprite = loaded.entities[0].getComponent<kaira::shared::SpriteComponent>();
    CHECK(loadedSprite != nullptr);
    CHECK(loadedSprite->shaderPath == "shaders/pulse.spv");
    CHECK(loadedSprite->shaderParams.size() == 3);
    CHECK(loadedSprite->shaderParams[0].name == "speed");
    CHECK(approxEqual(std::get<float>(loadedSprite->shaderParams[0].value), 3.5f));
    CHECK(loadedSprite->shaderParams[1].name == "offset");
    CHECK(approxEqual(std::get<kaira::shared::Vec2>(loadedSprite->shaderParams[1].value).x, 0.25f));
    CHECK(approxEqual(std::get<kaira::shared::Vec2>(loadedSprite->shaderParams[1].value).y, -0.5f));
    CHECK(loadedSprite->shaderParams[2].name == "tint");
    CHECK(approxEqual(std::get<kaira::shared::Vec4>(loadedSprite->shaderParams[2].value).x, 1.0f));
    CHECK(approxEqual(std::get<kaira::shared::Vec4>(loadedSprite->shaderParams[2].value).w, 0.9f));
    CHECK(loadedSprite->useAtlas);
    CHECK(approxEqual(loadedSprite->atlasRegion.x, 32.0f));
    CHECK(approxEqual(loadedSprite->atlasRegion.y, 64.0f));
    CHECK(approxEqual(loadedSprite->atlasRegion.width, 16.0f));
    CHECK(approxEqual(loadedSprite->atlasRegion.height, 24.0f));

    // v10 scene without sprite_shader / sprite_param still loads cleanly
    TempFile tmpV10("kaira_test_scene_v10.kscene");
    writeText(tmpV10.path,
              "kaira_scene 10\n"
              "name \"LegacyV10\"\n"
              "entity 1 0 \"Entity\"\n"
              "  pos 0 0\n"
              "  rot 0\n"
              "  scale 1 1\n"
              "  sprite \"textures/a.png\" 1 1 1 1 1 1 0 0 0 1\n");
    kaira::shared::Scene loadedV10;
    const auto resV10 = kaira::shared::loadScene(tmpV10.string(), loadedV10);
    CHECK(resV10.ok);
    CHECK(resV10.migrated);
    CHECK(resV10.loadedVersion == 10);
    const auto *v10Sprite = loadedV10.entities[0].getComponent<kaira::shared::SpriteComponent>();
    CHECK(v10Sprite != nullptr);
    CHECK(v10Sprite->shaderPath.empty());
    CHECK(v10Sprite->shaderParams.empty());
    CHECK(!v10Sprite->useAtlas);
}

void testParticleEmitter2DRoundTripAndV11Migration()
{
    TempFile tmp("kaira_test_particle_emitter.kscene");
    kaira::shared::Scene saved;
    saved.name = "ParticleScene";

    auto &e = saved.createEntity("Sparks");
    kaira::shared::ParticleEmitter2DComponent em;
    em.emitting = false;
    em.oneShot = true;
    em.localSpace = true;
    em.maxParticles = 128;
    em.emissionRate = 35.5f;
    em.burstCount = 12;
    em.lifetimeMin = 0.25f;
    em.lifetimeMax = 0.75f;
    em.spawnOffset = {1.5f, -0.5f};
    em.spawnArea = {2.0f, 3.0f};
    em.directionAngle = 45.0f;
    em.spreadAngle = 180.0f;
    em.speedMin = 2.0f;
    em.speedMax = 6.0f;
    em.gravity = {0.0f, -9.8f};
    em.damping = 0.5f;
    em.rotationMin = -15.0f;
    em.rotationMax = 15.0f;
    em.angularVelocityMin = -90.0f;
    em.angularVelocityMax = 90.0f;
    em.sizeStart = 0.4f;
    em.sizeEnd = 0.05f;
    em.colorStart = {1.0f, 0.8f, 0.2f, 1.0f};
    em.colorEnd = {1.0f, 0.1f, 0.0f, 0.0f};
    em.texturePath = "textures/spark.png";
    em.layer = 4;
    em.additive = true;
    e.setComponent(em);

    CHECK(kaira::shared::saveScene(saved, tmp.string()).ok);

    kaira::shared::Scene loaded;
    const auto loadRes = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(loadRes.ok);
    CHECK(!loadRes.migrated);
    CHECK(loadRes.loadedVersion == kaira::shared::kSceneFormatVersion);
    CHECK(loaded.entities.size() == 1);

    const auto *lem = loaded.entities[0].getComponent<kaira::shared::ParticleEmitter2DComponent>();
    CHECK(lem != nullptr);
    if (lem != nullptr) {
        CHECK(!lem->emitting);
        CHECK(lem->oneShot);
        CHECK(lem->localSpace);
        CHECK(lem->maxParticles == 128);
        CHECK(approxEqual(lem->emissionRate, 35.5f));
        CHECK(lem->burstCount == 12);
        CHECK(approxEqual(lem->lifetimeMin, 0.25f));
        CHECK(approxEqual(lem->lifetimeMax, 0.75f));
        CHECK(approxEqual(lem->spawnOffset.x, 1.5f) && approxEqual(lem->spawnOffset.y, -0.5f));
        CHECK(approxEqual(lem->spawnArea.x, 2.0f) && approxEqual(lem->spawnArea.y, 3.0f));
        CHECK(approxEqual(lem->directionAngle, 45.0f));
        CHECK(approxEqual(lem->spreadAngle, 180.0f));
        CHECK(approxEqual(lem->speedMin, 2.0f) && approxEqual(lem->speedMax, 6.0f));
        CHECK(approxEqual(lem->gravity.x, 0.0f) && approxEqual(lem->gravity.y, -9.8f));
        CHECK(approxEqual(lem->damping, 0.5f));
        CHECK(approxEqual(lem->rotationMin, -15.0f) && approxEqual(lem->rotationMax, 15.0f));
        CHECK(approxEqual(lem->angularVelocityMin, -90.0f) && approxEqual(lem->angularVelocityMax, 90.0f));
        CHECK(approxEqual(lem->sizeStart, 0.4f) && approxEqual(lem->sizeEnd, 0.05f));
        CHECK(approxEqual(lem->colorStart.y, 0.8f) && approxEqual(lem->colorEnd.z, 0.0f));
        CHECK(lem->texturePath == "textures/spark.png");
        CHECK(lem->layer == 4);
        CHECK(lem->additive);
    }

    TempFile tmpV11("kaira_test_scene_v11.kscene");
    writeText(tmpV11.path,
              "kaira_scene 11\n"
              "name \"LegacyV11\"\n"
              "entity 1 0 \"Entity\"\n"
              "  pos 0 0\n"
              "  rot 0\n"
              "  scale 1 1\n");
    kaira::shared::Scene loadedV11;
    const auto resV11 = kaira::shared::loadScene(tmpV11.string(), loadedV11);
    CHECK(resV11.ok);
    CHECK(resV11.migrated);
    CHECK(resV11.loadedVersion == 11);

    TempFile tmpOrphan("kaira_test_bad_particle_motion.kscene");
    writeText(tmpOrphan.path,
              "kaira_scene 12\n"
              "name \"Bad\"\n"
              "entity 1 0 \"Entity\"\n"
              "  particle_motion 0 0 0 0 90 45 1 2 0 0 0 0 0 0 0\n");
    kaira::shared::Scene loadedBad;
    CHECK(!kaira::shared::loadScene(tmpOrphan.string(), loadedBad).ok);
}

void testLighting2DRoundTripAndV12Migration()
{
    kaira::shared::Scene scene;
    scene.name = "LitScene";
    scene.lightingEnabled = true;
    scene.ambientColor = {0.1f, 0.2f, 0.3f, 1.0f};
    scene.ambientIntensity = 0.75f;
    scene.lightingQuality = kaira::shared::LightingQuality::Performance;

    auto &pointEntity = scene.createEntity("Lamp");
    kaira::shared::PointLight2DComponent point;
    point.color = {1.0f, 0.8f, 0.4f, 1.0f};
    point.intensity = 1.8f;
    point.radius = 7.5f;
    point.falloff = 2.0f;
    point.castShadows = true;
    point.enabled = true;
    pointEntity.setComponent(point);

    auto &dirEntity = scene.createEntity("Moon");
    kaira::shared::DirectionalLight2DComponent dir;
    dir.color = {0.4f, 0.5f, 0.9f, 1.0f};
    dir.intensity = 0.35f;
    dir.enabled = false;
    dirEntity.setComponent(dir);

    auto &occEntity = scene.createEntity("Wall");
    kaira::shared::LightOccluder2DComponent occ;
    occ.shape = kaira::shared::LightOccluder2DShape::Polygon;
    occ.offset = {1.0f, -0.5f};
    occ.closed = true;
    occ.enabled = true;
    occ.polygon = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {0.0f, 1.0f}};
    occEntity.setComponent(occ);

    TempFile tmp("kaira_test_lighting2d.kscene");
    CHECK(kaira::shared::saveScene(scene, tmp.string()).ok);

    kaira::shared::Scene loaded;
    const auto res = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(res.ok);
    CHECK(!res.migrated);
    CHECK(res.loadedVersion == kaira::shared::kSceneFormatVersion);
    CHECK(loaded.lightingEnabled);
    CHECK(approxEqual(loaded.ambientColor.y, 0.2f));
    CHECK(approxEqual(loaded.ambientIntensity, 0.75f));
    CHECK(loaded.lightingQuality == kaira::shared::LightingQuality::Performance);
    CHECK(loaded.entities.size() == 3);

    const auto *lp = loaded.entities[0].getComponent<kaira::shared::PointLight2DComponent>();
    CHECK(lp != nullptr);
    if (lp != nullptr) {
        CHECK(lp->enabled && lp->castShadows);
        CHECK(approxEqual(lp->intensity, 1.8f));
        CHECK(approxEqual(lp->radius, 7.5f));
        CHECK(approxEqual(lp->falloff, 2.0f));
    }
    const auto *ld = loaded.entities[1].getComponent<kaira::shared::DirectionalLight2DComponent>();
    CHECK(ld != nullptr);
    if (ld != nullptr) {
        CHECK(!ld->enabled);
        CHECK(approxEqual(ld->intensity, 0.35f));
    }
    const auto *lo = loaded.entities[2].getComponent<kaira::shared::LightOccluder2DComponent>();
    CHECK(lo != nullptr);
    if (lo != nullptr) {
        CHECK(lo->shape == kaira::shared::LightOccluder2DShape::Polygon);
        CHECK(lo->closed && lo->enabled);
        CHECK(lo->polygon.size() == 3);
        CHECK(approxEqual(lo->offset.x, 1.0f) && approxEqual(lo->offset.y, -0.5f));
    }

    TempFile tmpV12("kaira_test_scene_v12.kscene");
    writeText(tmpV12.path,
              "kaira_scene 12\n"
              "name \"LegacyV12\"\n"
              "entity 1 0 \"Entity\"\n"
              "  pos 0 0\n"
              "  rot 0\n"
              "  scale 1 1\n");
    kaira::shared::Scene loadedV12;
    const auto resV12 = kaira::shared::loadScene(tmpV12.string(), loadedV12);
    CHECK(resV12.ok);
    CHECK(resV12.migrated);
    CHECK(resV12.loadedVersion == 12);
    CHECK(!loadedV12.lightingEnabled);

    TempFile tmpOrphan("kaira_test_bad_occluder_vertex.kscene");
    writeText(tmpOrphan.path,
              "kaira_scene 13\n"
              "name \"Bad\"\n"
              "entity 1 0 \"Entity\"\n"
              "  occluder_vertex 1 2\n");
    kaira::shared::Scene loadedBad;
    CHECK(!kaira::shared::loadScene(tmpOrphan.string(), loadedBad).ok);

    TempFile tmpBoxVert("kaira_test_box_occluder_vertex.kscene");
    writeText(tmpBoxVert.path,
              "kaira_scene 13\n"
              "name \"BadBox\"\n"
              "entity 1 0 \"Entity\"\n"
              "  light_occluder2d box 1 1 0 0 1 1 0.5\n"
              "  occluder_vertex 1 2\n");
    kaira::shared::Scene loadedBadBox;
    CHECK(!kaira::shared::loadScene(tmpBoxVert.string(), loadedBadBox).ok);
}

void testStructuralOverridesRoundTrip()
{
    kaira::shared::Scene scene;
    auto &instEntity = scene.createEntity("PropInstance");
    kaira::shared::SceneInstanceComponent instance;
    instance.scenePath = "prop.kscene";

    kaira::shared::EntityOverride ov;
    ov.targetPath = {1};
    ov.removedComponents.push_back("audio_source");
    kaira::shared::PointLight2DComponent light;
    light.intensity = 2.25f;
    light.radius = 8.0f;
    ov.addedComponents.push_back(light);
    ov.properties.push_back({"point_light2d.intensity", 4.0f});
    instance.overrides.push_back(std::move(ov));
    instEntity.setComponent(std::move(instance));

    TempFile tmp("kaira_test_structural_overrides.kscene");
    CHECK(kaira::shared::saveScene(scene, tmp.string()).ok);

    kaira::shared::Scene loaded;
    const auto res = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(res.ok);
    CHECK(res.loadedVersion == kaira::shared::kSceneFormatVersion);
    CHECK(loaded.entities.size() == 1);

    const auto *loadedInst = loaded.entities[0].getComponent<kaira::shared::SceneInstanceComponent>();
    CHECK(loadedInst != nullptr);
    if (loadedInst == nullptr) {
        return;
    }
    CHECK(loadedInst->overrides.size() == 1);
    if (loadedInst->overrides.empty()) {
        return;
    }
    const auto &loadedOv = loadedInst->overrides[0];
    CHECK(loadedOv.removedComponents.size() == 1 && loadedOv.removedComponents[0] == "audio_source");
    CHECK(loadedOv.addedComponents.size() == 1);
    if (!loadedOv.addedComponents.empty()) {
        const auto *addedLight = std::get_if<kaira::shared::PointLight2DComponent>(&loadedOv.addedComponents[0]);
        CHECK(addedLight != nullptr);
        if (addedLight != nullptr) {
            CHECK(approxEqual(addedLight->intensity, 2.25f) && approxEqual(addedLight->radius, 8.0f));
        }
    }
    CHECK(loadedOv.properties.size() == 1 && loadedOv.properties[0].property == "point_light2d.intensity");
}

void testEntityVisibleEnabledRoundTripAndV15Migration()
{
    kaira::shared::Scene scene;
    scene.name = "Entity Flags";
    auto &hidden = scene.createEntity("Hidden");
    hidden.visible = false;
    hidden.enabled = true;
    auto &disabled = scene.createEntity("Disabled");
    disabled.visible = true;
    disabled.enabled = false;
    auto &both = scene.createEntity("BothOff");
    both.visible = false;
    both.enabled = false;

    TempFile tmp("kaira_test_entity_flags.kscene");
    CHECK(kaira::shared::saveScene(scene, tmp.string()).ok);

    kaira::shared::Scene loaded;
    const auto res = kaira::shared::loadScene(tmp.string(), loaded);
    CHECK(res.ok);
    CHECK(res.loadedVersion == kaira::shared::kSceneFormatVersion);
    CHECK(loaded.entities.size() == 3);
    if (loaded.entities.size() == 3) {
        CHECK(!loaded.entities[0].visible && loaded.entities[0].enabled);
        CHECK(loaded.entities[1].visible && !loaded.entities[1].enabled);
        CHECK(!loaded.entities[2].visible && !loaded.entities[2].enabled);
    }

    const std::string v15Text =
        "kaira_scene 15\n"
        "name \"Legacy V15\"\n"
        "entity 1 0 \"Plain\"\n"
        "  pos 0 0\n"
        "  rot 0\n"
        "  scale 1 1\n";
    kaira::shared::Scene migrated;
    const auto migRes = kaira::shared::loadSceneFromString(v15Text, migrated);
    CHECK(migRes.ok);
    CHECK(migRes.loadedVersion == 15);
    CHECK(migRes.migrated);
    CHECK(migrated.entities.size() == 1 && migrated.entities[0].visible && migrated.entities[0].enabled);
}

} // namespace

int main()
{
    testRoundTripWithComponentsAndHierarchy();
    testMigrateV1Scene();
    testMigrateV2Scene();
    testMigrateV5Scene();
    testSignalConnectionsRoundTripAndV7Migration();
    testAnimatedSprite2DRoundTripAndV8Migration();
    testAnimationPlayerRoundTrip();
    testSpriteShaderRoundTripAndV10Migration();
    testParticleEmitter2DRoundTripAndV11Migration();
    testLighting2DRoundTripAndV12Migration();
    testEntityVisibleEnabledRoundTripAndV15Migration();
    testStructuralOverridesRoundTrip();
    testErrorCases();
    return g_failures == 0 ? 0 : 1;
}
