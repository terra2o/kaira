// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/binary_io.hpp>
#include <kaira/shared/scene.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace kaira::shared
{

/// file extension for cooked binary scene files
inline constexpr std::string_view kBinarySceneExtension = ".ksceneb";
/// current cooked binary scene format version
inline constexpr std::uint32_t kBinarySceneFormatVersion = 3;

/// returns the cooked `.ksceneb` virtual path corresponding to `scenePath`
[[nodiscard]] inline std::string binaryScenePathFor(std::string_view scenePath)
{
    constexpr std::string_view kTextExt = ".kscene";
    if (scenePath.size() >= kTextExt.size()) {
        std::string_view suffix = scenePath.substr(scenePath.size() - kTextExt.size());
        bool matches = true;
        for (std::size_t i = 0; i < kTextExt.size(); ++i) {
            if (static_cast<char>(std::tolower(static_cast<unsigned char>(suffix[i]))) != kTextExt[i]) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return std::string(scenePath.substr(0, scenePath.size() - kTextExt.size())) + std::string(kBinarySceneExtension);
        }
    }
    return std::string(scenePath) + std::string(kBinarySceneExtension);
}

namespace detail
{

inline constexpr std::array<std::uint8_t, 4> kBinarySceneMagic = {'K', 'S', 'C', 'B'};

// explicit tags keep cooked files stable if ComponentData's variant order changes later
enum class BinaryComponentTag : std::uint8_t {
    Sprite = 1,
    AnimatedSprite2D = 2,
    AnimationPlayer = 3,
    Camera2D = 4,
    Collider2D = 5,
    Area2D = 6,
    StaticBody2D = 7,
    AnimatableBody2D = 8,
    CharacterBody2D = 9,
    RigidBody2D = 10,
    AudioSource = 11,
    Script = 12,
    SceneInstance = 13,
    Tilemap = 14,
    ParticleEmitter2D = 15,
    PointLight2D = 16,
    DirectionalLight2D = 17,
    LightOccluder2D = 18,
};

enum class BinaryOverrideTag : std::uint8_t {
    Bool = 0,
    Int = 1,
    Float = 2,
    Vec2 = 3,
    Vec4 = 4,
    String = 5,
};

enum class BinaryShaderValueTag : std::uint8_t {
    Float = 0,
    Vec2 = 1,
    Vec4 = 2,
};

template<typename... Ts>
struct BinaryOverloaded : Ts... {
    using Ts::operator()...;
};

inline bool writeOverrideValue(BinaryWriter &writer, const OverrideValue &value)
{
    return std::visit(BinaryOverloaded{
                          [&writer](bool v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryOverrideTag::Bool)) && writer.writeBool(v);
                          },
                          [&writer](int v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryOverrideTag::Int)) && writer.writeI32(v);
                          },
                          [&writer](float v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryOverrideTag::Float)) && writer.writeF32(v);
                          },
                          [&writer](const Vec2 &v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryOverrideTag::Vec2)) && writer.writeVec2(v);
                          },
                          [&writer](const Vec4 &v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryOverrideTag::Vec4)) && writer.writeVec4(v);
                          },
                          [&writer](const std::string &v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryOverrideTag::String)) && writer.writeString(v);
                          },
                      },
                      value);
}

inline bool readOverrideValue(BinaryReader &reader, OverrideValue &out)
{
    std::uint8_t tag = 0;
    if (!reader.readU8(tag)) {
        return false;
    }
    switch (static_cast<BinaryOverrideTag>(tag)) {
    case BinaryOverrideTag::Bool: {
        bool v = false;
        if (!reader.readBool(v)) {
            return false;
        }
        out = v;
        return true;
    }
    case BinaryOverrideTag::Int: {
        std::int32_t v = 0;
        if (!reader.readI32(v)) {
            return false;
        }
        out = static_cast<int>(v);
        return true;
    }
    case BinaryOverrideTag::Float: {
        float v = 0.0f;
        if (!reader.readF32(v)) {
            return false;
        }
        out = v;
        return true;
    }
    case BinaryOverrideTag::Vec2: {
        Vec2 v{};
        if (!reader.readVec2(v)) {
            return false;
        }
        out = v;
        return true;
    }
    case BinaryOverrideTag::Vec4: {
        Vec4 v{};
        if (!reader.readVec4(v)) {
            return false;
        }
        out = v;
        return true;
    }
    case BinaryOverrideTag::String: {
        std::string v;
        if (!reader.readString(v)) {
            return false;
        }
        out = std::move(v);
        return true;
    }
    }
    return reader.fail("unknown override value tag in binary scene");
}

inline bool writeShaderParamValue(BinaryWriter &writer, const SpriteShaderValue &value)
{
    return std::visit(BinaryOverloaded{
                          [&writer](float v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryShaderValueTag::Float)) && writer.writeF32(v);
                          },
                          [&writer](const Vec2 &v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryShaderValueTag::Vec2)) && writer.writeVec2(v);
                          },
                          [&writer](const Vec4 &v) {
                              return writer.writeU8(static_cast<std::uint8_t>(BinaryShaderValueTag::Vec4)) && writer.writeVec4(v);
                          },
                      },
                      value);
}

