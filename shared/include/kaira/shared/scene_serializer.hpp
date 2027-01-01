// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/scene.hpp>

#include <cstdint>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>

namespace kaira::shared
{

/// current `.kscene` text format version
inline constexpr int kSceneFormatVersion = 16;

/// outcome of loading or saving a `.kscene` file
struct SceneIoResult {
    bool ok = false; ///< true on success
    std::string error; ///< human-readable error message when `ok` is false
    int loadedVersion = 0; ///< format version read from disk on load (0 if not applicable)
    bool migrated = false; ///< true when an older format version was migrated in memory
};

namespace detail
{

inline int boolToInt(bool value)
{
    return value ? 1 : 0;
}

inline bool intToBool(int value)
{
    return value != 0;
}

inline SceneIoResult parseHeader(std::istream &in, int &outVersion)
{
    std::string line;
    if (!std::getline(in, line)) {
        return {false, "scene file is empty"};
    }

    std::istringstream header(line);
    header.imbue(std::locale::classic());
    std::string magic;
    int version = 0;
    std::string trailing;
    if (!(header >> magic >> version) || (header >> trailing) || magic != "kaira_scene") {
        return {false, "invalid scene file header"};
    }
    if (version != kSceneFormatVersion && version != 15 && version != 14 && version != 13 && version != 12 && version != 11 && version != 10 && version != 9
        && version != 8 && version != 7 && version != 6 && version != 5) {
        return {false, "unsupported scene format version " + std::to_string(version) + " (expected: " + std::to_string(kSceneFormatVersion) + ")"};
    }
    outVersion = version;
    return {true, {}, version, false};
}

inline SceneIoResult parseEntityLine(std::istringstream &iss, std::size_t lineNumber, Scene &loaded, Entity *&currentEntity)
{
    Entity entity;
    if (!(iss >> entity.id >> entity.parent >> std::quoted(entity.name))) {
        return {false, "invalid entity declaration on line " + std::to_string(lineNumber)};
    }
    if (entity.id == kInvalidEntityId) {
        return {false, "invalid entity id on line " + std::to_string(lineNumber)};
    }
    loaded.entities.push_back(std::move(entity));
    currentEntity = &loaded.entities.back();
    return {true, {}};
}

inline SceneIoResult parseSpriteLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    SpriteComponent sprite;
    int flipX = 0;
    int flipY = 0;
    int visible = 1;
    if (!(iss >> std::quoted(sprite.texturePath) >> sprite.color.x >> sprite.color.y >> sprite.color.z >> sprite.color.w >> sprite.size.x >> sprite.size.y
          >> sprite.layer >> flipX >> flipY >> visible)) {
        return {false, "invalid sprite on line " + std::to_string(lineNumber)};
    }
    sprite.flipX = intToBool(flipX);
    sprite.flipY = intToBool(flipY);
    sprite.visible = intToBool(visible);
    entity.setComponent(std::move(sprite));
    return {true, {}};
}

inline SceneIoResult parseSpriteAtlasLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *sprite = entity.getComponent<SpriteComponent>();
    if (sprite == nullptr) {
        return {false, "sprite_atlas without sprite on line " + std::to_string(lineNumber)};
    }
    SpriteAtlasRegion region;
    if (!(iss >> region.x >> region.y >> region.width >> region.height)) {
        return {false, "invalid sprite_atlas on line " + std::to_string(lineNumber)};
    }
    sprite->useAtlas = true;
    sprite->atlasRegion = region;
    return {true, {}};
}

inline SceneIoResult parseSpriteShaderLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *sprite = entity.getComponent<SpriteComponent>();
    if (sprite == nullptr) {
        return {false, "sprite_shader without sprite on line " + std::to_string(lineNumber)};
    }
    if (!(iss >> std::quoted(sprite->shaderPath))) {
        return {false, "invalid sprite_shader on line " + std::to_string(lineNumber)};
    }
    return {true, {}};
}

inline SceneIoResult parseSpriteParamLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *sprite = entity.getComponent<SpriteComponent>();
    if (sprite == nullptr) {
        return {false, "sprite_param without sprite on line " + std::to_string(lineNumber)};
    }

    std::string name;
    std::string type;
    if (!(iss >> std::quoted(name) >> type)) {
        return {false, "invalid sprite_param on line " + std::to_string(lineNumber)};
    }

    if (type == "float") {
        float value = 0.0f;
        if (!(iss >> value)) {
            return {false, "invalid float sprite_param on line " + std::to_string(lineNumber)};
        }
        sprite->shaderParams.push_back({std::move(name), value});
        return {true, {}};
    }
    if (type == "vec2") {
        Vec2 value{};
        if (!(iss >> value.x >> value.y)) {
            return {false, "invalid vec2 sprite_param on line " + std::to_string(lineNumber)};
        }
        sprite->shaderParams.push_back({std::move(name), value});
        return {true, {}};
    }
    if (type == "vec4") {
        Vec4 value{};
        if (!(iss >> value.x >> value.y >> value.z >> value.w)) {
            return {false, "invalid vec4 sprite_param on line " + std::to_string(lineNumber)};
        }
        sprite->shaderParams.push_back({std::move(name), value});
        return {true, {}};
    }
    return {false, "unsupported sprite_param type '" + type + "' on line " + std::to_string(lineNumber)};
}

inline SceneIoResult parseAnimatedSprite2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    AnimatedSprite2DComponent anim;
    int autoplay = 1;
    if (!(iss >> anim.columns >> anim.rows >> autoplay >> std::quoted(anim.defaultClip))) {
        return {false, "invalid animated_sprite2d on line " + std::to_string(lineNumber)};
    }
    if (anim.columns < 1 || anim.rows < 1) {
        return {false, "invalid animated_sprite2d grid dimensions on line " + std::to_string(lineNumber)};
    }
    anim.autoplay = intToBool(autoplay);
    entity.setComponent(std::move(anim));
    return {true, {}};
}

inline SceneIoResult parseAnimClipLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *anim = entity.getComponent<AnimatedSprite2DComponent>();
    if (anim == nullptr) {
        return {false, "anim_clip without animated_sprite2d on line " + std::to_string(lineNumber)};
    }

    SpriteAnimationClip clip;
    int loop = 1;
    if (!(iss >> std::quoted(clip.name) >> clip.startFrame >> clip.endFrame >> clip.fps >> loop)) {
        return {false, "invalid anim_clip on line " + std::to_string(lineNumber)};
    }
    if (clip.name.empty()) {
        return {false, "empty anim_clip name on line " + std::to_string(lineNumber)};
    }
    if (clip.startFrame < 0 || clip.endFrame < clip.startFrame) {
        return {false, "invalid anim_clip frame range on line " + std::to_string(lineNumber)};
    }
    clip.loop = intToBool(loop);

    for (auto &existing : anim->clips) {
        if (existing.name == clip.name) {
            existing = std::move(clip);
            return {true, {}};
        }
    }
    anim->clips.push_back(std::move(clip));
    return {true, {}};
}

