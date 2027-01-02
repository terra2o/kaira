// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/shared/project_binary_serializer.hpp"
#include "kaira/shared/scene_binary_serializer.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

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

#define CHECK(expr) check((expr), #expr, __LINE__)

bool approxEq(float a, float b, float eps = 1e-6f)
{
    return std::fabs(a - b) <= eps;
}

bool approxEqVec2(const kaira::shared::Vec2 &a, const kaira::shared::Vec2 &b)
{
    return approxEq(a.x, b.x) && approxEq(a.y, b.y);
}

bool approxEqVec4(const kaira::shared::Vec4 &a, const kaira::shared::Vec4 &b)
{
    return approxEq(a.x, b.x) && approxEq(a.y, b.y) && approxEq(a.z, b.z) && approxEq(a.w, b.w);
}

kaira::shared::Scene buildFullTestScene()
{
    using namespace kaira::shared;

    Scene scene;
    scene.name = "Cooked \xE2\x9C\x93 Scene";
    scene.lightingEnabled = true;
    scene.ambientColor = {0.1f, 0.2f, 0.3f, 0.9f};
    scene.ambientIntensity = 1.75f;
    scene.lightingQuality = LightingQuality::Performance;

    auto &root = scene.createEntity("Root");
    root.transform.position = {12.5f, -34.25f};
    root.transform.rotation = 0.75f;
    root.transform.scale = {2.0f, 3.0f};
    root.signalConnections.push_back({"body_entered", 2, "onEnter", true});

    SpriteComponent sprite;
    sprite.texturePath = "textures/hero.png";
    sprite.color = {0.8f, 0.7f, 0.6f, 1.0f};
    sprite.size = {64.0f, 96.0f};
    sprite.layer = -5;
    sprite.flipX = true;
    sprite.flipY = false;
    sprite.visible = true;
    sprite.shaderPath = "shaders/tint.spv";
    sprite.shaderParams.push_back({"intensity", 0.5f});
    sprite.shaderParams.push_back({"uvScale", Vec2{2.0f, 4.0f}});
    sprite.shaderParams.push_back({"tint", Vec4{0.1f, 0.2f, 0.3f, 0.4f}});
    sprite.useAtlas = true;
    sprite.atlasRegion = {16.0f, 32.0f, 64.0f, 48.0f};
    root.setComponent(sprite);

    AnimatedSprite2DComponent animSprite;
    animSprite.columns = 4;
    animSprite.rows = 2;
    animSprite.defaultClip = "run";
    animSprite.autoplay = true;
    animSprite.clips.push_back({"idle", 0, 1, 6.0f, true});
    animSprite.clips.push_back({"run", 2, 7, 12.5f, false});
    root.setComponent(animSprite);

    AnimationPlayerComponent animPlayer;
    animPlayer.defaultClip = "flash";
    animPlayer.autoplay = true;
    PropertyAnimationClip pclip;
    pclip.name = "flash";
    pclip.duration = 2.0f;
    pclip.loop = true;
    pclip.speed = 1.5f;
    PropertyAnimationTrack track;
    track.targetEntityId = root.id;
    track.propertyPath = "sprite.color";
    track.interpolation = PropertyAnimationInterpolation::Linear;
    track.keyframes.push_back({0.0f, Vec4{1.0f, 1.0f, 1.0f, 1.0f}});
    track.keyframes.push_back({1.0f, Vec4{1.0f, 0.0f, 0.0f, 0.5f}});
    pclip.tracks.push_back(track);
    PropertyAnimationTrack stepTrack;
    stepTrack.targetEntityId = 0;
    stepTrack.propertyPath = "script.label";
    stepTrack.interpolation = PropertyAnimationInterpolation::Step;
    stepTrack.keyframes.push_back({0.25f, std::string("hit")});
    pclip.tracks.push_back(stepTrack);
    animPlayer.clips.push_back(pclip);
    root.setComponent(animPlayer);

    Camera2DComponent cam;
    cam.zoom = 1.25f;
    cam.nearPlane = -10.0f;
    cam.farPlane = 10.0f;
    cam.primary = true;
    cam.ignoreRotation = true;
    cam.positionSmoothingEnabled = true;
    cam.positionSmoothingSpeed = 7.5f;
    cam.followOffset = {1.0f, -2.0f};
    cam.limitsEnabled = true;
    cam.limitLeft = -500.0f;
    cam.limitRight = 500.0f;
    cam.limitBottom = -300.0f;
    cam.limitTop = 300.0f;
    cam.shakeMaxOffset = 20.0f;
    cam.shakeMaxRotation = 0.08f;
    cam.shakeDecay = 2.5f;
    cam.followTarget = 2;
    root.setComponent(cam);

    Collider2DComponent collider;
    collider.shape = Collider2DShape::Circle;
    collider.offset = {0.5f, -0.5f};
    collider.size = {2.0f, 4.0f};
    collider.radius = 1.25f;
    collider.isTrigger = true;
    collider.hasDebugColor = true;
    collider.debugColor = {1.0f, 0.25f, 0.0f, 0.8f};
    root.setComponent(collider);

    Area2DComponent area;
    area.monitoring = true;
    area.monitorable = false;
    area.collisionLayer = 0b0010u;
    area.collisionMask = 0b1101u;
    root.setComponent(area);

    StaticBody2DComponent staticBody;
    staticBody.friction = 0.9f;
    staticBody.restitution = 0.1f;
    staticBody.constantLinearVelocity = {3.0f, 0.0f};
    staticBody.constantAngularVelocity = 0.2f;
    staticBody.collisionLayer = 4u;
    staticBody.collisionMask = 7u;
    root.setComponent(staticBody);

    AnimatableBody2DComponent animBody;
    animBody.friction = 0.4f;
    animBody.restitution = 0.2f;
    animBody.syncToPhysics = false;
    animBody.collisionLayer = 8u;
    animBody.collisionMask = 15u;
    root.setComponent(animBody);

    CharacterBody2DComponent charBody;
    charBody.motionMode = CharacterBody2DMotionMode::Floating;
    charBody.upDirection = {0.0f, 1.0f};
    charBody.floorMaxAngle = 35.0f;
    charBody.floorSnapLength = 0.25f;
    charBody.floorStopOnSlope = false;
    charBody.slideOnCeiling = false;
    charBody.wallMinSlideAngle = 10.0f;
    charBody.safeMargin = 0.01f;
    charBody.collisionLayer = 16u;
    charBody.collisionMask = 31u;
    root.setComponent(charBody);

    RigidBody2DComponent rigidBody;
    rigidBody.gravityScale = 0.5f;
    rigidBody.mass = 2.5f;
    rigidBody.linearDamping = 0.1f;
    rigidBody.angularDamping = 0.2f;
    rigidBody.friction = 0.7f;
    rigidBody.restitution = 0.3f;
    rigidBody.fixedRotation = true;
    rigidBody.canSleep = false;
    rigidBody.continuousCollision = true;
    rigidBody.inertia = 4.0f;
    rigidBody.collisionLayer = 32u;
    rigidBody.collisionMask = 63u;
    root.setComponent(rigidBody);

    AudioSourceComponent audio;
    audio.audioPath = "audio/theme.ogg";
    audio.volume = 0.65f;
    audio.pitch = 1.1f;
    audio.loop = true;
    audio.playOnStart = true;
    root.setComponent(audio);

    ScriptComponent script;
    script.scriptPath = "scripts/player.lua";
    script.properties.push_back({"active", true});
    script.properties.push_back({"hp", 100});
    script.properties.push_back({"speed", 240.5f});
    script.properties.push_back({"dir", Vec2{1.0f, -1.0f}});
    script.properties.push_back({"tint", Vec4{0.2f, 0.4f, 0.6f, 0.8f}});
    script.properties.push_back({"tag", std::string("hero")});
    root.setComponent(script);

    SceneInstanceComponent instance;
    instance.scenePath = "scenes/weapon.kscene";
    EntityOverride ov;
    ov.targetPath = {3, 7};
    ov.properties.push_back({"pos", Vec2{4.0f, -1.5f}});
    ov.properties.push_back({"sprite.visible", false});
    ov.removedComponents.push_back("audio_source");

    PointLight2DComponent addedLight;
    addedLight.color = {0.2f, 0.8f, 1.0f, 1.0f};
    addedLight.intensity = 1.8f;
    addedLight.radius = 6.5f;
    addedLight.falloff = 1.4f;
    addedLight.castShadows = true;
    addedLight.enabled = true;
    ov.addedComponents.push_back(addedLight);

    SpriteComponent addedSprite;
    addedSprite.texturePath = "textures/muzzle.png";
    addedSprite.color = {1.0f, 0.9f, 0.5f, 0.8f};
    addedSprite.size = {12.0f, 12.0f};
    addedSprite.layer = 4;
    addedSprite.flipX = false;
    addedSprite.flipY = true;
    addedSprite.visible = true;
    ov.addedComponents.push_back(addedSprite);

    instance.overrides.push_back(ov);
    root.setComponent(instance);

    TilemapComponent tilemap;
    tilemap.mapPath = "maps/level1.tmx";
    tilemap.pixelsPerUnit = 16.0f;
    tilemap.baseLayer = -10;
    tilemap.generateCollision = true;
    tilemap.visible = false;
    tilemap.tint = {0.9f, 0.8f, 0.7f, 1.0f};
    tilemap.textureFilter = TextureFilterOverride::Nearest;
    root.setComponent(tilemap);

    ParticleEmitter2DComponent emitter;
    emitter.emitting = false;
    emitter.oneShot = true;
    emitter.localSpace = true;
    emitter.maxParticles = 128;
    emitter.emissionRate = 45.0f;
    emitter.burstCount = 12;
    emitter.lifetimeMin = 0.2f;
    emitter.lifetimeMax = 1.5f;
    emitter.spawnOffset = {1.0f, 2.0f};
    emitter.spawnArea = {3.0f, 4.0f};
    emitter.directionAngle = 180.0f;
    emitter.spreadAngle = 60.0f;
    emitter.speedMin = 2.0f;
    emitter.speedMax = 5.0f;
    emitter.gravity = {0.0f, -9.8f};
    emitter.damping = 0.4f;
    emitter.rotationMin = -45.0f;
    emitter.rotationMax = 45.0f;
    emitter.angularVelocityMin = -90.0f;
    emitter.angularVelocityMax = 90.0f;
    emitter.sizeStart = 0.5f;
    emitter.sizeEnd = 0.1f;
    emitter.colorStart = {1.0f, 0.5f, 0.0f, 1.0f};
    emitter.colorEnd = {0.0f, 0.0f, 0.0f, 0.0f};
    emitter.texturePath = "textures/spark.png";
    emitter.layer = 3;
    emitter.additive = true;
    root.setComponent(emitter);

    PointLight2DComponent pointLight;
    pointLight.color = {1.0f, 0.9f, 0.7f, 1.0f};
    pointLight.intensity = 2.2f;
    pointLight.radius = 8.5f;
    pointLight.falloff = 1.6f;
    pointLight.castShadows = true;
    pointLight.enabled = false;
    root.setComponent(pointLight);

    DirectionalLight2DComponent dirLight;
    dirLight.color = {0.5f, 0.6f, 0.9f, 1.0f};
    dirLight.intensity = 0.75f;
    dirLight.enabled = true;
    root.setComponent(dirLight);

    LightOccluder2DComponent occluder;
    occluder.shape = LightOccluder2DShape::Polygon;
    occluder.offset = {0.2f, -0.3f};
    occluder.size = {2.0f, 2.0f};
    occluder.radius = 1.0f;
    occluder.polygon = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.5f, 1.0f}};
    occluder.closed = false;
    occluder.enabled = true;
    root.setComponent(occluder);

    auto &child = scene.createEntity("", root.id);
    child.id = std::numeric_limits<EntityId>::max() - 1;
    child.visible = false;
    child.enabled = false;
    child.transform.position = {0.0f, -0.0f};

    scene.syncNextId();
    return scene;
}