inline bool readShaderParamValue(BinaryReader &reader, SpriteShaderValue &out)
{
    std::uint8_t tag = 0;
    if (!reader.readU8(tag)) {
        return false;
    }
    switch (static_cast<BinaryShaderValueTag>(tag)) {
    case BinaryShaderValueTag::Float: {
        float v = 0.0f;
        if (!reader.readF32(v)) {
            return false;
        }
        out = v;
        return true;
    }
    case BinaryShaderValueTag::Vec2: {
        Vec2 v{};
        if (!reader.readVec2(v)) {
            return false;
        }
        out = v;
        return true;
    }
    case BinaryShaderValueTag::Vec4: {
        Vec4 v{};
        if (!reader.readVec4(v)) {
            return false;
        }
        out = v;
        return true;
    }
    }
    return reader.fail("unknown sprite shader param tag in binary scene");
}

inline bool writeComponent(BinaryWriter &writer, const ComponentData &comp)
{
    return std::visit(
        BinaryOverloaded{
            [&writer](const SpriteComponent &c) {
                if (!writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::Sprite))) {
                    return false;
                }
                if (!writer.writeString(c.texturePath) || !writer.writeVec4(c.color) || !writer.writeVec2(c.size) || !writer.writeI32(c.layer)
                    || !writer.writeBool(c.flipX) || !writer.writeBool(c.flipY) || !writer.writeBool(c.visible) || !writer.writeString(c.shaderPath)
                    || !writer.writeCount(c.shaderParams.size(), "shaderParams")) {
                    return false;
                }
                for (const auto &param : c.shaderParams) {
                    if (!writer.writeString(param.name) || !writeShaderParamValue(writer, param.value)) {
                        return false;
                    }
                }
                return writer.writeBool(c.useAtlas) && writer.writeF32(c.atlasRegion.x) && writer.writeF32(c.atlasRegion.y)
                    && writer.writeF32(c.atlasRegion.width) && writer.writeF32(c.atlasRegion.height);
            },
            [&writer](const AnimatedSprite2DComponent &c) {
                if (!writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::AnimatedSprite2D))) {
                    return false;
                }
                if (!writer.writeI32(c.columns) || !writer.writeI32(c.rows) || !writer.writeString(c.defaultClip) || !writer.writeBool(c.autoplay)
                    || !writer.writeCount(c.clips.size(), "sprite animation clips")) {
                    return false;
                }
                for (const auto &clip : c.clips) {
                    if (!writer.writeString(clip.name) || !writer.writeI32(clip.startFrame) || !writer.writeI32(clip.endFrame) || !writer.writeF32(clip.fps)
                        || !writer.writeBool(clip.loop)) {
                        return false;
                    }
                }
                return true;
            },
            [&writer](const AnimationPlayerComponent &c) {
                if (!writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::AnimationPlayer))) {
                    return false;
                }
                if (!writer.writeString(c.defaultClip) || !writer.writeBool(c.autoplay) || !writer.writeCount(c.clips.size(), "property animation clips")) {
                    return false;
                }
                for (const auto &clip : c.clips) {
                    if (!writer.writeString(clip.name) || !writer.writeF32(clip.duration) || !writer.writeBool(clip.loop) || !writer.writeF32(clip.speed)
                        || !writer.writeCount(clip.tracks.size(), "property animation tracks")) {
                        return false;
                    }
                    for (const auto &track : clip.tracks) {
                        const std::uint8_t interpTag = track.interpolation == PropertyAnimationInterpolation::Step ? 0u : 1u;
                        if (!writer.writeU64(track.targetEntityId) || !writer.writeString(track.propertyPath) || !writer.writeU8(interpTag)
                            || !writer.writeCount(track.keyframes.size(), "property animation keyframes")) {
                            return false;
                        }
                        for (const auto &key : track.keyframes) {
                            if (!writer.writeF32(key.time) || !writeOverrideValue(writer, key.value)) {
                                return false;
                            }
                        }
                    }
                }
                return true;
            },
            [&writer](const Camera2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::Camera2D)) && writer.writeF32(c.zoom) && writer.writeF32(c.nearPlane)
                    && writer.writeF32(c.farPlane) && writer.writeBool(c.primary) && writer.writeBool(c.ignoreRotation)
                    && writer.writeBool(c.positionSmoothingEnabled) && writer.writeF32(c.positionSmoothingSpeed) && writer.writeVec2(c.followOffset)
                    && writer.writeBool(c.limitsEnabled) && writer.writeF32(c.limitLeft) && writer.writeF32(c.limitRight) && writer.writeF32(c.limitBottom)
                    && writer.writeF32(c.limitTop) && writer.writeF32(c.shakeMaxOffset) && writer.writeF32(c.shakeMaxRotation) && writer.writeF32(c.shakeDecay)
                    && writer.writeU64(c.followTarget);
            },
            [&writer](const Collider2DComponent &c) {
                const std::uint8_t shapeTag = c.shape == Collider2DShape::Circle ? 1u : 0u;
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::Collider2D)) && writer.writeU8(shapeTag) && writer.writeVec2(c.offset)
                    && writer.writeVec2(c.size) && writer.writeF32(c.radius) && writer.writeBool(c.isTrigger) && writer.writeBool(c.hasDebugColor)
                    && writer.writeVec4(c.debugColor);
            },
            [&writer](const Area2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::Area2D)) && writer.writeBool(c.monitoring)
                    && writer.writeBool(c.monitorable) && writer.writeU32(c.collisionLayer) && writer.writeU32(c.collisionMask);
            },
            [&writer](const StaticBody2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::StaticBody2D)) && writer.writeF32(c.friction)
                    && writer.writeF32(c.restitution) && writer.writeVec2(c.constantLinearVelocity) && writer.writeF32(c.constantAngularVelocity)
                    && writer.writeU32(c.collisionLayer) && writer.writeU32(c.collisionMask);
            },
            [&writer](const AnimatableBody2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::AnimatableBody2D)) && writer.writeF32(c.friction)
                    && writer.writeF32(c.restitution) && writer.writeBool(c.syncToPhysics) && writer.writeU32(c.collisionLayer)
                    && writer.writeU32(c.collisionMask);
            },
            [&writer](const CharacterBody2DComponent &c) {
                const std::uint8_t modeTag = c.motionMode == CharacterBody2DMotionMode::Floating ? 1u : 0u;
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::CharacterBody2D)) && writer.writeU8(modeTag)
                    && writer.writeVec2(c.upDirection) && writer.writeF32(c.floorMaxAngle) && writer.writeF32(c.floorSnapLength)
                    && writer.writeBool(c.floorStopOnSlope) && writer.writeBool(c.slideOnCeiling) && writer.writeF32(c.wallMinSlideAngle)
                    && writer.writeF32(c.safeMargin) && writer.writeU32(c.collisionLayer) && writer.writeU32(c.collisionMask);
            },
            [&writer](const RigidBody2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::RigidBody2D)) && writer.writeF32(c.gravityScale) && writer.writeF32(c.mass)
                    && writer.writeF32(c.linearDamping) && writer.writeF32(c.angularDamping) && writer.writeF32(c.friction) && writer.writeF32(c.restitution)
                    && writer.writeBool(c.fixedRotation) && writer.writeBool(c.canSleep) && writer.writeBool(c.continuousCollision)
                    && writer.writeF32(c.inertia) && writer.writeU32(c.collisionLayer) && writer.writeU32(c.collisionMask);
            },
            [&writer](const AudioSourceComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::AudioSource)) && writer.writeString(c.audioPath)
                    && writer.writeF32(c.volume) && writer.writeF32(c.pitch) && writer.writeBool(c.loop) && writer.writeBool(c.playOnStart);
            },
            [&writer](const ScriptComponent &c) {
                if (!writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::Script)) || !writer.writeString(c.scriptPath)
                    || !writer.writeCount(c.properties.size(), "script properties")) {
                    return false;
                }
                for (const auto &prop : c.properties) {
                    if (!writer.writeString(prop.name) || !writeOverrideValue(writer, prop.value)) {
                        return false;
                    }
                }
                return true;
            },
            [&writer](const SceneInstanceComponent &c) {
                if (!writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::SceneInstance)) || !writer.writeString(c.scenePath)
                    || !writer.writeCount(c.overrides.size(), "scene instance overrides")) {
                    return false;
                }
                for (const auto &entityOverride : c.overrides) {
                    if (!writer.writeCount(entityOverride.targetPath.size(), "override target path")) {
                        return false;
                    }
                    for (const std::uint64_t targetId : entityOverride.targetPath) {
                        if (!writer.writeU64(targetId)) {
                            return false;
                        }
                    }
                    if (!writer.writeCount(entityOverride.properties.size(), "override properties")) {
                        return false;
                    }
                    for (const auto &prop : entityOverride.properties) {
                        if (!writer.writeString(prop.property) || !writeOverrideValue(writer, prop.value)) {
                            return false;
                        }
                    }
                    if (!writer.writeCount(entityOverride.removedComponents.size(), "override removed components")) {
                        return false;
                    }
                    for (const auto &typeName : entityOverride.removedComponents) {
                        if (!writer.writeString(typeName)) {
                            return false;
                        }
                    }
                    if (!writer.writeCount(entityOverride.addedComponents.size(), "override added components")) {
                        return false;
                    }
                    for (const auto &addedComp : entityOverride.addedComponents) {
                        ComponentData asComponent = std::visit(
                            [](const auto &inner) -> ComponentData {
                                return inner;
                            },
                            addedComp);
                        if (!writeComponent(writer, asComponent)) {
                            return false;
                        }
                    }
                }
                return true;
            },
            [&writer](const TilemapComponent &c) {
                std::uint8_t filterTag = 0u;
                if (c.textureFilter == TextureFilterOverride::Linear) {
                    filterTag = 1u;
                } else if (c.textureFilter == TextureFilterOverride::Nearest) {
                    filterTag = 2u;
                }
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::Tilemap)) && writer.writeString(c.mapPath)
                    && writer.writeF32(c.pixelsPerUnit) && writer.writeI32(c.baseLayer) && writer.writeBool(c.generateCollision) && writer.writeBool(c.visible)
                    && writer.writeVec4(c.tint) && writer.writeU8(filterTag);
            },
            [&writer](const ParticleEmitter2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::ParticleEmitter2D)) && writer.writeBool(c.emitting)
                    && writer.writeBool(c.oneShot) && writer.writeBool(c.localSpace) && writer.writeI32(c.maxParticles) && writer.writeF32(c.emissionRate)
                    && writer.writeI32(c.burstCount) && writer.writeF32(c.lifetimeMin) && writer.writeF32(c.lifetimeMax) && writer.writeVec2(c.spawnOffset)
                    && writer.writeVec2(c.spawnArea) && writer.writeF32(c.directionAngle) && writer.writeF32(c.spreadAngle) && writer.writeF32(c.speedMin)
                    && writer.writeF32(c.speedMax) && writer.writeVec2(c.gravity) && writer.writeF32(c.damping) && writer.writeF32(c.rotationMin)
                    && writer.writeF32(c.rotationMax) && writer.writeF32(c.angularVelocityMin) && writer.writeF32(c.angularVelocityMax)
                    && writer.writeF32(c.sizeStart) && writer.writeF32(c.sizeEnd) && writer.writeVec4(c.colorStart) && writer.writeVec4(c.colorEnd)
                    && writer.writeString(c.texturePath) && writer.writeI32(c.layer) && writer.writeBool(c.additive);
            },
            [&writer](const PointLight2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::PointLight2D)) && writer.writeVec4(c.color) && writer.writeF32(c.intensity)
                    && writer.writeF32(c.radius) && writer.writeF32(c.falloff) && writer.writeBool(c.castShadows) && writer.writeBool(c.enabled);
            },
            [&writer](const DirectionalLight2DComponent &c) {
                return writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::DirectionalLight2D)) && writer.writeVec4(c.color)
                    && writer.writeF32(c.intensity) && writer.writeBool(c.enabled);
            },
            [&writer](const LightOccluder2DComponent &c) {
                std::uint8_t shapeTag = 0u;
                if (c.shape == LightOccluder2DShape::Circle) {
                    shapeTag = 1u;
                } else if (c.shape == LightOccluder2DShape::Polygon) {
                    shapeTag = 2u;
                }
                if (!writer.writeU8(static_cast<std::uint8_t>(BinaryComponentTag::LightOccluder2D)) || !writer.writeU8(shapeTag) || !writer.writeVec2(c.offset)
                    || !writer.writeVec2(c.size) || !writer.writeF32(c.radius) || !writer.writeCount(c.polygon.size(), "occluder polygon vertices")) {
                    return false;
                }
                for (const auto &vertex : c.polygon) {
                    if (!writer.writeVec2(vertex)) {
                        return false;
                    }
                }
                return writer.writeBool(c.closed) && writer.writeBool(c.enabled);
            },
        },
        comp);
}