inline SceneIoResult parseCamera2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    Camera2DComponent camera;
    int primary = 0;
    if (!(iss >> camera.zoom >> camera.nearPlane >> camera.farPlane >> primary)) {
        return {false, "invalid camera2d on line " + std::to_string(lineNumber)};
    }
    camera.primary = intToBool(primary);
    int ignoreRotation = 0;
    if (iss >> ignoreRotation) {
        camera.ignoreRotation = intToBool(ignoreRotation);
        int smoothingEnabled = 0;
        if (iss >> smoothingEnabled >> camera.positionSmoothingSpeed >> camera.followOffset.x >> camera.followOffset.y) {
            camera.positionSmoothingEnabled = intToBool(smoothingEnabled);
            int limitsEnabled = 0;
            if (iss >> limitsEnabled >> camera.limitLeft >> camera.limitRight >> camera.limitBottom >> camera.limitTop) {
                camera.limitsEnabled = intToBool(limitsEnabled);
                if (iss >> camera.shakeMaxOffset >> camera.shakeMaxRotation >> camera.shakeDecay) {
                    iss >> camera.followTarget;
                }
            }
        }
    }
    entity.setComponent(camera);
    return {true, {}};
}

inline SceneIoResult parseCollider2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    Collider2DComponent collider;
    std::string shapeName;
    int isTrigger = 0;
    if (!(iss >> shapeName >> collider.offset.x >> collider.offset.y >> collider.size.x >> collider.size.y >> collider.radius >> isTrigger)) {
        return {false, "invalid collider2d on line " + std::to_string(lineNumber)};
    }
    if (shapeName == "circle") {
        collider.shape = Collider2DShape::Circle;
    } else if (shapeName == "box") {
        collider.shape = Collider2DShape::Box;
    } else {
        return {false, "invalid collider2d shape on line " + std::to_string(lineNumber)};
    }
    collider.isTrigger = intToBool(isTrigger);
    int hasDebugColor = 0;
    if (iss >> hasDebugColor >> collider.debugColor.r >> collider.debugColor.g >> collider.debugColor.b >> collider.debugColor.a) {
        collider.hasDebugColor = intToBool(hasDebugColor);
    }
    entity.setComponent(collider);
    return {true, {}};
}

inline SceneIoResult parseArea2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    Area2DComponent area;
    int monitoring = 1;
    int monitorable = 1;
    if (!(iss >> monitoring >> monitorable)) {
        return {false, "invalid area2d on line " + std::to_string(lineNumber)};
    }
    area.monitoring = intToBool(monitoring);
    area.monitorable = intToBool(monitorable);
    std::uint32_t layer = 1u;
    std::uint32_t mask = 1u;
    if (iss >> layer >> mask) {
        area.collisionLayer = layer;
        area.collisionMask = mask;
    }
    entity.setComponent(area);
    return {true, {}};
}

inline SceneIoResult parseCharacterBody2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    CharacterBody2DComponent body;
    std::string modeName;
    int floorStopOnSlope = 1;
    int slideOnCeiling = 1;
    if (!(iss >> modeName >> body.upDirection.x >> body.upDirection.y >> body.floorMaxAngle >> body.floorSnapLength >> floorStopOnSlope >> slideOnCeiling
          >> body.wallMinSlideAngle >> body.safeMargin)) {
        return {false, "invalid characterbody2d on line " + std::to_string(lineNumber)};
    }
    if (modeName == "floating") {
        body.motionMode = CharacterBody2DMotionMode::Floating;
    } else if (modeName == "grounded") {
        body.motionMode = CharacterBody2DMotionMode::Grounded;
    } else {
        return {false, "invalid characterbody2d motion mode on line " + std::to_string(lineNumber)};
    }
    body.floorStopOnSlope = intToBool(floorStopOnSlope);
    body.slideOnCeiling = intToBool(slideOnCeiling);
    std::uint32_t layer = 1u;
    std::uint32_t mask = 1u;
    if (iss >> layer >> mask) {
        body.collisionLayer = layer;
        body.collisionMask = mask;
    }
    entity.setComponent(body);
    return {true, {}};
}

inline SceneIoResult parseStaticBody2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    StaticBody2DComponent body;
    if (!(iss >> body.friction >> body.restitution >> body.constantLinearVelocity.x >> body.constantLinearVelocity.y >> body.constantAngularVelocity)) {
        return {false, "invalid staticbody2d on line " + std::to_string(lineNumber)};
    }
    std::uint32_t layer = 1u;
    std::uint32_t mask = 1u;
    if (iss >> layer >> mask) {
        body.collisionLayer = layer;
        body.collisionMask = mask;
    }
    entity.setComponent(body);
    return {true, {}};
}

inline SceneIoResult parseAnimatableBody2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    AnimatableBody2DComponent body;
    int syncToPhysics = 1;
    if (!(iss >> body.friction >> body.restitution >> syncToPhysics)) {
        return {false, "invalid animatablebody2d on line " + std::to_string(lineNumber)};
    }
    body.syncToPhysics = intToBool(syncToPhysics);
    std::uint32_t layer = 1u;
    std::uint32_t mask = 1u;
    if (iss >> layer >> mask) {
        body.collisionLayer = layer;
        body.collisionMask = mask;
    }
    entity.setComponent(body);
    return {true, {}};
}

inline SceneIoResult parseRigidBody2DLine(std::istringstream &iss, std::size_t lineNumber, int loadedVersion, Entity &entity)
{
    if (loadedVersion <= 6) {
        std::string typeName;
        float gravityScale = 1.0f;
        float mass = 1.0f;
        float linearDamping = 0.0f;
        float friction = 0.3f;
        float restitution = 0.0f;
        int fixedRotation = 0;
        if (!(iss >> typeName >> gravityScale >> mass >> linearDamping >> friction >> restitution >> fixedRotation)) {
            return {false, "invalid rigidbody2d on line " + std::to_string(lineNumber)};
        }
        if (typeName == "static") {
            StaticBody2DComponent body;
            body.friction = friction;
            body.restitution = restitution;
            entity.setComponent(body);
            return {true, {}};
        }
        if (typeName == "kinematic") {
            AnimatableBody2DComponent body;
            body.friction = friction;
            body.restitution = restitution;
            entity.setComponent(body);
            return {true, {}};
        }
        if (typeName == "dynamic") {
            RigidBody2DComponent body;
            body.gravityScale = gravityScale;
            body.mass = mass;
            body.linearDamping = linearDamping;
            body.friction = friction;
            body.restitution = restitution;
            body.fixedRotation = intToBool(fixedRotation);
            entity.setComponent(body);
            return {true, {}};
        }
        return {false, "invalid rigidbody2d type on line " + std::to_string(lineNumber)};
    }

    RigidBody2DComponent body;
    int fixedRotation = 0;
    int canSleep = 1;
    int continuousCollision = 0;
    if (!(iss >> body.gravityScale >> body.mass >> body.linearDamping >> body.angularDamping >> body.friction >> body.restitution >> fixedRotation >> canSleep
          >> continuousCollision >> body.inertia)) {
        return {false, "invalid rigidbody2d on line " + std::to_string(lineNumber)};
    }
    body.fixedRotation = intToBool(fixedRotation);
    body.canSleep = intToBool(canSleep);
    body.continuousCollision = intToBool(continuousCollision);
    std::uint32_t layer = 1u;
    std::uint32_t mask = 1u;
    if (iss >> layer >> mask) {
        body.collisionLayer = layer;
        body.collisionMask = mask;
    }
    entity.setComponent(body);
    return {true, {}};
}