void assertScenesMatch(const kaira::shared::Scene &a, const kaira::shared::Scene &b)
{
    using namespace kaira::shared;

    CHECK(a.name == b.name);
    CHECK(a.lightingEnabled == b.lightingEnabled);
    CHECK(approxEqVec4(a.ambientColor, b.ambientColor));
    CHECK(approxEq(a.ambientIntensity, b.ambientIntensity));
    CHECK(a.lightingQuality == b.lightingQuality);
    CHECK(a.entities.size() == b.entities.size());
    if (a.entities.size() < 2 || b.entities.size() < 2) {
        return;
    }

    const auto &ra = a.entities[0];
    const auto &rb = b.entities[0];
    CHECK(ra.id == rb.id);
    CHECK(ra.parent == rb.parent);
    CHECK(ra.name == rb.name);
    CHECK(ra.visible == rb.visible);
    CHECK(ra.enabled == rb.enabled);
    CHECK(approxEqVec2(ra.transform.position, rb.transform.position));
    CHECK(approxEq(ra.transform.rotation, rb.transform.rotation));
    CHECK(approxEqVec2(ra.transform.scale, rb.transform.scale));
    CHECK(ra.signalConnections.size() == 1 && rb.signalConnections.size() == 1);
    if (rb.signalConnections.size() == 1) {
        CHECK(rb.signalConnections[0].signal == "body_entered");
        CHECK(rb.signalConnections[0].target == 2);
        CHECK(rb.signalConnections[0].method == "onEnter");
        CHECK(rb.signalConnections[0].oneShot);
    }

    CHECK(rb.components.size() == ra.components.size());

    const auto *sp = rb.getComponent<SpriteComponent>();
    CHECK(sp && sp->texturePath == "textures/hero.png" && sp->shaderPath == "shaders/tint.spv");
    if (sp) {
        CHECK(sp->layer == -5 && sp->flipX && !sp->flipY && sp->visible);
        CHECK(sp->shaderParams.size() == 3);
        if (sp->shaderParams.size() == 3) {
            CHECK(approxEq(std::get<float>(sp->shaderParams[0].value), 0.5f));
            CHECK(approxEqVec2(std::get<Vec2>(sp->shaderParams[1].value), Vec2{2.0f, 4.0f}));
            CHECK(approxEqVec4(std::get<Vec4>(sp->shaderParams[2].value), Vec4{0.1f, 0.2f, 0.3f, 0.4f}));
        }
        CHECK(sp->useAtlas);
        CHECK(approxEq(sp->atlasRegion.x, 16.0f));
        CHECK(approxEq(sp->atlasRegion.y, 32.0f));
        CHECK(approxEq(sp->atlasRegion.width, 64.0f));
        CHECK(approxEq(sp->atlasRegion.height, 48.0f));
    }

    const auto *as = rb.getComponent<AnimatedSprite2DComponent>();
    CHECK(as && as->columns == 4 && as->rows == 2 && as->defaultClip == "run" && as->autoplay);
    CHECK(as && as->clips.size() == 2 && as->clips[1].name == "run" && !as->clips[1].loop);

    const auto *ap = rb.getComponent<AnimationPlayerComponent>();
    CHECK(ap && ap->defaultClip == "flash" && ap->autoplay && ap->clips.size() == 1);
    if (ap && ap->clips.size() == 1) {
        CHECK(ap->clips[0].tracks.size() == 2);
        if (ap->clips[0].tracks.size() == 2) {
            CHECK(ap->clips[0].tracks[1].interpolation == PropertyAnimationInterpolation::Step);
            CHECK(std::get<std::string>(ap->clips[0].tracks[1].keyframes[0].value) == "hit");
        }
    }

    const auto *cam = rb.getComponent<Camera2DComponent>();
    CHECK(cam && cam->primary && cam->ignoreRotation && cam->positionSmoothingEnabled && cam->limitsEnabled);
    CHECK(cam && approxEq(cam->zoom, 1.25f) && cam->followTarget == 2);

    const auto *col = rb.getComponent<Collider2DComponent>();
    CHECK(col && col->shape == Collider2DShape::Circle && col->isTrigger && col->hasDebugColor);
    CHECK(col && approxEqVec4(col->debugColor, Vec4{1.0f, 0.25f, 0.0f, 0.8f}));

    const auto *area = rb.getComponent<Area2DComponent>();
    CHECK(area && area->monitoring && !area->monitorable && area->collisionLayer == 2u && area->collisionMask == 13u);

    const auto *sb = rb.getComponent<StaticBody2DComponent>();
    CHECK(sb && approxEq(sb->friction, 0.9f) && sb->collisionLayer == 4u && sb->collisionMask == 7u);

    const auto *ab = rb.getComponent<AnimatableBody2DComponent>();
    CHECK(ab && !ab->syncToPhysics && ab->collisionLayer == 8u && ab->collisionMask == 15u);

    const auto *cb = rb.getComponent<CharacterBody2DComponent>();
    CHECK(cb && cb->motionMode == CharacterBody2DMotionMode::Floating && !cb->floorStopOnSlope && !cb->slideOnCeiling);

    const auto *rbody = rb.getComponent<RigidBody2DComponent>();
    CHECK(rbody && rbody->fixedRotation && !rbody->canSleep && rbody->continuousCollision && approxEq(rbody->inertia, 4.0f));

    const auto *aud = rb.getComponent<AudioSourceComponent>();
    CHECK(aud && aud->audioPath == "audio/theme.ogg" && aud->loop && aud->playOnStart && approxEq(aud->volume, 0.65f));

    const auto *scr = rb.getComponent<ScriptComponent>();
    CHECK(scr && scr->scriptPath == "scripts/player.lua" && scr->properties.size() == 6);
    if (scr && scr->properties.size() == 6) {
        CHECK(std::get<bool>(scr->properties[0].value) == true);
        CHECK(std::get<int>(scr->properties[1].value) == 100);
        CHECK(std::get<std::string>(scr->properties[5].value) == "hero");
    }

    const auto *inst = rb.getComponent<SceneInstanceComponent>();
    CHECK(inst && inst->scenePath == "scenes/weapon.kscene" && inst->overrides.size() == 1);
    if (inst && inst->overrides.size() == 1) {
        const auto &ov = inst->overrides[0];
        CHECK(ov.targetPath.size() == 2 && ov.targetPath[1] == 7);
        CHECK(ov.properties.size() == 2);
        CHECK(ov.removedComponents.size() == 1 && ov.removedComponents[0] == "audio_source");
        CHECK(ov.addedComponents.size() == 2);
        if (ov.addedComponents.size() == 2) {
            const auto *addedLight = std::get_if<PointLight2DComponent>(&ov.addedComponents[0]);
            CHECK(addedLight != nullptr);
            if (addedLight != nullptr) {
                CHECK(approxEqVec4(addedLight->color, Vec4{0.2f, 0.8f, 1.0f, 1.0f}));
                CHECK(approxEq(addedLight->intensity, 1.8f));
                CHECK(approxEq(addedLight->radius, 6.5f));
                CHECK(approxEq(addedLight->falloff, 1.4f));
                CHECK(addedLight->castShadows && addedLight->enabled);
            }
            const auto *addedSprite = std::get_if<SpriteComponent>(&ov.addedComponents[1]);
            CHECK(addedSprite != nullptr);
            if (addedSprite != nullptr) {
                CHECK(addedSprite->texturePath == "textures/muzzle.png");
                CHECK(approxEqVec4(addedSprite->color, Vec4{1.0f, 0.9f, 0.5f, 0.8f}));
                CHECK(approxEqVec2(addedSprite->size, Vec2{12.0f, 12.0f}));
                CHECK(addedSprite->layer == 4 && !addedSprite->flipX && addedSprite->flipY && addedSprite->visible);
            }
        }
    }

    const auto *tm = rb.getComponent<TilemapComponent>();
    CHECK(tm && tm->mapPath == "maps/level1.tmx" && tm->textureFilter == TextureFilterOverride::Nearest && !tm->visible);

    const auto *pe = rb.getComponent<ParticleEmitter2DComponent>();
    CHECK(pe && !pe->emitting && pe->oneShot && pe->localSpace && pe->additive && pe->maxParticles == 128);
    CHECK(pe && pe->texturePath == "textures/spark.png");

    const auto *pl = rb.getComponent<PointLight2DComponent>();
    CHECK(pl && pl->castShadows && !pl->enabled && approxEq(pl->radius, 8.5f));

    const auto *dl = rb.getComponent<DirectionalLight2DComponent>();
    CHECK(dl && dl->enabled && approxEq(dl->intensity, 0.75f));

    const auto *occ = rb.getComponent<LightOccluder2DComponent>();
    CHECK(occ && occ->shape == LightOccluder2DShape::Polygon && !occ->closed && occ->polygon.size() == 3);
    CHECK(occ && occ->polygon.size() == 3 && approxEqVec2(occ->polygon[2], Vec2{0.5f, 1.0f}));

    CHECK(b.entities[1].id == std::numeric_limits<EntityId>::max() - 1);
    CHECK(b.entities[1].parent == ra.id);
    CHECK(b.entities[1].name.empty());
    CHECK(!b.entities[1].visible);
    CHECK(!b.entities[1].enabled);
}