inline bool readSpriteComponent(BinaryReader &reader, ComponentData &out)
{
    SpriteComponent c;
    std::uint32_t paramCount = 0;
    if (!reader.readString(c.texturePath) || !reader.readVec4(c.color) || !reader.readVec2(c.size) || !reader.readI32(c.layer) || !reader.readBool(c.flipX)
        || !reader.readBool(c.flipY) || !reader.readBool(c.visible) || !reader.readString(c.shaderPath) || !reader.readCount(paramCount, "shaderParams")) {
        return false;
    }
    c.shaderParams.reserve(paramCount);
    for (std::uint32_t i = 0; i < paramCount; ++i) {
        SpriteShaderParam param;
        if (!reader.readString(param.name) || !readShaderParamValue(reader, param.value)) {
            return false;
        }
        c.shaderParams.push_back(std::move(param));
    }
    if (!reader.readBool(c.useAtlas) || !reader.readF32(c.atlasRegion.x) || !reader.readF32(c.atlasRegion.y) || !reader.readF32(c.atlasRegion.width)
        || !reader.readF32(c.atlasRegion.height)) {
        return false;
    }
    out = std::move(c);
    return true;
}

inline bool readAnimatedSprite2DComponent(BinaryReader &reader, ComponentData &out)
{
    AnimatedSprite2DComponent c;
    std::uint32_t clipCount = 0;
    if (!reader.readI32(c.columns) || !reader.readI32(c.rows) || !reader.readString(c.defaultClip) || !reader.readBool(c.autoplay)
        || !reader.readCount(clipCount, "sprite animation clips")) {
        return false;
    }
    if (c.columns < 1 || c.rows < 1) {
        return reader.fail("invalid animated_sprite2d grid dimensions in binary scene");
    }
    c.clips.reserve(clipCount);
    for (std::uint32_t i = 0; i < clipCount; ++i) {
        SpriteAnimationClip clip;
        if (!reader.readString(clip.name) || !reader.readI32(clip.startFrame) || !reader.readI32(clip.endFrame) || !reader.readF32(clip.fps)
            || !reader.readBool(clip.loop)) {
            return false;
        }
        if (clip.startFrame < 0 || clip.endFrame < clip.startFrame) {
            return reader.fail("invalid sprite animation clip range in binary scene");
        }
        c.clips.push_back(std::move(clip));
    }
    out = std::move(c);
    return true;
}