inline SceneIoResult parseAudioSourceLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    AudioSourceComponent source;
    int loop = 0;
    int playOnStart = 0;
    if (!(iss >> std::quoted(source.audioPath) >> source.volume >> source.pitch >> loop >> playOnStart)) {
        return {false, "invalid audio_source on line " + std::to_string(lineNumber)};
    }
    source.loop = intToBool(loop);
    source.playOnStart = intToBool(playOnStart);
    entity.setComponent(std::move(source));
    return {true, {}};
}

inline SceneIoResult
parseOverrideValue(std::istringstream &iss, const std::string &typeTag, std::size_t lineNumber, const char *contextLabel, OverrideValue &outValue)
{
    if (typeTag == "bool") {
        int raw = 0;
        if (!(iss >> raw)) {
            return {false, std::string("invalid bool ") + contextLabel + " on line " + std::to_string(lineNumber)};
        }
        outValue = intToBool(raw);
        return {true, {}};
    }
    if (typeTag == "int") {
        int raw = 0;
        if (!(iss >> raw)) {
            return {false, std::string("invalid int ") + contextLabel + " on line " + std::to_string(lineNumber)};
        }
        outValue = raw;
        return {true, {}};
    }
    if (typeTag == "float") {
        float raw = 0.0f;
        if (!(iss >> raw)) {
            return {false, std::string("invalid float ") + contextLabel + " on line " + std::to_string(lineNumber)};
        }
        outValue = raw;
        return {true, {}};
    }
    if (typeTag == "vec2") {
        Vec2 raw{0.0f, 0.0f};
        if (!(iss >> raw.x >> raw.y)) {
            return {false, std::string("invalid vec2 ") + contextLabel + " on line " + std::to_string(lineNumber)};
        }
        outValue = raw;
        return {true, {}};
    }
    if (typeTag == "vec4") {
        Vec4 raw{0.0f, 0.0f, 0.0f, 0.0f};
        if (!(iss >> raw.x >> raw.y >> raw.z >> raw.w)) {
            return {false, std::string("invalid vec4 ") + contextLabel + " on line " + std::to_string(lineNumber)};
        }
        outValue = raw;
        return {true, {}};
    }
    if (typeTag == "string") {
        std::string raw;
        if (!(iss >> std::quoted(raw))) {
            return {false, std::string("invalid string ") + contextLabel + " on line " + std::to_string(lineNumber)};
        }
        outValue = std::move(raw);
        return {true, {}};
    }
    return {false, std::string("unknown ") + contextLabel + " value type '" + typeTag + "' on line " + std::to_string(lineNumber)};
}

inline SceneIoResult parseScriptLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    ScriptComponent script;
    if (!(iss >> std::quoted(script.scriptPath))) {
        return {false, "invalid script on line " + std::to_string(lineNumber)};
    }
    entity.setComponent(std::move(script));
    return {true, {}};
}

inline SceneIoResult parseScriptPropLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *script = entity.getComponent<ScriptComponent>();
    if (script == nullptr) {
        return {false, "script_prop without script on line " + std::to_string(lineNumber)};
    }

    std::string propName;
    std::string typeTag;
    if (!(iss >> std::quoted(propName) >> typeTag)) {
        return {false, "invalid script_prop header on line " + std::to_string(lineNumber)};
    }
    if (propName.empty()) {
        return {false, "empty script_prop name on line " + std::to_string(lineNumber)};
    }

    OverrideValue value;
    const SceneIoResult valueResult = parseOverrideValue(iss, typeTag, lineNumber, "script_prop", value);
    if (!valueResult.ok) {
        return valueResult;
    }

    for (auto &existing : script->properties) {
        if (existing.name == propName) {
            existing.value = std::move(value);
            return {true, {}};
        }
    }
    script->properties.push_back(ScriptProperty{std::move(propName), std::move(value)});
    return {true, {}};
}

inline SceneIoResult parseAnimationPlayerLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    AnimationPlayerComponent player;
    int autoplay = 0;
    if (!(iss >> autoplay >> std::quoted(player.defaultClip))) {
        return {false, "invalid animation_player on line " + std::to_string(lineNumber)};
    }
    player.autoplay = intToBool(autoplay);
    entity.setComponent(std::move(player));
    return {true, {}};
}

inline SceneIoResult parsePropAnimClipLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *player = entity.getComponent<AnimationPlayerComponent>();
    if (player == nullptr) {
        return {false, "prop_anim_clip without animation_player on line " + std::to_string(lineNumber)};
    }

    PropertyAnimationClip clip;
    int loop = 0;
    if (!(iss >> std::quoted(clip.name) >> clip.duration >> loop >> clip.speed)) {
        return {false, "invalid prop_anim_clip on line " + std::to_string(lineNumber)};
    }
    if (clip.name.empty()) {
        return {false, "empty prop_anim_clip name on line " + std::to_string(lineNumber)};
    }
    if (clip.duration < 0.0f) {
        return {false, "invalid prop_anim_clip duration on line " + std::to_string(lineNumber)};
    }
    clip.loop = intToBool(loop);
    player->clips.push_back(std::move(clip));
    return {true, {}};
}

inline SceneIoResult parsePropAnimTrackLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *player = entity.getComponent<AnimationPlayerComponent>();
    if (player == nullptr || player->clips.empty()) {
        return {false, "prop_anim_track without prop_anim_clip on line " + std::to_string(lineNumber)};
    }

    PropertyAnimationTrack track;
    std::string interpToken;
    if (!(iss >> track.targetEntityId >> std::quoted(track.propertyPath) >> interpToken)) {
        return {false, "invalid prop_anim_track on line " + std::to_string(lineNumber)};
    }
    if (track.propertyPath.empty()) {
        return {false, "empty prop_anim_track property path on line " + std::to_string(lineNumber)};
    }
    if (interpToken == "step") {
        track.interpolation = PropertyAnimationInterpolation::Step;
    } else if (interpToken == "linear") {
        track.interpolation = PropertyAnimationInterpolation::Linear;
    } else {
        return {false, "invalid prop_anim_track interpolation mode on line " + std::to_string(lineNumber)};
    }
    player->clips.back().tracks.push_back(std::move(track));
    return {true, {}};
}

inline SceneIoResult parsePropAnimKeyLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *player = entity.getComponent<AnimationPlayerComponent>();
    if (player == nullptr || player->clips.empty() || player->clips.back().tracks.empty()) {
        return {false, "prop_anim_key without prop_anim_track on line " + std::to_string(lineNumber)};
    }

    PropertyKeyframe key;
    std::string typeTag;
    if (!(iss >> key.time >> typeTag)) {
        return {false, "invalid prop_anim_key on line " + std::to_string(lineNumber)};
    }
    if (key.time < 0.0f) {
        return {false, "invalid prop_anim_key time on line " + std::to_string(lineNumber)};
    }
    const SceneIoResult valueResult = parseOverrideValue(iss, typeTag, lineNumber, "prop_anim_key", key.value);
    if (!valueResult.ok) {
        return valueResult;
    }
    player->clips.back().tracks.back().keyframes.push_back(std::move(key));
    return {true, {}};
}