void testBinarySceneRoundTrips()
{
    using namespace kaira::shared;

    Scene empty;
    std::vector<std::uint8_t> emptyBytes;
    CHECK(saveSceneBinaryToBytes(empty, emptyBytes).ok);
    Scene loadedEmpty;
    CHECK(loadSceneBinaryFromBytes(emptyBytes, loadedEmpty).ok);
    CHECK(loadedEmpty.name == "Untitled Scene");
    CHECK(loadedEmpty.entities.empty());

    const Scene full = buildFullTestScene();
    std::vector<std::uint8_t> bytes;
    CHECK(saveSceneBinaryToBytes(full, bytes).ok);

    Scene fromBytes;
    const auto bytesResult = loadSceneBinaryFromBytes(bytes, fromBytes);
    CHECK(bytesResult.ok);
    CHECK(bytesResult.loadedVersion == static_cast<int>(kBinarySceneFormatVersion));
    assertScenesMatch(full, fromBytes);

    Scene fromBuffer;
    CHECK(loadSceneBinaryFromBuffer(bytes.data(), bytes.size(), fromBuffer).ok);
    assertScenesMatch(full, fromBuffer);

    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    CHECK(saveSceneBinaryToStream(full, ss).ok);
    ss.seekg(0);
    Scene fromStream;
    CHECK(loadSceneBinaryFromStream(ss, fromStream).ok);
    assertScenesMatch(full, fromStream);

    const std::filesystem::path tmpFile = std::filesystem::temp_directory_path() / "kaira_test_scene.ksceneb";
    CHECK(saveSceneBinary(full, tmpFile.string()).ok);
    Scene fromFile;
    CHECK(loadSceneBinary(tmpFile.string(), fromFile).ok);
    assertScenesMatch(full, fromFile);
    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);
}