inline bool readAnimationPlayerComponent(BinaryReader &reader, ComponentData &out)
{
    AnimationPlayerComponent c;
    std::uint32_t clipCount = 0;
    if (!reader.readString(c.defaultClip) || !reader.readBool(c.autoplay) || !reader.readCount(clipCount, "property animation clips")) {
        return false;
    }
    c.clips.reserve(clipCount);
    for (std::uint32_t ci = 0; ci < clipCount; ++ci) {
        PropertyAnimationClip clip;
        std::uint32_t trackCount = 0;
        if (!reader.readString(clip.name) || !reader.readF32(clip.duration) || !reader.readBool(clip.loop) || !reader.readF32(clip.speed)
            || !reader.readCount(trackCount, "property animation tracks")) {
            return false;
        }
        if (clip.duration < 0.0f) {
            return reader.fail("invalid property animation clip duration in binary scene");
        }
        clip.tracks.reserve(trackCount);
        for (std::uint32_t ti = 0; ti < trackCount; ++ti) {
            PropertyAnimationTrack track;
            std::uint8_t interpTag = 0;
            std::uint32_t keyCount = 0;
            if (!reader.readU64(track.targetEntityId) || !reader.readString(track.propertyPath) || !reader.readU8(interpTag)
                || !reader.readCount(keyCount, "property animation keyframes")) {
                return false;
            }
            if (interpTag == 0u) {
                track.interpolation = PropertyAnimationInterpolation::Step;
            } else if (interpTag == 1u) {
                track.interpolation = PropertyAnimationInterpolation::Linear;
            } else {
                return reader.fail("unknown property animation interpolation tag in binary scene");
            }
            track.keyframes.reserve(keyCount);
            for (std::uint32_t ki = 0; ki < keyCount; ++ki) {
                PropertyKeyframe key;
                if (!reader.readF32(key.time) || !readOverrideValue(reader, key.value)) {
                    return false;
                }
                if (key.time < 0.0f) {
                    return reader.fail("invalid property animation keyframe time in binary scene");
                }
                track.keyframes.push_back(std::move(key));
            }
            clip.tracks.push_back(std::move(track));
        }
        c.clips.push_back(std::move(clip));
    }
    out = std::move(c);
    return true;
}