inline SceneIoResult parseTargetPath(const std::string &token, std::size_t lineNumber, std::vector<std::uint64_t> &outPath)
{
    outPath.clear();
    std::istringstream pathStream(token);
    std::string part;
    while (std::getline(pathStream, part, '/')) {
        if (part.empty()) {
            return {false, "invalid override target path on line " + std::to_string(lineNumber)};
        }
        std::uint64_t id = 0;
        std::istringstream idStream(part);
        if (!(idStream >> id) || id == kInvalidEntityId || !(idStream >> std::ws).eof()) {
            return {false, "invalid override target id on line " + std::to_string(lineNumber)};
        }
        outPath.push_back(id);
    }
    if (outPath.empty()) {
        return {false, "empty override target path on line " + std::to_string(lineNumber)};
    }
    return {true, {}};
}

inline SceneIoResult parseSceneInstanceLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    SceneInstanceComponent instance;
    if (!(iss >> std::quoted(instance.scenePath))) {
        return {false, "invalid scene_instance on line " + std::to_string(lineNumber)};
    }
    entity.setComponent(std::move(instance));
    return {true, {}};
}

inline SceneIoResult parseTilemapLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    TilemapComponent tilemap;
    int collisionFlag = 0;
    int visibleFlag = 0;
    if (!(iss >> std::quoted(tilemap.mapPath) >> tilemap.pixelsPerUnit >> tilemap.baseLayer >> collisionFlag >> visibleFlag >> tilemap.tint.x >> tilemap.tint.y
          >> tilemap.tint.z >> tilemap.tint.w)) {
        return {false, "invalid tilemap on line " + std::to_string(lineNumber)};
    }
    tilemap.generateCollision = intToBool(collisionFlag);
    tilemap.visible = intToBool(visibleFlag);
    std::string filterToken;
    if (iss >> filterToken) {
        if (filterToken == "nearest") {
            tilemap.textureFilter = TextureFilterOverride::Nearest;
        } else if (filterToken == "linear") {
            tilemap.textureFilter = TextureFilterOverride::Linear;
        } else if (filterToken == "inherit") {
            tilemap.textureFilter = TextureFilterOverride::Inherit;
        } else {
            return {false, "invalid tilemap texture filter on line " + std::to_string(lineNumber)};
        }
    }
    entity.setComponent(std::move(tilemap));
    return {true, {}};
}

inline SceneIoResult parseParticleEmitter2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    ParticleEmitter2DComponent emitter;
    int emitting = 1;
    int oneShot = 0;
    int localSpace = 0;
    int additive = 0;
    if (!(iss >> emitting >> oneShot >> localSpace >> emitter.maxParticles >> emitter.emissionRate >> emitter.burstCount >> emitter.lifetimeMin
          >> emitter.lifetimeMax >> emitter.layer >> additive >> std::quoted(emitter.texturePath))) {
        return {false, "invalid particle_emitter2d on line " + std::to_string(lineNumber)};
    }
    if (emitter.maxParticles < 0) {
        return {false, "invalid particle_emitter2d maxParticles on line " + std::to_string(lineNumber)};
    }
    emitter.emitting = intToBool(emitting);
    emitter.oneShot = intToBool(oneShot);
    emitter.localSpace = intToBool(localSpace);
    emitter.additive = intToBool(additive);
    entity.setComponent(std::move(emitter));
    return {true, {}};
}

inline SceneIoResult parseParticleMotionLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *emitter = entity.getComponent<ParticleEmitter2DComponent>();
    if (emitter == nullptr) {
        return {false, "particle_motion without particle_emitter2d on line " + std::to_string(lineNumber)};
    }
    if (!(iss >> emitter->spawnOffset.x >> emitter->spawnOffset.y >> emitter->spawnArea.x >> emitter->spawnArea.y >> emitter->directionAngle
          >> emitter->spreadAngle >> emitter->speedMin >> emitter->speedMax >> emitter->gravity.x >> emitter->gravity.y >> emitter->damping
          >> emitter->rotationMin >> emitter->rotationMax >> emitter->angularVelocityMin >> emitter->angularVelocityMax)) {
        return {false, "invalid particle_motion on line " + std::to_string(lineNumber)};
    }
    return {true, {}};
}

inline SceneIoResult parseParticleVisualLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *emitter = entity.getComponent<ParticleEmitter2DComponent>();
    if (emitter == nullptr) {
        return {false, "particle_visual without particle_emitter2d on line " + std::to_string(lineNumber)};
    }
    if (!(iss >> emitter->sizeStart >> emitter->sizeEnd >> emitter->colorStart.x >> emitter->colorStart.y >> emitter->colorStart.z >> emitter->colorStart.w
          >> emitter->colorEnd.x >> emitter->colorEnd.y >> emitter->colorEnd.z >> emitter->colorEnd.w)) {
        return {false, "invalid particle_visual on line " + std::to_string(lineNumber)};
    }
    return {true, {}};
}

inline SceneIoResult parseLightingLine(std::istringstream &iss, std::size_t lineNumber, Scene &loaded)
{
    int enabled = 0;
    if (!(iss >> enabled >> loaded.ambientColor.x >> loaded.ambientColor.y >> loaded.ambientColor.z >> loaded.ambientColor.w >> loaded.ambientIntensity)) {
        return {false, "invalid lighting on line " + std::to_string(lineNumber)};
    }
    loaded.lightingEnabled = intToBool(enabled);
    std::string qualityToken;
    if (iss >> qualityToken) {
        if (qualityToken == "performance") {
            loaded.lightingQuality = LightingQuality::Performance;
        } else if (qualityToken == "quality") {
            loaded.lightingQuality = LightingQuality::Quality;
        } else {
            return {false, "invalid lighting quality '" + qualityToken + "' on line " + std::to_string(lineNumber)};
        }
    }
    return {true, {}};
}

inline SceneIoResult parsePointLight2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    PointLight2DComponent light;
    int enabled = 1;
    int castShadows = 0;
    if (!(iss >> enabled >> castShadows >> light.color.x >> light.color.y >> light.color.z >> light.color.w >> light.intensity >> light.radius
          >> light.falloff)) {
        return {false, "invalid point_light2d on line " + std::to_string(lineNumber)};
    }
    light.enabled = intToBool(enabled);
    light.castShadows = intToBool(castShadows);
    entity.setComponent(light);
    return {true, {}};
}

inline SceneIoResult parseDirectionalLight2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    DirectionalLight2DComponent light;
    int enabled = 1;
    if (!(iss >> enabled >> light.color.x >> light.color.y >> light.color.z >> light.color.w >> light.intensity)) {
        return {false, "invalid directional_light2d on line " + std::to_string(lineNumber)};
    }
    light.enabled = intToBool(enabled);
    entity.setComponent(light);
    return {true, {}};
}

inline SceneIoResult parseLightOccluder2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    LightOccluder2DComponent occluder;
    std::string shapeToken;
    int enabled = 1;
    int closed = 1;
    if (!(iss >> shapeToken >> enabled >> closed >> occluder.offset.x >> occluder.offset.y >> occluder.size.x >> occluder.size.y >> occluder.radius)) {
        return {false, "invalid light_occluder2d on line " + std::to_string(lineNumber)};
    }
    if (shapeToken == "box") {
        occluder.shape = LightOccluder2DShape::Box;
    } else if (shapeToken == "circle") {
        occluder.shape = LightOccluder2DShape::Circle;
    } else if (shapeToken == "polygon") {
        occluder.shape = LightOccluder2DShape::Polygon;
    } else {
        return {false, "invalid light_occluder2d shape '" + shapeToken + "' on line " + std::to_string(lineNumber)};
    }
    occluder.enabled = intToBool(enabled);
    occluder.closed = intToBool(closed);
    entity.setComponent(std::move(occluder));
    return {true, {}};
}