void testBinarySceneValidation()
{
    using namespace kaira::shared;

    Scene out;
    CHECK(!loadSceneBinaryFromBytes({}, out).ok);
    CHECK(!loadSceneBinaryFromBuffer(nullptr, 4, out).ok);

    const Scene full = buildFullTestScene();
    std::vector<std::uint8_t> validBytes;
    CHECK(saveSceneBinaryToBytes(full, validBytes).ok);
    CHECK(validBytes.size() >= 16);
    if (validBytes.size() < 16) {
        return;
    }

    auto badMagic = validBytes;
    badMagic[0] = 'X';
    CHECK(!loadSceneBinaryFromBytes(badMagic, out).ok);

    auto badVersion = validBytes;
    badVersion[4] = 99;
    CHECK(!loadSceneBinaryFromBytes(badVersion, out).ok);

    std::vector<std::uint8_t> truncatedHeader(validBytes.begin(), validBytes.begin() + 6);
    CHECK(!loadSceneBinaryFromBytes(truncatedHeader, out).ok);

    std::vector<std::uint8_t> truncatedPayload(validBytes.begin(), validBytes.end() - 1);
    CHECK(!loadSceneBinaryFromBytes(truncatedPayload, out).ok);

    auto trailing = validBytes;
    trailing.push_back(0xAA);
    CHECK(!loadSceneBinaryFromBytes(trailing, out).ok);

    // bogus string length right after header (magic 4 + version 4 + flags 4 = offset 12)
    auto badStringLen = validBytes;
    badStringLen[12] = 0xFF;
    badStringLen[13] = 0xFF;
    badStringLen[14] = 0xFF;
    badStringLen[15] = 0x7F;
    CHECK(!loadSceneBinaryFromBytes(badStringLen, out).ok);

    CHECK(binaryScenePathFor("scenes/main.kscene") == "scenes/main.ksceneb");
    CHECK(binaryScenePathFor("scenes/MAIN.KSCENE") == "scenes/MAIN.ksceneb");
    CHECK(binaryScenePathFor("scenes/custom") == "scenes/custom.ksceneb");
}