inline bool readComponent(BinaryReader &reader, ComponentData &out, std::uint32_t version);

inline bool readSceneInstanceComponent(BinaryReader &reader, ComponentData &out, std::uint32_t version)
{
    SceneInstanceComponent c;
    std::uint32_t overrideCount = 0;
    if (!reader.readString(c.scenePath) || !reader.readCount(overrideCount, "scene instance overrides")) {
        return false;
    }
    c.overrides.reserve(overrideCount);
    for (std::uint32_t oi = 0; oi < overrideCount; ++oi) {
        EntityOverride entityOverride;
        std::uint32_t pathCount = 0;
        if (!reader.readCount(pathCount, "override target path")) {
            return false;
        }
        entityOverride.targetPath.reserve(pathCount);
        for (std::uint32_t pi = 0; pi < pathCount; ++pi) {
            std::uint64_t targetId = 0;
            if (!reader.readU64(targetId)) {
                return false;
            }
            if (targetId == kInvalidEntityId) {
                return reader.fail("invalid override target id in binary scene");
            }
            entityOverride.targetPath.push_back(targetId);
        }
        std::uint32_t propCount = 0;
        if (!reader.readCount(propCount, "override properties")) {
            return false;
        }
        entityOverride.properties.reserve(propCount);
        for (std::uint32_t pi = 0; pi < propCount; ++pi) {
            PropertyOverride prop;
            if (!reader.readString(prop.property) || !readOverrideValue(reader, prop.value)) {
                return false;
            }
            entityOverride.properties.push_back(std::move(prop));
        }
        if (version >= 2) {
            std::uint32_t removedCount = 0;
            if (!reader.readCount(removedCount, "override removed components")) {
                return false;
            }
            entityOverride.removedComponents.reserve(removedCount);
            for (std::uint32_t ri = 0; ri < removedCount; ++ri) {
                std::string typeName;
                if (!reader.readString(typeName)) {
                    return false;
                }
                entityOverride.removedComponents.push_back(std::move(typeName));
            }
            std::uint32_t addedCount = 0;
            if (!reader.readCount(addedCount, "override added components")) {
                return false;
            }
            entityOverride.addedComponents.reserve(addedCount);
            for (std::uint32_t ai = 0; ai < addedCount; ++ai) {
                ComponentData addedComp;
                if (!readComponent(reader, addedComp, version)) {
                    return false;
                }
                std::visit(
                    [&entityOverride](auto &&inner) {
                        using T = std::decay_t<decltype(inner)>;
                        if constexpr (!std::is_same_v<T, SceneInstanceComponent>) {
                            entityOverride.addedComponents.emplace_back(std::move(inner));
                        }
                    },
                    std::move(addedComp));
            }
        }
        c.overrides.push_back(std::move(entityOverride));
    }
    out = std::move(c);
    return true;
}