inline SceneIoResult parseOccluderVertexLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *occluder = entity.getComponent<LightOccluder2DComponent>();
    if (occluder == nullptr) {
        return {false, "occluder_vertex without light_occluder2d on line " + std::to_string(lineNumber)};
    }
    if (occluder->shape != LightOccluder2DShape::Polygon) {
        return {false, "occluder_vertex requires polygon light_occluder2d on line " + std::to_string(lineNumber)};
    }
    Vec2 vertex{};
    if (!(iss >> vertex.x >> vertex.y)) {
        return {false, "invalid occluder_vertex on line " + std::to_string(lineNumber)};
    }
    occluder->polygon.push_back(vertex);
    return {true, {}};
}

inline SceneIoResult parseSignalConnLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    SignalConnection conn;
    int oneShot = 0;
    if (!(iss >> std::quoted(conn.signal) >> conn.target >> std::quoted(conn.method) >> oneShot)) {
        return {false, "invalid signal_conn on line " + std::to_string(lineNumber)};
    }
    if (conn.signal.empty() || conn.target == kInvalidEntityId || conn.method.empty()) {
        return {false, "incomplete signal_conn on line " + std::to_string(lineNumber)};
    }
    conn.oneShot = intToBool(oneShot);
    entity.signalConnections.push_back(std::move(conn));
    return {true, {}};
}

inline SceneIoResult parseOverrideLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *instance = entity.getComponent<SceneInstanceComponent>();
    if (instance == nullptr) {
        return {false, "override without scene_instance on line " + std::to_string(lineNumber)};
    }

    std::string pathToken;
    std::string property;
    std::string typeTag;
    if (!(iss >> pathToken >> std::quoted(property) >> typeTag)) {
        return {false, "invalid override header on line " + std::to_string(lineNumber)};
    }

    std::vector<std::uint64_t> targetPath;
    const SceneIoResult pathResult = parseTargetPath(pathToken, lineNumber, targetPath);
    if (!pathResult.ok) {
        return pathResult;
    }

    OverrideValue value;
    const SceneIoResult valueResult = parseOverrideValue(iss, typeTag, lineNumber, "override", value);
    if (!valueResult.ok) {
        return valueResult;
    }

    for (auto &existing : instance->overrides) {
        if (existing.targetPath == targetPath) {
            existing.properties.push_back(PropertyOverride{std::move(property), std::move(value)});
            return {true, {}};
        }
    }

    EntityOverride entityOverride;
    entityOverride.targetPath = std::move(targetPath);
    entityOverride.properties.push_back(PropertyOverride{std::move(property), std::move(value)});
    instance->overrides.push_back(std::move(entityOverride));
    return {true, {}};
}

inline EntityOverride &findOrCreateEntityOverride(SceneInstanceComponent &instance, const std::vector<std::uint64_t> &targetPath)
{
    for (auto &existing : instance.overrides) {
        if (existing.targetPath == targetPath) {
            return existing;
        }
    }
    EntityOverride created;
    created.targetPath = targetPath;
    instance.overrides.push_back(std::move(created));
    return instance.overrides.back();
}

inline SceneIoResult parseOverrideRemoveComponentLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    auto *instance = entity.getComponent<SceneInstanceComponent>();
    if (instance == nullptr) {
        return {false, "override_remove_component without preceding scene_instance on line " + std::to_string(lineNumber)};
    }

    std::string pathToken;
    std::string typeName;
    if (!(iss >> pathToken >> std::quoted(typeName)) || typeName.empty()) {
        return {false, "invalid override_remove_component on line " + std::to_string(lineNumber)};
    }

    std::vector<std::uint64_t> targetPath;
    const SceneIoResult pathResult = parseTargetPath(pathToken, lineNumber, targetPath);
    if (!pathResult.ok) {
        return pathResult;
    }

    EntityOverride &entityOverride = findOrCreateEntityOverride(*instance, targetPath);
    entityOverride.removedComponents.push_back(std::move(typeName));
    return {true, {}};
}