void testBinarySceneV1BackCompat()
{
    using namespace kaira::shared;

    // hand-encode a v1 .ksceneb containing a SceneInstanceComponent override without v2 structural override lists
    std::vector<std::uint8_t> v1Bytes;
    detail::BinaryWriter writer(v1Bytes);
    CHECK(writer.writeBytes(detail::kBinarySceneMagic.data(), detail::kBinarySceneMagic.size()));
    CHECK(writer.writeU32(1u)); // v1 format version
    CHECK(writer.writeU32(0u)); // flags
    CHECK(writer.writeString("Legacy V1 Scene"));
    CHECK(writer.writeBool(false)); // lightingEnabled
    CHECK(writer.writeVec4({0.15f, 0.15f, 0.2f, 1.0f}));
    CHECK(writer.writeF32(1.0f)); // ambientIntensity
    CHECK(writer.writeU8(1u)); // LightingQuality::Quality
    CHECK(writer.writeCount(1u, "entities"));

    CHECK(writer.writeU64(1u)); // entity id
    CHECK(writer.writeU64(kInvalidEntityId)); // parent
    CHECK(writer.writeString("InstanceRoot"));
    CHECK(writer.writeVec2({0.0f, 0.0f})); // position
    CHECK(writer.writeF32(0.0f)); // rotation
    CHECK(writer.writeVec2({1.0f, 1.0f})); // scale
    CHECK(writer.writeCount(0u, "signal connections"));
    CHECK(writer.writeCount(1u, "components"));

    CHECK(writer.writeU8(static_cast<std::uint8_t>(detail::BinaryComponentTag::SceneInstance)));
    CHECK(writer.writeString("scenes/sub.kscene"));
    CHECK(writer.writeCount(1u, "scene instance overrides"));
    CHECK(writer.writeCount(1u, "override target path"));
    CHECK(writer.writeU64(2u));
    CHECK(writer.writeCount(1u, "override properties"));
    CHECK(writer.writeString("pos"));
    CHECK(detail::writeOverrideValue(writer, Vec2{3.5f, -2.0f}));

    Scene loaded;
    const SceneIoResult result = loadSceneBinaryFromBytes(v1Bytes, loaded);
    CHECK(result.ok);
    CHECK(result.loadedVersion == 1);
    CHECK(loaded.name == "Legacy V1 Scene");
    CHECK(loaded.entities.size() == 1);
    if (loaded.entities.size() != 1) {
        return;
    }
    CHECK(loaded.entities[0].visible);
    CHECK(loaded.entities[0].enabled);

    const auto *inst = loaded.entities[0].getComponent<SceneInstanceComponent>();
    CHECK(inst != nullptr);
    if (inst == nullptr) {
        return;
    }
    CHECK(inst->scenePath == "scenes/sub.kscene");
    CHECK(inst->overrides.size() == 1);
    if (inst->overrides.size() == 1) {
        const auto &ov = inst->overrides[0];
        CHECK(ov.targetPath.size() == 1 && ov.targetPath[0] == 2u);
        CHECK(ov.properties.size() == 1 && ov.properties[0].property == "pos");
        CHECK(approxEqVec2(std::get<Vec2>(ov.properties[0].value), Vec2{3.5f, -2.0f}));
        CHECK(ov.removedComponents.empty());
        CHECK(ov.addedComponents.empty());
    }
}