inline bool readComponent(BinaryReader &reader, ComponentData &out, std::uint32_t version)
{
    std::uint8_t rawTag = 0;
    if (!reader.readU8(rawTag)) {
        return false;
    }
    switch (static_cast<BinaryComponentTag>(rawTag)) {
    case BinaryComponentTag::Sprite:
        return readSpriteComponent(reader, out);
    case BinaryComponentTag::AnimatedSprite2D:
        return readAnimatedSprite2DComponent(reader, out);
    case BinaryComponentTag::AnimationPlayer:
        return readAnimationPlayerComponent(reader, out);
    case BinaryComponentTag::Camera2D: {
        Camera2DComponent c;
        if (!reader.readF32(c.zoom) || !reader.readF32(c.nearPlane) || !reader.readF32(c.farPlane) || !reader.readBool(c.primary)
            || !reader.readBool(c.ignoreRotation) || !reader.readBool(c.positionSmoothingEnabled) || !reader.readF32(c.positionSmoothingSpeed)
            || !reader.readVec2(c.followOffset) || !reader.readBool(c.limitsEnabled) || !reader.readF32(c.limitLeft) || !reader.readF32(c.limitRight)
            || !reader.readF32(c.limitBottom) || !reader.readF32(c.limitTop) || !reader.readF32(c.shakeMaxOffset) || !reader.readF32(c.shakeMaxRotation)
            || !reader.readF32(c.shakeDecay) || !reader.readU64(c.followTarget)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::Collider2D: {
        Collider2DComponent c;
        std::uint8_t shapeTag = 0;
        if (!reader.readU8(shapeTag) || !reader.readVec2(c.offset) || !reader.readVec2(c.size) || !reader.readF32(c.radius) || !reader.readBool(c.isTrigger)
            || !reader.readBool(c.hasDebugColor) || !reader.readVec4(c.debugColor)) {
            return false;
        }
        if (shapeTag == 0u) {
            c.shape = Collider2DShape::Box;
        } else if (shapeTag == 1u) {
            c.shape = Collider2DShape::Circle;
        } else {
            return reader.fail("unknown collider2d shape tag in binary scene");
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::Area2D: {
        Area2DComponent c;
        if (!reader.readBool(c.monitoring) || !reader.readBool(c.monitorable) || !reader.readU32(c.collisionLayer) || !reader.readU32(c.collisionMask)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::StaticBody2D: {
        StaticBody2DComponent c;
        if (!reader.readF32(c.friction) || !reader.readF32(c.restitution) || !reader.readVec2(c.constantLinearVelocity)
            || !reader.readF32(c.constantAngularVelocity) || !reader.readU32(c.collisionLayer) || !reader.readU32(c.collisionMask)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::AnimatableBody2D: {
        AnimatableBody2DComponent c;
        if (!reader.readF32(c.friction) || !reader.readF32(c.restitution) || !reader.readBool(c.syncToPhysics) || !reader.readU32(c.collisionLayer)
            || !reader.readU32(c.collisionMask)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::CharacterBody2D: {
        CharacterBody2DComponent c;
        std::uint8_t modeTag = 0;
        if (!reader.readU8(modeTag) || !reader.readVec2(c.upDirection) || !reader.readF32(c.floorMaxAngle) || !reader.readF32(c.floorSnapLength)
            || !reader.readBool(c.floorStopOnSlope) || !reader.readBool(c.slideOnCeiling) || !reader.readF32(c.wallMinSlideAngle)
            || !reader.readF32(c.safeMargin) || !reader.readU32(c.collisionLayer) || !reader.readU32(c.collisionMask)) {
            return false;
        }
        if (modeTag == 0u) {
            c.motionMode = CharacterBody2DMotionMode::Grounded;
        } else if (modeTag == 1u) {
            c.motionMode = CharacterBody2DMotionMode::Floating;
        } else {
            return reader.fail("unknown characterbody2d motion mode tag in binary scene");
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::RigidBody2D: {
        RigidBody2DComponent c;
        if (!reader.readF32(c.gravityScale) || !reader.readF32(c.mass) || !reader.readF32(c.linearDamping) || !reader.readF32(c.angularDamping)
            || !reader.readF32(c.friction) || !reader.readF32(c.restitution) || !reader.readBool(c.fixedRotation) || !reader.readBool(c.canSleep)
            || !reader.readBool(c.continuousCollision) || !reader.readF32(c.inertia) || !reader.readU32(c.collisionLayer) || !reader.readU32(c.collisionMask)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::AudioSource: {
        AudioSourceComponent c;
        if (!reader.readString(c.audioPath) || !reader.readF32(c.volume) || !reader.readF32(c.pitch) || !reader.readBool(c.loop)
            || !reader.readBool(c.playOnStart)) {
            return false;
        }
        out = std::move(c);
        return true;
    }
    case BinaryComponentTag::Script: {
        ScriptComponent c;
        std::uint32_t propCount = 0;
        if (!reader.readString(c.scriptPath) || !reader.readCount(propCount, "script properties")) {
            return false;
        }
        c.properties.reserve(propCount);
        for (std::uint32_t i = 0; i < propCount; ++i) {
            ScriptProperty prop;
            if (!reader.readString(prop.name) || !readOverrideValue(reader, prop.value)) {
                return false;
            }
            c.properties.push_back(std::move(prop));
        }
        out = std::move(c);
        return true;
    }
    case BinaryComponentTag::SceneInstance:
        return readSceneInstanceComponent(reader, out, version);
    case BinaryComponentTag::Tilemap: {
        TilemapComponent c;
        std::uint8_t filterTag = 0;
        if (!reader.readString(c.mapPath) || !reader.readF32(c.pixelsPerUnit) || !reader.readI32(c.baseLayer) || !reader.readBool(c.generateCollision)
            || !reader.readBool(c.visible) || !reader.readVec4(c.tint) || !reader.readU8(filterTag)) {
            return false;
        }
        if (filterTag == 0u) {
            c.textureFilter = TextureFilterOverride::Inherit;
        } else if (filterTag == 1u) {
            c.textureFilter = TextureFilterOverride::Linear;
        } else if (filterTag == 2u) {
            c.textureFilter = TextureFilterOverride::Nearest;
        } else {
            return reader.fail("unknown tilemap texture filter tag in binary scene");
        }
        out = std::move(c);
        return true;
    }
    case BinaryComponentTag::ParticleEmitter2D: {
        ParticleEmitter2DComponent c;
        if (!reader.readBool(c.emitting) || !reader.readBool(c.oneShot) || !reader.readBool(c.localSpace) || !reader.readI32(c.maxParticles)
            || !reader.readF32(c.emissionRate) || !reader.readI32(c.burstCount) || !reader.readF32(c.lifetimeMin) || !reader.readF32(c.lifetimeMax)
            || !reader.readVec2(c.spawnOffset) || !reader.readVec2(c.spawnArea) || !reader.readF32(c.directionAngle) || !reader.readF32(c.spreadAngle)
            || !reader.readF32(c.speedMin) || !reader.readF32(c.speedMax) || !reader.readVec2(c.gravity) || !reader.readF32(c.damping)
            || !reader.readF32(c.rotationMin) || !reader.readF32(c.rotationMax) || !reader.readF32(c.angularVelocityMin)
            || !reader.readF32(c.angularVelocityMax) || !reader.readF32(c.sizeStart) || !reader.readF32(c.sizeEnd) || !reader.readVec4(c.colorStart)
            || !reader.readVec4(c.colorEnd) || !reader.readString(c.texturePath) || !reader.readI32(c.layer) || !reader.readBool(c.additive)) {
            return false;
        }
        if (c.maxParticles < 0) {
            return reader.fail("invalid particle_emitter2d maxParticles in binary scene");
        }
        out = std::move(c);
        return true;
    }
    case BinaryComponentTag::PointLight2D: {
        PointLight2DComponent c;
        if (!reader.readVec4(c.color) || !reader.readF32(c.intensity) || !reader.readF32(c.radius) || !reader.readF32(c.falloff)
            || !reader.readBool(c.castShadows) || !reader.readBool(c.enabled)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::DirectionalLight2D: {
        DirectionalLight2DComponent c;
        if (!reader.readVec4(c.color) || !reader.readF32(c.intensity) || !reader.readBool(c.enabled)) {
            return false;
        }
        out = c;
        return true;
    }
    case BinaryComponentTag::LightOccluder2D: {
        LightOccluder2DComponent c;
        std::uint8_t shapeTag = 0;
        std::uint32_t vertexCount = 0;
        if (!reader.readU8(shapeTag) || !reader.readVec2(c.offset) || !reader.readVec2(c.size) || !reader.readF32(c.radius)
            || !reader.readCount(vertexCount, "occluder polygon vertices")) {
            return false;
        }
        if (shapeTag == 0u) {
            c.shape = LightOccluder2DShape::Box;
        } else if (shapeTag == 1u) {
            c.shape = LightOccluder2DShape::Circle;
        } else if (shapeTag == 2u) {
            c.shape = LightOccluder2DShape::Polygon;
        } else {
            return reader.fail("unknown light_occluder2d shape tag in binary scene");
        }
        c.polygon.reserve(vertexCount);
        for (std::uint32_t i = 0; i < vertexCount; ++i) {
            Vec2 v{};
            if (!reader.readVec2(v)) {
                return false;
            }
            c.polygon.push_back(v);
        }
        if (!reader.readBool(c.closed) || !reader.readBool(c.enabled)) {
            return false;
        }
        out = std::move(c);
        return true;
    }
    }
    return reader.fail("unknown component tag " + std::to_string(rawTag) + " in binary scene");
}

inline SceneIoResult writeSceneBinary(const Scene &scene, BinaryWriter &writer)
{
    const std::uint8_t qualityTag = scene.lightingQuality == LightingQuality::Performance ? 0u : 1u;
    if (!writer.writeBytes(kBinarySceneMagic.data(), kBinarySceneMagic.size()) || !writer.writeU32(kBinarySceneFormatVersion) || !writer.writeU32(0u)
        || !writer.writeString(scene.name) || !writer.writeBool(scene.lightingEnabled) || !writer.writeVec4(scene.ambientColor)
        || !writer.writeF32(scene.ambientIntensity) || !writer.writeU8(qualityTag) || !writer.writeCount(scene.entities.size(), "entities")) {
        return {false, writer.error()};
    }

    for (const auto &entity : scene.entities) {
        if (!writer.writeU64(entity.id) || !writer.writeU64(entity.parent) || !writer.writeString(entity.name) || !writer.writeBool(entity.visible)
            || !writer.writeBool(entity.enabled) || !writer.writeVec2(entity.transform.position) || !writer.writeF32(entity.transform.rotation)
            || !writer.writeVec2(entity.transform.scale) || !writer.writeCount(entity.signalConnections.size(), "signal connections")) {
            return {false, writer.error()};
        }
        for (const auto &conn : entity.signalConnections) {
            if (!writer.writeString(conn.signal) || !writer.writeU64(conn.target) || !writer.writeString(conn.method) || !writer.writeBool(conn.oneShot)) {
                return {false, writer.error()};
            }
        }
        if (!writer.writeCount(entity.components.size(), "components")) {
            return {false, writer.error()};
        }
        for (const auto &comp : entity.components) {
            if (!writeComponent(writer, comp)) {
                return {false, writer.error()};
            }
        }
    }

    return {true, {}};
}

inline SceneIoResult readSceneBinary(BinaryReader &reader, Scene &outScene)
{
    std::array<std::uint8_t, 4> magic{};
    std::uint32_t version = 0;
    std::uint32_t flags = 0;
    if (!reader.readBytes(magic.data(), magic.size())) {
        return {false, "invalid or truncated binary scene header"};
    }
    if (magic != kBinarySceneMagic) {
        return {false, "invalid binary scene magic header"};
    }
    if (!reader.readU32(version) || !reader.readU32(flags)) {
        return {false, "truncated binary scene header"};
    }
    if (version != kBinarySceneFormatVersion && version != 2 && version != 1) {
        return {false, "unsupported binary scene version " + std::to_string(version) + " (expected: " + std::to_string(kBinarySceneFormatVersion) + ")"};
    }

    Scene loaded;
    std::uint8_t qualityTag = 1u;
    std::uint32_t entityCount = 0;
    if (!reader.readString(loaded.name) || !reader.readBool(loaded.lightingEnabled) || !reader.readVec4(loaded.ambientColor)
        || !reader.readF32(loaded.ambientIntensity) || !reader.readU8(qualityTag) || !reader.readCount(entityCount, "entities")) {
        return {false, reader.error()};
    }
    if (qualityTag == 0u) {
        loaded.lightingQuality = LightingQuality::Performance;
    } else if (qualityTag == 1u) {
        loaded.lightingQuality = LightingQuality::Quality;
    } else {
        return {false, "unknown lighting quality tag in binary scene"};
    }

    loaded.entities.reserve(entityCount);
    for (std::uint32_t ei = 0; ei < entityCount; ++ei) {
        Entity entity;
        std::uint32_t signalCount = 0;
        if (!reader.readU64(entity.id) || !reader.readU64(entity.parent) || !reader.readString(entity.name)) {
            return {false, reader.error()};
        }
        if (version >= 3) {
            if (!reader.readBool(entity.visible) || !reader.readBool(entity.enabled)) {
                return {false, reader.error()};
            }
        }
        if (!reader.readVec2(entity.transform.position) || !reader.readF32(entity.transform.rotation) || !reader.readVec2(entity.transform.scale)
            || !reader.readCount(signalCount, "signal connections")) {
            return {false, reader.error()};
        }
        if (entity.id == kInvalidEntityId) {
            return {false, "invalid entity id in binary scene"};
        }
        entity.signalConnections.reserve(signalCount);
        for (std::uint32_t si = 0; si < signalCount; ++si) {
            SignalConnection conn;
            if (!reader.readString(conn.signal) || !reader.readU64(conn.target) || !reader.readString(conn.method) || !reader.readBool(conn.oneShot)) {
                return {false, reader.error()};
            }
            if (conn.signal.empty() || conn.target == kInvalidEntityId || conn.method.empty()) {
                return {false, "incomplete signal connection in binary scene"};
            }
            entity.signalConnections.push_back(std::move(conn));
        }
        std::uint32_t componentCount = 0;
        if (!reader.readCount(componentCount, "components")) {
            return {false, reader.error()};
        }
        entity.components.reserve(componentCount);
        for (std::uint32_t ci = 0; ci < componentCount; ++ci) {
            ComponentData comp;
            if (!readComponent(reader, comp, version)) {
                return {false, reader.error()};
            }
            entity.components.push_back(std::move(comp));
        }
        loaded.entities.push_back(std::move(entity));
    }

    if (!reader.atEnd()) {
        return {false, "unexpected trailing bytes in binary scene"};
    }

    loaded.syncNextId();
    outScene = std::move(loaded);
    return {true, {}, static_cast<int>(version), false};
}

} // namespace detail

/// writes `scene` in cooked little-endian binary format to `out`
inline SceneIoResult saveSceneBinaryToStream(const Scene &scene, std::ostream &out)
{
    detail::BinaryWriter writer(out);
    return detail::writeSceneBinary(scene, writer);
}

/// serializes `scene` in cooked little-endian binary format into `outBytes`
inline SceneIoResult saveSceneBinaryToBytes(const Scene &scene, std::vector<std::uint8_t> &outBytes)
{
    outBytes.clear();
    detail::BinaryWriter writer(outBytes);
    return detail::writeSceneBinary(scene, writer);
}

/// writes `scene` in cooked little-endian binary format to `path`
inline SceneIoResult saveSceneBinary(const Scene &scene, const std::string &path)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return {false, "failed to open file for writing"};
    }
    return saveSceneBinaryToStream(scene, out);
}

/// reads and validates a cooked binary `.ksceneb` scene from `in` into `outScene`
inline SceneIoResult loadSceneBinaryFromStream(std::istream &in, Scene &outScene)
{
    detail::BinaryReader reader(in);
    return detail::readSceneBinary(reader, outScene);
}

/// reads and validates a cooked binary `.ksceneb` scene from `bytes` into `outScene`
inline SceneIoResult loadSceneBinaryFromBytes(std::span<const std::uint8_t> bytes, Scene &outScene)
{
    detail::BinaryReader reader(bytes);
    return detail::readSceneBinary(reader, outScene);
}

/// reads and validates a cooked binary `.ksceneb` scene from a raw byte buffer into `outScene`
inline SceneIoResult loadSceneBinaryFromBuffer(const std::uint8_t *data, std::size_t size, Scene &outScene)
{
    if (data == nullptr && size > 0) {
        return {false, "null binary scene buffer"};
    }
    return loadSceneBinaryFromBytes(std::span<const std::uint8_t>(data, size), outScene);
}

/// reads and validates a cooked binary `.ksceneb` scene from `path` into `outScene`
inline SceneIoResult loadSceneBinary(const std::string &path, Scene &outScene)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return {false, "failed to open file for reading"};
    }
    return loadSceneBinaryFromStream(in, outScene);
}

} // namespace kaira::shared