inline SceneIoResult parseSceneLine(const std::string &line, std::size_t lineNumber, int loadedVersion, Scene &loaded, Entity *&currentEntity)
{
    std::istringstream iss(line);
    iss.imbue(std::locale::classic());

    std::string keyword;
    if (!(iss >> keyword)) {
        return {true, {}};
    }

    if (keyword == "name") {
        if (!(iss >> std::quoted(loaded.name))) {
            return {false, "invalid scene name on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }

    if (keyword == "lighting") {
        return parseLightingLine(iss, lineNumber, loaded);
    }

    if (keyword == "entity") {
        return parseEntityLine(iss, lineNumber, loaded, currentEntity);
    }

    if (currentEntity == nullptr) {
        if (keyword == "visible" || keyword == "enabled" || keyword == "pos" || keyword == "rot" || keyword == "scale" || keyword == "sprite"
            || keyword == "sprite_atlas" || keyword == "sprite_shader"
            || keyword == "sprite_param" || keyword == "animated_sprite2d" || keyword == "anim_clip" || keyword == "animation_player"
            || keyword == "prop_anim_clip" || keyword == "prop_anim_track" || keyword == "prop_anim_key" || keyword == "camera2d" || keyword == "collider2d"
            || keyword == "area2d" || keyword == "staticbody2d" || keyword == "animatablebody2d" || keyword == "characterbody2d" || keyword == "rigidbody2d"
            || keyword == "audio_source" || keyword == "script" || keyword == "script_prop" || keyword == "scene_instance" || keyword == "override"
            || keyword == "override_remove_component" || keyword == "override_add_component" || keyword == "end_override_component" || keyword == "tilemap"
            || keyword == "particle_emitter2d" || keyword == "particle_motion" || keyword == "particle_visual" || keyword == "point_light2d"
            || keyword == "directional_light2d" || keyword == "light_occluder2d" || keyword == "occluder_vertex" || keyword == "signal_conn") {
            return {false, keyword + " outside entity block on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }

    if (keyword == "visible") {
        int val = 1;
        if (!(iss >> val) || (val != 0 && val != 1)) {
            return {false, "invalid visible flag on line " + std::to_string(lineNumber)};
        }
        currentEntity->visible = intToBool(val);
    } else if (keyword == "enabled") {
        int val = 1;
        if (!(iss >> val) || (val != 0 && val != 1)) {
            return {false, "invalid enabled flag on line " + std::to_string(lineNumber)};
        }
        currentEntity->enabled = intToBool(val);
    } else if (keyword == "pos") {
        auto &p = currentEntity->transform.position;
        if (!(iss >> p.x >> p.y)) {
            return {false, "invalid pos on line " + std::to_string(lineNumber)};
        }
    } else if (keyword == "rot") {
        if (!(iss >> currentEntity->transform.rotation)) {
            return {false, "invalid rot on line " + std::to_string(lineNumber)};
        }
    } else if (keyword == "scale") {
        auto &s = currentEntity->transform.scale;
        if (!(iss >> s.x >> s.y)) {
            return {false, "invalid scale on line " + std::to_string(lineNumber)};
        }
    } else if (keyword == "sprite") {
        return parseSpriteLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "sprite_atlas") {
        return parseSpriteAtlasLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "sprite_shader") {
        return parseSpriteShaderLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "sprite_param") {
        return parseSpriteParamLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "animated_sprite2d") {
        return parseAnimatedSprite2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "anim_clip") {
        return parseAnimClipLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "animation_player") {
        return parseAnimationPlayerLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "prop_anim_clip") {
        return parsePropAnimClipLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "prop_anim_track") {
        return parsePropAnimTrackLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "prop_anim_key") {
        return parsePropAnimKeyLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "camera2d") {
        return parseCamera2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "collider2d") {
        return parseCollider2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "area2d") {
        return parseArea2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "staticbody2d") {
        return parseStaticBody2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "animatablebody2d") {
        return parseAnimatableBody2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "characterbody2d") {
        return parseCharacterBody2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "rigidbody2d") {
        return parseRigidBody2DLine(iss, lineNumber, loadedVersion, *currentEntity);
    } else if (keyword == "audio_source") {
        return parseAudioSourceLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "script") {
        return parseScriptLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "script_prop") {
        return parseScriptPropLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "scene_instance") {
        return parseSceneInstanceLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "override") {
        return parseOverrideLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "override_remove_component") {
        return parseOverrideRemoveComponentLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "tilemap") {
        return parseTilemapLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "particle_emitter2d") {
        return parseParticleEmitter2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "particle_motion") {
        return parseParticleMotionLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "particle_visual") {
        return parseParticleVisualLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "point_light2d") {
        return parsePointLight2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "directional_light2d") {
        return parseDirectionalLight2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "light_occluder2d") {
        return parseLightOccluder2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "occluder_vertex") {
        return parseOccluderVertexLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "signal_conn") {
        return parseSignalConnLine(iss, lineNumber, *currentEntity);
    }

    return {true, {}};
}

inline void writeComponent(std::ostream &out, const SpriteComponent &sprite)
{
    out << "  sprite" << ' ' << std::quoted(sprite.texturePath) << ' ' << sprite.color.x << ' ' << sprite.color.y << ' ' << sprite.color.z << ' '
        << sprite.color.w << ' ' << sprite.size.x << ' ' << sprite.size.y << ' ' << sprite.layer << ' ' << boolToInt(sprite.flipX) << ' '
        << boolToInt(sprite.flipY) << ' ' << boolToInt(sprite.visible) << '\n';
    if (!sprite.shaderPath.empty()) {
        out << "  sprite_shader " << std::quoted(sprite.shaderPath) << '\n';
    }
    if (sprite.useAtlas) {
        out << "  sprite_atlas " << sprite.atlasRegion.x << ' ' << sprite.atlasRegion.y << ' ' << sprite.atlasRegion.width << ' ' << sprite.atlasRegion.height
            << '\n';
    }
    for (const auto &param : sprite.shaderParams) {
        out << "  sprite_param " << std::quoted(param.name) << ' ';
        std::visit(
            [&out](const auto &v) {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, float>) {
                    out << "float " << v;
                } else if constexpr (std::is_same_v<T, Vec2>) {
                    out << "vec2 " << v.x << ' ' << v.y;
                } else if constexpr (std::is_same_v<T, Vec4>) {
                    out << "vec4 " << v.x << ' ' << v.y << ' ' << v.z << ' ' << v.w;
                }
            },
            param.value);
        out << '\n';
    }
}

inline void writeComponent(std::ostream &out, const AnimatedSprite2DComponent &anim)
{
    out << "  animated_sprite2d " << anim.columns << ' ' << anim.rows << ' ' << boolToInt(anim.autoplay) << ' ' << std::quoted(anim.defaultClip) << '\n';
    for (const auto &clip : anim.clips) {
        out << "  anim_clip " << std::quoted(clip.name) << ' ' << clip.startFrame << ' ' << clip.endFrame << ' ' << clip.fps << ' ' << boolToInt(clip.loop)
            << '\n';
    }
}

inline void writeComponent(std::ostream &out, const Camera2DComponent &camera)
{
    out << "  camera2d" << ' ' << camera.zoom << ' ' << camera.nearPlane << ' ' << camera.farPlane << ' ' << boolToInt(camera.primary) << ' '
        << boolToInt(camera.ignoreRotation) << ' ' << boolToInt(camera.positionSmoothingEnabled) << ' ' << camera.positionSmoothingSpeed << ' '
        << camera.followOffset.x << ' ' << camera.followOffset.y << ' ' << boolToInt(camera.limitsEnabled) << ' ' << camera.limitLeft << ' '
        << camera.limitRight << ' ' << camera.limitBottom << ' ' << camera.limitTop << ' ' << camera.shakeMaxOffset << ' ' << camera.shakeMaxRotation << ' '
        << camera.shakeDecay << ' ' << camera.followTarget << '\n';
}

inline void writeComponent(std::ostream &out, const Collider2DComponent &collider)
{
    const char *shapeName = (collider.shape == Collider2DShape::Circle) ? "circle" : "box";
    out << "  collider2d" << ' ' << shapeName << ' ' << collider.offset.x << ' ' << collider.offset.y << ' ' << collider.size.x << ' ' << collider.size.y << ' '
        << collider.radius << ' ' << boolToInt(collider.isTrigger) << ' ' << boolToInt(collider.hasDebugColor) << ' ' << collider.debugColor.r << ' '
        << collider.debugColor.g << ' ' << collider.debugColor.b << ' ' << collider.debugColor.a << '\n';
}

inline void writeComponent(std::ostream &out, const Area2DComponent &area)
{
    out << "  area2d" << ' ' << boolToInt(area.monitoring) << ' ' << boolToInt(area.monitorable) << ' ' << area.collisionLayer << ' ' << area.collisionMask
        << '\n';
}

inline void writeComponent(std::ostream &out, const CharacterBody2DComponent &body)
{
    const char *modeName = (body.motionMode == CharacterBody2DMotionMode::Floating) ? "floating" : "grounded";
    out << "  characterbody2d" << ' ' << modeName << ' ' << body.upDirection.x << ' ' << body.upDirection.y << ' ' << body.floorMaxAngle << ' '
        << body.floorSnapLength << ' ' << boolToInt(body.floorStopOnSlope) << ' ' << boolToInt(body.slideOnCeiling) << ' ' << body.wallMinSlideAngle << ' '
        << body.safeMargin << ' ' << body.collisionLayer << ' ' << body.collisionMask << '\n';
}

inline void writeComponent(std::ostream &out, const StaticBody2DComponent &body)
{
    out << "  staticbody2d" << ' ' << body.friction << ' ' << body.restitution << ' ' << body.constantLinearVelocity.x << ' ' << body.constantLinearVelocity.y
        << ' ' << body.constantAngularVelocity << ' ' << body.collisionLayer << ' ' << body.collisionMask << '\n';
}

inline void writeComponent(std::ostream &out, const AnimatableBody2DComponent &body)
{
    out << "  animatablebody2d" << ' ' << body.friction << ' ' << body.restitution << ' ' << boolToInt(body.syncToPhysics) << ' ' << body.collisionLayer << ' '
        << body.collisionMask << '\n';
}

inline void writeComponent(std::ostream &out, const RigidBody2DComponent &body)
{
    out << "  rigidbody2d" << ' ' << body.gravityScale << ' ' << body.mass << ' ' << body.linearDamping << ' ' << body.angularDamping << ' ' << body.friction
        << ' ' << body.restitution << ' ' << boolToInt(body.fixedRotation) << ' ' << boolToInt(body.canSleep) << ' ' << boolToInt(body.continuousCollision)
        << ' ' << body.inertia << ' ' << body.collisionLayer << ' ' << body.collisionMask << '\n';
}

inline void writeComponent(std::ostream &out, const AudioSourceComponent &source)
{
    out << "  audio_source" << ' ' << std::quoted(source.audioPath) << ' ' << source.volume << ' ' << source.pitch << ' ' << boolToInt(source.loop) << ' '
        << boolToInt(source.playOnStart) << '\n';
}

inline void writeOverrideValue(std::ostream &out, const OverrideValue &value)
{
    if (const auto *b = std::get_if<bool>(&value)) {
        out << "bool " << boolToInt(*b);
    } else if (const auto *i = std::get_if<int>(&value)) {
        out << "int " << *i;
    } else if (const auto *f = std::get_if<float>(&value)) {
        out << "float " << *f;
    } else if (const auto *v2 = std::get_if<Vec2>(&value)) {
        out << "vec2 " << v2->x << ' ' << v2->y;
    } else if (const auto *v4 = std::get_if<Vec4>(&value)) {
        out << "vec4 " << v4->x << ' ' << v4->y << ' ' << v4->z << ' ' << v4->w;
    } else if (const auto *s = std::get_if<std::string>(&value)) {
        out << "string " << std::quoted(*s);
    }
}

inline void writeComponent(std::ostream &out, const AnimationPlayerComponent &player)
{
    out << "  animation_player " << boolToInt(player.autoplay) << ' ' << std::quoted(player.defaultClip) << '\n';
    for (const auto &clip : player.clips) {
        out << "  prop_anim_clip " << std::quoted(clip.name) << ' ' << clip.duration << ' ' << boolToInt(clip.loop) << ' ' << clip.speed << '\n';
        for (const auto &track : clip.tracks) {
            const char *interpName = (track.interpolation == PropertyAnimationInterpolation::Step) ? "step" : "linear";
            out << "  prop_anim_track " << track.targetEntityId << ' ' << std::quoted(track.propertyPath) << ' ' << interpName << '\n';
            for (const auto &key : track.keyframes) {
                out << "  prop_anim_key " << key.time << ' ';
                writeOverrideValue(out, key.value);
                out << '\n';
            }
        }
    }
}

inline void writeComponent(std::ostream &out, const ScriptComponent &script)
{
    out << "  script" << ' ' << std::quoted(script.scriptPath) << '\n';
    for (const auto &prop : script.properties) {
        out << "  script_prop " << std::quoted(prop.name) << ' ';
        writeOverrideValue(out, prop.value);
        out << '\n';
    }
}

inline void writeComponentData(std::ostream &out, const ComponentData &comp);

inline void writeTargetPath(std::ostream &out, const std::vector<std::uint64_t> &targetPath)
{
    for (std::size_t i = 0; i < targetPath.size(); ++i) {
        if (i > 0) {
            out << '/';
        }
        out << targetPath[i];
    }
}

inline void writeComponent(std::ostream &out, const SceneInstanceComponent &instance)
{
    out << "  scene_instance " << std::quoted(instance.scenePath) << '\n';
    for (const auto &entityOverride : instance.overrides) {
        for (const auto &typeName : entityOverride.removedComponents) {
            out << "  override_remove_component ";
            writeTargetPath(out, entityOverride.targetPath);
            out << ' ' << std::quoted(typeName) << '\n';
        }
        for (const auto &comp : entityOverride.addedComponents) {
            out << "  override_add_component ";
            writeTargetPath(out, entityOverride.targetPath);
            out << '\n';
            ComponentData asComponent = std::visit(
                [](const auto &inner) -> ComponentData {
                    return inner;
                },
                comp);
            writeComponentData(out, asComponent);
            out << "  end_override_component\n";
        }
        for (const auto &prop : entityOverride.properties) {
            out << "  override ";
            writeTargetPath(out, entityOverride.targetPath);
            out << ' ' << std::quoted(prop.property) << ' ';
            writeOverrideValue(out, prop.value);
            out << '\n';
        }
    }
}

inline void writeComponent(std::ostream &out, const TilemapComponent &tilemap)
{
    const char *filterName = "inherit";
    if (tilemap.textureFilter == TextureFilterOverride::Linear) {
        filterName = "linear";
    } else if (tilemap.textureFilter == TextureFilterOverride::Nearest) {
        filterName = "nearest";
    }
    out << "  tilemap" << ' ' << std::quoted(tilemap.mapPath) << ' ' << tilemap.pixelsPerUnit << ' ' << tilemap.baseLayer << ' '
        << boolToInt(tilemap.generateCollision) << ' ' << boolToInt(tilemap.visible) << ' ' << tilemap.tint.x << ' ' << tilemap.tint.y << ' ' << tilemap.tint.z
        << ' ' << tilemap.tint.w << ' ' << filterName << '\n';
}

inline void writeComponent(std::ostream &out, const ParticleEmitter2DComponent &emitter)
{
    out << "  particle_emitter2d" << ' ' << boolToInt(emitter.emitting) << ' ' << boolToInt(emitter.oneShot) << ' ' << boolToInt(emitter.localSpace) << ' '
        << emitter.maxParticles << ' ' << emitter.emissionRate << ' ' << emitter.burstCount << ' ' << emitter.lifetimeMin << ' ' << emitter.lifetimeMax << ' '
        << emitter.layer << ' ' << boolToInt(emitter.additive) << ' ' << std::quoted(emitter.texturePath) << '\n';
    out << "  particle_motion" << ' ' << emitter.spawnOffset.x << ' ' << emitter.spawnOffset.y << ' ' << emitter.spawnArea.x << ' ' << emitter.spawnArea.y
        << ' ' << emitter.directionAngle << ' ' << emitter.spreadAngle << ' ' << emitter.speedMin << ' ' << emitter.speedMax << ' ' << emitter.gravity.x << ' '
        << emitter.gravity.y << ' ' << emitter.damping << ' ' << emitter.rotationMin << ' ' << emitter.rotationMax << ' ' << emitter.angularVelocityMin << ' '
        << emitter.angularVelocityMax << '\n';
    out << "  particle_visual" << ' ' << emitter.sizeStart << ' ' << emitter.sizeEnd << ' ' << emitter.colorStart.x << ' ' << emitter.colorStart.y << ' '
        << emitter.colorStart.z << ' ' << emitter.colorStart.w << ' ' << emitter.colorEnd.x << ' ' << emitter.colorEnd.y << ' ' << emitter.colorEnd.z << ' '
        << emitter.colorEnd.w << '\n';
}

inline void writeComponent(std::ostream &out, const PointLight2DComponent &light)
{
    out << "  point_light2d" << ' ' << boolToInt(light.enabled) << ' ' << boolToInt(light.castShadows) << ' ' << light.color.x << ' ' << light.color.y << ' '
        << light.color.z << ' ' << light.color.w << ' ' << light.intensity << ' ' << light.radius << ' ' << light.falloff << '\n';
}

inline void writeComponent(std::ostream &out, const DirectionalLight2DComponent &light)
{
    out << "  directional_light2d" << ' ' << boolToInt(light.enabled) << ' ' << light.color.x << ' ' << light.color.y << ' ' << light.color.z << ' '
        << light.color.w << ' ' << light.intensity << '\n';
}

inline void writeComponent(std::ostream &out, const LightOccluder2DComponent &occluder)
{
    const char *shapeName = "box";
    if (occluder.shape == LightOccluder2DShape::Circle) {
        shapeName = "circle";
    } else if (occluder.shape == LightOccluder2DShape::Polygon) {
        shapeName = "polygon";
    }
    out << "  light_occluder2d" << ' ' << shapeName << ' ' << boolToInt(occluder.enabled) << ' ' << boolToInt(occluder.closed) << ' ' << occluder.offset.x
        << ' ' << occluder.offset.y << ' ' << occluder.size.x << ' ' << occluder.size.y << ' ' << occluder.radius << '\n';
    for (const auto &v : occluder.polygon) {
        out << "  occluder_vertex " << v.x << ' ' << v.y << '\n';
    }
}

inline void writeComponentData(std::ostream &out, const ComponentData &comp)
{
    std::visit(
        [&out](const auto &c) {
            writeComponent(out, c);
        },
        comp);
}

inline void writeEntity(std::ostream &out, const Entity &entity)
{
    out << "entity " << entity.id << ' ' << entity.parent << ' ' << std::quoted(entity.name) << '\n';
    if (!entity.visible) {
        out << "  visible 0\n";
    }
    if (!entity.enabled) {
        out << "  enabled 0\n";
    }
    out << "  pos " << entity.transform.position.x << ' ' << entity.transform.position.y << '\n';
    out << "  rot " << entity.transform.rotation << '\n';
    out << "  scale " << entity.transform.scale.x << ' ' << entity.transform.scale.y << '\n';

    for (const auto &comp : entity.components) {
        std::visit(
            [&out](const auto &c) {
                writeComponent(out, c);
            },
            comp);
    }

    for (const auto &conn : entity.signalConnections) {
        out << "  signal_conn " << std::quoted(conn.signal) << ' ' << conn.target << ' ' << std::quoted(conn.method) << ' ' << boolToInt(conn.oneShot) << '\n';
    }
}

} // namespace detail

/// writes `scene` to `path` in the plain-text `.kscene` format using the classic locale
inline SceneIoResult saveScene(const Scene &scene, const std::string &path)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        return {false, "failed to open file for writing"};
    }

    // force classic locale so decimals always use '.'
    out.imbue(std::locale::classic());

    out << "kaira_scene " << kSceneFormatVersion << '\n';
    out << "name " << std::quoted(scene.name) << '\n';
    const bool hasCustomLighting = scene.lightingEnabled || scene.lightingQuality != LightingQuality::Quality || scene.ambientIntensity != 1.0f
        || scene.ambientColor.x != 0.15f || scene.ambientColor.y != 0.15f || scene.ambientColor.z != 0.2f || scene.ambientColor.w != 1.0f;
    if (hasCustomLighting) {
        const char *qualityName = (scene.lightingQuality == LightingQuality::Performance) ? "performance" : "quality";
        out << "lighting " << detail::boolToInt(scene.lightingEnabled) << ' ' << scene.ambientColor.x << ' ' << scene.ambientColor.y << ' '
            << scene.ambientColor.z << ' ' << scene.ambientColor.w << ' ' << scene.ambientIntensity << ' ' << qualityName << '\n';
    }

    for (const auto &entity : scene.entities) {
        detail::writeEntity(out, entity);
    }

    if (!out.good()) {
        return {false, "write error while saving scene"};
    }

    return {true, {}};
}

/// reads and validates a `.kscene` document from `in` into `outScene`
inline SceneIoResult loadSceneFromStream(std::istream &in, Scene &outScene)
{
    in.imbue(std::locale::classic());

    int loadedVersion = 0;
    const SceneIoResult headerResult = detail::parseHeader(in, loadedVersion);
    if (!headerResult.ok) {
        return headerResult;
    }

    Scene loaded;
    Entity *currentEntity = nullptr;
    Entity *savedOverrideOwner = nullptr;
    Entity tempOverrideEntity;
    std::vector<std::uint64_t> activeOverrideTargetPath;
    bool inOverrideComponent = false;
    std::string line;
    std::size_t lineNumber = 1;

    while (std::getline(in, line)) {
        ++lineNumber;
        std::istringstream prefix(line);
        prefix.imbue(std::locale::classic());
        std::string keyword;
        prefix >> keyword;

        if (keyword == "override_add_component") {
            if (inOverrideComponent) {
                return {false, "nested override_add_component on line " + std::to_string(lineNumber)};
            }
            if (currentEntity == nullptr || currentEntity->getComponent<SceneInstanceComponent>() == nullptr) {
                return {false, "override_add_component without preceding scene_instance on line " + std::to_string(lineNumber)};
            }
            std::string pathToken;
            if (!(prefix >> pathToken)) {
                return {false, "invalid override_add_component on line " + std::to_string(lineNumber)};
            }
            std::vector<std::uint64_t> targetPath;
            const SceneIoResult pathResult = detail::parseTargetPath(pathToken, lineNumber, targetPath);
            if (!pathResult.ok) {
                return pathResult;
            }
            activeOverrideTargetPath = std::move(targetPath);
            tempOverrideEntity = {};
            savedOverrideOwner = currentEntity;
            currentEntity = &tempOverrideEntity;
            inOverrideComponent = true;
            continue;
        }

        if (keyword == "end_override_component") {
            if (!inOverrideComponent || savedOverrideOwner == nullptr) {
                return {false, "end_override_component without matching override_add_component on line " + std::to_string(lineNumber)};
            }
            if (auto *instance = savedOverrideOwner->getComponent<SceneInstanceComponent>()) {
                EntityOverride &entityOverride = detail::findOrCreateEntityOverride(*instance, activeOverrideTargetPath);
                for (auto &comp : tempOverrideEntity.components) {
                    std::visit(
                        [&entityOverride](auto &&c) {
                            using T = std::decay_t<decltype(c)>;
                            if constexpr (!std::is_same_v<T, SceneInstanceComponent>) {
                                entityOverride.addedComponents.emplace_back(std::move(c));
                            }
                        },
                        std::move(comp));
                }
            }
            tempOverrideEntity = {};
            activeOverrideTargetPath.clear();
            currentEntity = savedOverrideOwner;
            savedOverrideOwner = nullptr;
            inOverrideComponent = false;
            continue;
        }

        const SceneIoResult lineResult = detail::parseSceneLine(line, lineNumber, loadedVersion, loaded, currentEntity);
        if (!lineResult.ok) {
            return lineResult;
        }
    }

    if (inOverrideComponent) {
        return {false, "unterminated override_add_component block"};
    }

    loaded.syncNextId();

    const bool migrated = (loadedVersion < kSceneFormatVersion);

    outScene = std::move(loaded);
    return {true, {}, loadedVersion, migrated};
}

/// reads and validates a `.kscene` document from UTF-8 text into `outScene`
inline SceneIoResult loadSceneFromString(std::string_view text, Scene &outScene)
{
    std::istringstream in{std::string(text)};
    return loadSceneFromStream(in, outScene);
}

/// reads and validates a `.kscene` file from `path` into `outScene`
inline SceneIoResult loadScene(const std::string &path, Scene &outScene)
{
    std::ifstream in(path);
    if (!in.is_open()) {
        return {false, "failed to open file for reading"};
    }
    return loadSceneFromStream(in, outScene);
}

} // namespace kaira::shared