void testBinaryProjectRoundTripsAndValidation()
{
    using namespace kaira::shared;

    Project project;
    project.name = "CookedGame";
    project.kairaVersion = "0.86.0";
    project.entryScene = "scenes/title.kscene";
    project.textureFilter = TextureFilter::Nearest;
    project.gravity = {0.0f, -20.0f};
    project.scriptingMode = ScriptingMode::Hybrid;
    project.cppBuildDir = "build/release";
    project.cppTarget = "game_app";
    project.cppExecutable = "bin/game_app";
    project.icon = "assets/icon.png";

    std::vector<std::uint8_t> bytes;
    CHECK(saveProjectBinaryToBytes(project, bytes).ok);

    Project loaded;
    const auto loadResult = loadProjectBinaryFromBytes(bytes, loaded);
    CHECK(loadResult.ok);
    CHECK(loadResult.loadedVersion == static_cast<int>(kBinaryProjectFormatVersion));
    CHECK(loaded.formatVersion == kProjectFormatVersion);
    CHECK(loaded.name == project.name);
    CHECK(loaded.kairaVersion == project.kairaVersion);
    CHECK(loaded.entryScene == project.entryScene);
    CHECK(loaded.textureFilter == TextureFilter::Nearest);
    CHECK(approxEqVec2(loaded.gravity, project.gravity));
    CHECK(loaded.scriptingMode == ScriptingMode::Hybrid);
    CHECK(loaded.cppBuildDir == project.cppBuildDir);
    CHECK(loaded.cppTarget == project.cppTarget);
    CHECK(loaded.cppExecutable == project.cppExecutable);
    CHECK(loaded.icon == project.icon);

    // v1 binary project manifest (without icon field) should remain loadable
    std::vector<std::uint8_t> v1Bytes;
    detail::BinaryWriter v1Writer(v1Bytes);
    CHECK(v1Writer.writeBytes(detail::kBinaryProjectMagic.data(), detail::kBinaryProjectMagic.size()));
    CHECK(v1Writer.writeU32(1u));
    CHECK(v1Writer.writeU32(0u));
    CHECK(v1Writer.writeU32(static_cast<std::uint32_t>(kProjectFormatVersion)));
    CHECK(v1Writer.writeString("LegacyGame"));
    CHECK(v1Writer.writeString("0.86.0"));
    CHECK(v1Writer.writeString("scenes/main.kscene"));
    CHECK(v1Writer.writeU8(0u));
    CHECK(v1Writer.writeVec2({0.0f, -9.81f}));
    CHECK(v1Writer.writeU8(0u));
    CHECK(v1Writer.writeString(""));
    CHECK(v1Writer.writeString(""));
    CHECK(v1Writer.writeString(""));
    Project v1Loaded;
    const auto v1Result = loadProjectBinaryFromBytes(v1Bytes, v1Loaded);
    CHECK(v1Result.ok);
    CHECK(v1Result.loadedVersion == 1);
    CHECK(v1Loaded.name == "LegacyGame");
    CHECK(v1Loaded.icon.empty());

    CHECK(bytes.size() >= 8);
    if (bytes.size() < 8) {
        return;
    }

    auto badMagic = bytes;
    badMagic[0] = 'Z';
    CHECK(!loadProjectBinaryFromBytes(badMagic, loaded).ok);

    auto badVersion = bytes;
    badVersion[4] = 42;
    CHECK(!loadProjectBinaryFromBytes(badVersion, loaded).ok);

    std::vector<std::uint8_t> truncated(bytes.begin(), bytes.end() - 2);
    CHECK(!loadProjectBinaryFromBytes(truncated, loaded).ok);

    auto trailing = bytes;
    trailing.push_back(0);
    CHECK(!loadProjectBinaryFromBytes(trailing, loaded).ok);
}

} // namespace

int main()
{
    testBinarySceneRoundTrips();
    testBinarySceneValidation();
    testBinarySceneV1BackCompat();
    testBinaryProjectRoundTripsAndValidation();
    if (g_failures != 0) {
        std::cerr << "test_binary_serializer failed with " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "test_binary_serializer passed\n";
    return 0;
}
