// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "script_bindings_internal.hpp"

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/shared/components.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace kaira::runtime::detail
{

namespace
{

void readOptionalBool(lua_State *L, int tableIndex, const char *key, bool &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_isnil(L, -1)) {
        out = lua_toboolean(L, -1) != 0;
    }
    lua_pop(L, 1);
}

void readOptionalInt(lua_State *L, int tableIndex, const char *key, int &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<int>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
}

void readOptionalUInt32(lua_State *L, int tableIndex, const char *key, std::uint32_t &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<std::uint32_t>(lua_tointeger(L, -1));
    }
    lua_pop(L, 1);
}

void readOptionalEntityId(lua_State *L, int tableIndex, const char *key, shared::EntityId &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<shared::EntityId>(lua_tointeger(L, -1));
    } else if (const auto *ent = static_cast<EntityUserdata *>(luaL_testudata(L, -1, kEntityMetatable))) {
        if (ent->scene && ent->scene->registry().valid(ent->entity)) {
            if (const auto *idComp = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
                out = idComp->id;
            }
        }
    }
    lua_pop(L, 1);
}

void readOptionalFloat(lua_State *L, int tableIndex, const char *key, float &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isnumber(L, -1)) {
        out = static_cast<float>(lua_tonumber(L, -1));
    }
    lua_pop(L, 1);
}

void readOptionalString(lua_State *L, int tableIndex, const char *key, std::string &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_isstring(L, -1)) {
        std::size_t len = 0;
        const char *str = lua_tolstring(L, -1, &len);
        out.assign(str, len);
    }
    lua_pop(L, 1);
}

void readOptionalVec2(lua_State *L, int tableIndex, const char *key, shared::Vec2 &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_istable(L, -1)) {
        const int vecIdx = lua_absindex(L, -1);
        lua_rawgeti(L, vecIdx, 1);
        if (lua_isnumber(L, -1)) {
            out.x = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 2);
        if (lua_isnumber(L, -1)) {
            out.y = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        readOptionalFloat(L, vecIdx, "x", out.x);
        readOptionalFloat(L, vecIdx, "y", out.y);
    }
    lua_pop(L, 1);
}

void readOptionalVec4(lua_State *L, int tableIndex, const char *key, shared::Vec4 &out)
{
    lua_getfield(L, tableIndex, key);
    if (lua_istable(L, -1)) {
        const int vecIdx = lua_absindex(L, -1);
        lua_rawgeti(L, vecIdx, 1);
        if (lua_isnumber(L, -1)) {
            out.x = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 2);
        if (lua_isnumber(L, -1)) {
            out.y = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 3);
        if (lua_isnumber(L, -1)) {
            out.z = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        lua_rawgeti(L, vecIdx, 4);
        if (lua_isnumber(L, -1)) {
            out.w = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        readOptionalFloat(L, vecIdx, "r", out.x);
        readOptionalFloat(L, vecIdx, "g", out.y);
        readOptionalFloat(L, vecIdx, "b", out.z);
        readOptionalFloat(L, vecIdx, "a", out.w);
        readOptionalFloat(L, vecIdx, "x", out.x);
        readOptionalFloat(L, vecIdx, "y", out.y);
        readOptionalFloat(L, vecIdx, "z", out.z);
        readOptionalFloat(L, vecIdx, "w", out.w);
    }
    lua_pop(L, 1);
}

bool readOverrideValueAt(lua_State *L, int index, shared::OverrideValue &out)
{
    const int absIndex = lua_absindex(L, index);
    const int type = lua_type(L, absIndex);
    if (type == LUA_TBOOLEAN) {
        out = lua_toboolean(L, absIndex) != 0;
        return true;
    }
    if (type == LUA_TNUMBER) {
        if (lua_isinteger(L, absIndex)) {
            out = static_cast<int>(lua_tointeger(L, absIndex));
        } else {
            out = static_cast<float>(lua_tonumber(L, absIndex));
        }
        return true;
    }
    if (type == LUA_TSTRING) {
        std::size_t len = 0;
        const char *str = lua_tolstring(L, absIndex, &len);
        out.emplace<std::string>(str, len);
        return true;
    }
    if (type == LUA_TTABLE) {
        float v4[4]{};
        if (readVecFromTable(L, absIndex, 4, v4)) {
            out = shared::Vec4{v4[0], v4[1], v4[2], v4[3]};
            return true;
        }
        float v2[2]{};
        if (readVecFromTable(L, absIndex, 2, v2)) {
            out = shared::Vec2{v2[0], v2[1]};
            return true;
        }
        shared::Vec4 named4{};
        lua_getfield(L, absIndex, "w");
        const bool hasW = !lua_isnil(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, absIndex, "a");
        const bool hasA = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (hasW || hasA) {
            readOptionalFloat(L, absIndex, "r", named4.x);
            readOptionalFloat(L, absIndex, "g", named4.y);
            readOptionalFloat(L, absIndex, "b", named4.z);
            readOptionalFloat(L, absIndex, "a", named4.w);
            readOptionalFloat(L, absIndex, "x", named4.x);
            readOptionalFloat(L, absIndex, "y", named4.y);
            readOptionalFloat(L, absIndex, "z", named4.z);
            readOptionalFloat(L, absIndex, "w", named4.w);
            out = named4;
            return true;
        }
        shared::Vec2 named2{};
        lua_getfield(L, absIndex, "x");
        const bool hasX = !lua_isnil(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, absIndex, "y");
        const bool hasY = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (hasX || hasY) {
            readOptionalFloat(L, absIndex, "x", named2.x);
            readOptionalFloat(L, absIndex, "y", named2.y);
            out = named2;
            return true;
        }
    }
    return false;
}

void readOptionalShaderParams(lua_State *L, int tableIndex, const char *key, std::vector<shared::SpriteShaderParam> &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    const int paramsIdx = lua_absindex(L, -1);
    lua_pushnil(L);
    while (lua_next(L, paramsIdx) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING) {
            shared::OverrideValue parsed;
            if (readOverrideValueAt(L, -1, parsed)) {
                shared::SpriteShaderParam param;
                param.name = lua_tostring(L, -2);
                if (const auto *f = std::get_if<float>(&parsed)) {
                    param.value = *f;
                    out.push_back(std::move(param));
                } else if (const auto *i = std::get_if<int>(&parsed)) {
                    param.value = static_cast<float>(*i);
                    out.push_back(std::move(param));
                } else if (const auto *v2 = std::get_if<shared::Vec2>(&parsed)) {
                    param.value = *v2;
                    out.push_back(std::move(param));
                } else if (const auto *v4 = std::get_if<shared::Vec4>(&parsed)) {
                    param.value = *v4;
                    out.push_back(std::move(param));
                }
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void readOptionalSpriteClips(lua_State *L, int tableIndex, const char *key, std::vector<shared::SpriteAnimationClip> &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    const int clipsIdx = lua_absindex(L, -1);
    const lua_Integer count = static_cast<lua_Integer>(lua_rawlen(L, clipsIdx));
    out.reserve(static_cast<std::size_t>(count));
    for (lua_Integer i = 1; i <= count; ++i) {
        lua_rawgeti(L, clipsIdx, i);
        if (lua_istable(L, -1)) {
            const int clipIdx = lua_absindex(L, -1);
            shared::SpriteAnimationClip clip;
            readOptionalString(L, clipIdx, "name", clip.name);
            readOptionalInt(L, clipIdx, "startFrame", clip.startFrame);
            readOptionalInt(L, clipIdx, "endFrame", clip.endFrame);
            readOptionalFloat(L, clipIdx, "fps", clip.fps);
            readOptionalBool(L, clipIdx, "loop", clip.loop);
            if (!clip.name.empty()) {
                out.push_back(std::move(clip));
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void readOptionalPropertyTracks(lua_State *L, int tableIndex, const char *key, std::vector<shared::PropertyAnimationTrack> &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    const int tracksIdx = lua_absindex(L, -1);
    const lua_Integer trackCount = static_cast<lua_Integer>(lua_rawlen(L, tracksIdx));
    out.reserve(static_cast<std::size_t>(trackCount));
    for (lua_Integer i = 1; i <= trackCount; ++i) {
        lua_rawgeti(L, tracksIdx, i);
        if (lua_istable(L, -1)) {
            const int trackIdx = lua_absindex(L, -1);
            shared::PropertyAnimationTrack track;
            readOptionalEntityId(L, trackIdx, "targetEntityId", track.targetEntityId);
            readOptionalString(L, trackIdx, "propertyPath", track.propertyPath);
            std::string interp;
            readOptionalString(L, trackIdx, "interpolation", interp);
            if (interp == "step") {
                track.interpolation = shared::PropertyAnimationInterpolation::Step;
            } else if (interp == "linear") {
                track.interpolation = shared::PropertyAnimationInterpolation::Linear;
            }

            lua_getfield(L, trackIdx, "keyframes");
            if (lua_istable(L, -1)) {
                const int keysIdx = lua_absindex(L, -1);
                const lua_Integer keyCount = static_cast<lua_Integer>(lua_rawlen(L, keysIdx));
                track.keyframes.reserve(static_cast<std::size_t>(keyCount));
                for (lua_Integer k = 1; k <= keyCount; ++k) {
                    lua_rawgeti(L, keysIdx, k);
                    if (lua_istable(L, -1)) {
                        const int keyIdx = lua_absindex(L, -1);
                        shared::PropertyKeyframe kf;
                        readOptionalFloat(L, keyIdx, "time", kf.time);
                        lua_getfield(L, keyIdx, "value");
                        if (readOverrideValueAt(L, -1, kf.value)) {
                            track.keyframes.push_back(std::move(kf));
                        }
                        lua_pop(L, 1);
                    }
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);

            if (!track.propertyPath.empty()) {
                out.push_back(std::move(track));
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void readOptionalPropertyClips(lua_State *L, int tableIndex, const char *key, std::vector<shared::PropertyAnimationClip> &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    const int clipsIdx = lua_absindex(L, -1);
    const lua_Integer count = static_cast<lua_Integer>(lua_rawlen(L, clipsIdx));
    out.reserve(static_cast<std::size_t>(count));
    for (lua_Integer i = 1; i <= count; ++i) {
        lua_rawgeti(L, clipsIdx, i);
        if (lua_istable(L, -1)) {
            const int clipIdx = lua_absindex(L, -1);
            shared::PropertyAnimationClip clip;
            readOptionalString(L, clipIdx, "name", clip.name);
            readOptionalFloat(L, clipIdx, "duration", clip.duration);
            readOptionalBool(L, clipIdx, "loop", clip.loop);
            readOptionalFloat(L, clipIdx, "speed", clip.speed);
            readOptionalPropertyTracks(L, clipIdx, "tracks", clip.tracks);
            if (!clip.name.empty()) {
                out.push_back(std::move(clip));
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void readOptionalScriptProperties(lua_State *L, int tableIndex, const char *key, std::vector<shared::ScriptProperty> &out)
{
    lua_getfield(L, tableIndex, key);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    const int propsIdx = lua_absindex(L, -1);
    lua_pushnil(L);
    while (lua_next(L, propsIdx) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING) {
            shared::OverrideValue parsed;
            if (readOverrideValueAt(L, -1, parsed)) {
                out.push_back(shared::ScriptProperty{lua_tostring(L, -2), std::move(parsed)});
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

shared::SpriteComponent parseSpriteComponent(lua_State *L, int opts)
{
    shared::SpriteComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "texturePath", c.texturePath);
        readOptionalVec4(L, opts, "color", c.color);
        readOptionalVec2(L, opts, "size", c.size);
        readOptionalInt(L, opts, "layer", c.layer);
        readOptionalBool(L, opts, "flipX", c.flipX);
        readOptionalBool(L, opts, "flipY", c.flipY);
        readOptionalBool(L, opts, "visible", c.visible);
        readOptionalString(L, opts, "shaderPath", c.shaderPath);
        readOptionalShaderParams(L, opts, "shaderParams", c.shaderParams);
        readOptionalBool(L, opts, "useAtlas", c.useAtlas);
        shared::Vec4 atlasVec{c.atlasRegion.x, c.atlasRegion.y, c.atlasRegion.width, c.atlasRegion.height};
        readOptionalVec4(L, opts, "atlasRegion", atlasVec);
        c.atlasRegion = {atlasVec.x, atlasVec.y, atlasVec.z, atlasVec.w};
    }
    return c;
}

shared::AnimatedSprite2DComponent parseAnimatedSprite2DComponent(lua_State *L, int opts)
{
    shared::AnimatedSprite2DComponent c;
    if (opts != 0) {
        readOptionalInt(L, opts, "columns", c.columns);
        readOptionalInt(L, opts, "rows", c.rows);
        readOptionalString(L, opts, "defaultClip", c.defaultClip);
        readOptionalBool(L, opts, "autoplay", c.autoplay);
        readOptionalSpriteClips(L, opts, "clips", c.clips);
    }
    return c;
}

shared::AnimationPlayerComponent parseAnimationPlayerComponent(lua_State *L, int opts)
{
    shared::AnimationPlayerComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "defaultClip", c.defaultClip);
        readOptionalBool(L, opts, "autoplay", c.autoplay);
        readOptionalPropertyClips(L, opts, "clips", c.clips);
    }
    return c;
}

shared::Camera2DComponent parseCamera2DComponent(lua_State *L, int opts)
{
    shared::Camera2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "zoom", c.zoom);
        readOptionalFloat(L, opts, "nearPlane", c.nearPlane);
        readOptionalFloat(L, opts, "farPlane", c.farPlane);
        readOptionalBool(L, opts, "primary", c.primary);
        readOptionalBool(L, opts, "ignoreRotation", c.ignoreRotation);
        readOptionalBool(L, opts, "positionSmoothingEnabled", c.positionSmoothingEnabled);
        readOptionalFloat(L, opts, "positionSmoothingSpeed", c.positionSmoothingSpeed);
        readOptionalVec2(L, opts, "followOffset", c.followOffset);
        readOptionalBool(L, opts, "limitsEnabled", c.limitsEnabled);
        readOptionalFloat(L, opts, "limitLeft", c.limitLeft);
        readOptionalFloat(L, opts, "limitRight", c.limitRight);
        readOptionalFloat(L, opts, "limitBottom", c.limitBottom);
        readOptionalFloat(L, opts, "limitTop", c.limitTop);
        readOptionalFloat(L, opts, "shakeMaxOffset", c.shakeMaxOffset);
        readOptionalFloat(L, opts, "shakeMaxRotation", c.shakeMaxRotation);
        readOptionalFloat(L, opts, "shakeDecay", c.shakeDecay);
        readOptionalEntityId(L, opts, "followTarget", c.followTarget);
    }
    return c;
}

shared::Collider2DComponent parseCollider2DComponent(lua_State *L, int opts)
{
    shared::Collider2DComponent c;
    if (opts != 0) {
        std::string shapeName;
        readOptionalString(L, opts, "shape", shapeName);
        if (shapeName == "circle") {
            c.shape = shared::Collider2DShape::Circle;
        } else if (shapeName == "box") {
            c.shape = shared::Collider2DShape::Box;
        }
        readOptionalVec2(L, opts, "offset", c.offset);
        readOptionalVec2(L, opts, "size", c.size);
        readOptionalFloat(L, opts, "radius", c.radius);
        readOptionalBool(L, opts, "isTrigger", c.isTrigger);
        readOptionalBool(L, opts, "hasDebugColor", c.hasDebugColor);
        readOptionalVec4(L, opts, "debugColor", c.debugColor);
    }
    return c;
}

shared::Area2DComponent parseArea2DComponent(lua_State *L, int opts)
{
    shared::Area2DComponent c;
    if (opts != 0) {
        readOptionalBool(L, opts, "monitoring", c.monitoring);
        readOptionalBool(L, opts, "monitorable", c.monitorable);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::StaticBody2DComponent parseStaticBody2DComponent(lua_State *L, int opts)
{
    shared::StaticBody2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "friction", c.friction);
        readOptionalFloat(L, opts, "restitution", c.restitution);
        readOptionalVec2(L, opts, "constantLinearVelocity", c.constantLinearVelocity);
        readOptionalFloat(L, opts, "constantAngularVelocity", c.constantAngularVelocity);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::AnimatableBody2DComponent parseAnimatableBody2DComponent(lua_State *L, int opts)
{
    shared::AnimatableBody2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "friction", c.friction);
        readOptionalFloat(L, opts, "restitution", c.restitution);
        readOptionalBool(L, opts, "syncToPhysics", c.syncToPhysics);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::CharacterBody2DComponent parseCharacterBody2DComponent(lua_State *L, int opts)
{
    shared::CharacterBody2DComponent c;
    if (opts != 0) {
        std::string mode;
        readOptionalString(L, opts, "motionMode", mode);
        if (mode == "floating") {
            c.motionMode = shared::CharacterBody2DMotionMode::Floating;
        } else if (mode == "grounded") {
            c.motionMode = shared::CharacterBody2DMotionMode::Grounded;
        }
        readOptionalVec2(L, opts, "upDirection", c.upDirection);
        readOptionalFloat(L, opts, "floorMaxAngle", c.floorMaxAngle);
        readOptionalFloat(L, opts, "floorSnapLength", c.floorSnapLength);
        readOptionalBool(L, opts, "floorStopOnSlope", c.floorStopOnSlope);
        readOptionalBool(L, opts, "slideOnCeiling", c.slideOnCeiling);
        readOptionalFloat(L, opts, "wallMinSlideAngle", c.wallMinSlideAngle);
        readOptionalFloat(L, opts, "safeMargin", c.safeMargin);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::RigidBody2DComponent parseRigidBody2DComponent(lua_State *L, int opts)
{
    shared::RigidBody2DComponent c;
    if (opts != 0) {
        readOptionalFloat(L, opts, "gravityScale", c.gravityScale);
        readOptionalFloat(L, opts, "mass", c.mass);
        readOptionalFloat(L, opts, "linearDamping", c.linearDamping);
        readOptionalFloat(L, opts, "angularDamping", c.angularDamping);
        readOptionalFloat(L, opts, "friction", c.friction);
        readOptionalFloat(L, opts, "restitution", c.restitution);
        readOptionalBool(L, opts, "fixedRotation", c.fixedRotation);
        readOptionalBool(L, opts, "canSleep", c.canSleep);
        readOptionalBool(L, opts, "continuousCollision", c.continuousCollision);
        readOptionalFloat(L, opts, "inertia", c.inertia);
        readOptionalUInt32(L, opts, "collisionLayer", c.collisionLayer);
        readOptionalUInt32(L, opts, "collisionMask", c.collisionMask);
    }
    return c;
}

shared::AudioSourceComponent parseAudioSourceComponent(lua_State *L, int opts)
{
    shared::AudioSourceComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "audioPath", c.audioPath);
        readOptionalFloat(L, opts, "volume", c.volume);
        readOptionalFloat(L, opts, "pitch", c.pitch);
        readOptionalBool(L, opts, "loop", c.loop);
        readOptionalBool(L, opts, "playOnStart", c.playOnStart);
    }
    return c;
}

shared::ScriptComponent parseScriptComponent(lua_State *L, int opts)
{
    shared::ScriptComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "scriptPath", c.scriptPath);
        readOptionalScriptProperties(L, opts, "properties", c.properties);
    }
    return c;
}

shared::TilemapComponent parseTilemapComponent(lua_State *L, int opts)
{
    shared::TilemapComponent c;
    if (opts != 0) {
        readOptionalString(L, opts, "mapPath", c.mapPath);
        readOptionalFloat(L, opts, "pixelsPerUnit", c.pixelsPerUnit);
        readOptionalInt(L, opts, "baseLayer", c.baseLayer);
        readOptionalBool(L, opts, "generateCollision", c.generateCollision);
        readOptionalBool(L, opts, "visible", c.visible);
        readOptionalVec4(L, opts, "tint", c.tint);
        std::string filter;
        readOptionalString(L, opts, "textureFilter", filter);
        if (filter == "linear") {
            c.textureFilter = shared::TextureFilterOverride::Linear;
        } else if (filter == "nearest") {
            c.textureFilter = shared::TextureFilterOverride::Nearest;
        } else if (filter == "inherit") {
            c.textureFilter = shared::TextureFilterOverride::Inherit;
        }
    }
    return c;
}

shared::ParticleEmitter2DComponent parseParticleEmitter2DComponent(lua_State *L, int opts)
{
    shared::ParticleEmitter2DComponent c;
    if (opts != 0) {
        readOptionalBool(L, opts, "emitting", c.emitting);
        readOptionalBool(L, opts, "oneShot", c.oneShot);
        readOptionalBool(L, opts, "localSpace", c.localSpace);
        readOptionalInt(L, opts, "maxParticles", c.maxParticles);
        readOptionalFloat(L, opts, "emissionRate", c.emissionRate);
        readOptionalInt(L, opts, "burstCount", c.burstCount);
        readOptionalFloat(L, opts, "lifetimeMin", c.lifetimeMin);
        readOptionalFloat(L, opts, "lifetimeMax", c.lifetimeMax);
        readOptionalVec2(L, opts, "spawnOffset", c.spawnOffset);
        readOptionalVec2(L, opts, "spawnArea", c.spawnArea);
        readOptionalFloat(L, opts, "directionAngle", c.directionAngle);
        readOptionalFloat(L, opts, "spreadAngle", c.spreadAngle);
        readOptionalFloat(L, opts, "speedMin", c.speedMin);
        readOptionalFloat(L, opts, "speedMax", c.speedMax);
        readOptionalVec2(L, opts, "gravity", c.gravity);
        readOptionalFloat(L, opts, "damping", c.damping);
        readOptionalFloat(L, opts, "rotationMin", c.rotationMin);
        readOptionalFloat(L, opts, "rotationMax", c.rotationMax);
        readOptionalFloat(L, opts, "angularVelocityMin", c.angularVelocityMin);
        readOptionalFloat(L, opts, "angularVelocityMax", c.angularVelocityMax);
        readOptionalFloat(L, opts, "sizeStart", c.sizeStart);
        readOptionalFloat(L, opts, "sizeEnd", c.sizeEnd);
        readOptionalVec4(L, opts, "colorStart", c.colorStart);
        readOptionalVec4(L, opts, "colorEnd", c.colorEnd);
        readOptionalString(L, opts, "texturePath", c.texturePath);
        readOptionalInt(L, opts, "layer", c.layer);
        readOptionalBool(L, opts, "additive", c.additive);
    }
    return c;
}

shared::PointLight2DComponent parsePointLight2DComponent(lua_State *L, int opts)
{
    shared::PointLight2DComponent c;
    if (opts != 0) {
        readOptionalVec4(L, opts, "color", c.color);
        readOptionalFloat(L, opts, "intensity", c.intensity);
        readOptionalFloat(L, opts, "radius", c.radius);
        readOptionalFloat(L, opts, "falloff", c.falloff);
        readOptionalBool(L, opts, "castShadows", c.castShadows);
        readOptionalBool(L, opts, "enabled", c.enabled);
    }
    return c;
}

shared::DirectionalLight2DComponent parseDirectionalLight2DComponent(lua_State *L, int opts)
{
    shared::DirectionalLight2DComponent c;
    if (opts != 0) {
        readOptionalVec4(L, opts, "color", c.color);
        readOptionalFloat(L, opts, "intensity", c.intensity);
        readOptionalBool(L, opts, "enabled", c.enabled);
    }
    return c;
}

shared::LightOccluder2DComponent parseLightOccluder2DComponent(lua_State *L, int opts)
{
    shared::LightOccluder2DComponent c;
    if (opts != 0) {
        std::string shapeName;
        readOptionalString(L, opts, "shape", shapeName);
        if (shapeName == "circle") {
            c.shape = shared::LightOccluder2DShape::Circle;
        } else if (shapeName == "polygon") {
            c.shape = shared::LightOccluder2DShape::Polygon;
        } else if (shapeName == "box") {
            c.shape = shared::LightOccluder2DShape::Box;
        }
        readOptionalVec2(L, opts, "offset", c.offset);
        readOptionalVec2(L, opts, "size", c.size);
        readOptionalFloat(L, opts, "radius", c.radius);
        readOptionalBool(L, opts, "closed", c.closed);
        readOptionalBool(L, opts, "enabled", c.enabled);
        lua_getfield(L, opts, "polygon");
        if (lua_istable(L, -1)) {
            const int polyIdx = lua_absindex(L, -1);
            const lua_Integer count = static_cast<lua_Integer>(lua_rawlen(L, polyIdx));
            c.polygon.reserve(static_cast<std::size_t>(count));
            for (lua_Integer i = 1; i <= count; ++i) {
                lua_rawgeti(L, polyIdx, i);
                if (lua_istable(L, -1)) {
                    const int ptIdx = lua_absindex(L, -1);
                    shared::Vec2 pt{0.0f, 0.0f};
                    lua_rawgeti(L, ptIdx, 1);
                    if (lua_isnumber(L, -1)) {
                        pt.x = static_cast<float>(lua_tonumber(L, -1));
                    }
                    lua_pop(L, 1);
                    lua_rawgeti(L, ptIdx, 2);
                    if (lua_isnumber(L, -1)) {
                        pt.y = static_cast<float>(lua_tonumber(L, -1));
                    }
                    lua_pop(L, 1);
                    c.polygon.push_back(pt);
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
    }
    return c;
}

bool parseComponentFromLua(lua_State *L, std::string_view typeName, int optsIndex, shared::ComponentData &out)
{
    if (typeName == "sprite") {
        out = parseSpriteComponent(L, optsIndex);
        return true;
    }
    if (typeName == "animated_sprite2d") {
        out = parseAnimatedSprite2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "animation_player") {
        out = parseAnimationPlayerComponent(L, optsIndex);
        return true;
    }
    if (typeName == "camera2d") {
        out = parseCamera2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "collider2d") {
        out = parseCollider2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "area2d") {
        out = parseArea2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "static_body2d") {
        out = parseStaticBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "animatable_body2d") {
        out = parseAnimatableBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "character_body2d") {
        out = parseCharacterBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "rigid_body2d") {
        out = parseRigidBody2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "audio_source") {
        out = parseAudioSourceComponent(L, optsIndex);
        return true;
    }
    if (typeName == "script") {
        out = parseScriptComponent(L, optsIndex);
        return true;
    }
    if (typeName == "tilemap") {
        out = parseTilemapComponent(L, optsIndex);
        return true;
    }
    if (typeName == "particle_emitter2d") {
        out = parseParticleEmitter2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "point_light2d") {
        out = parsePointLight2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "directional_light2d") {
        out = parseDirectionalLight2DComponent(L, optsIndex);
        return true;
    }
    if (typeName == "light_occluder2d") {
        out = parseLightOccluder2DComponent(L, optsIndex);
        return true;
    }
    return false;
}

} // namespace

int sceneCreateEntity(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->self || !bridge->scene || !*bridge->scene) {
        lua_pushnil(L);
        return 1;
    }

    const std::string name = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    shared::Transform2D transform{};
    if (lua_isnumber(L, 2)) {
        transform.position.x = static_cast<float>(lua_tonumber(L, 2));
    }
    if (lua_isnumber(L, 3)) {
        transform.position.y = static_cast<float>(lua_tonumber(L, 3));
    }
    if (lua_isnumber(L, 4)) {
        transform.rotation = static_cast<float>(lua_tonumber(L, 4));
    }

    shared::EntityId parentId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 5)) {
        if (const auto *parentEnt = static_cast<EntityUserdata *>(luaL_testudata(L, 5, kEntityMetatable))) {
            if (parentEnt->scene && parentEnt->scene->registry().valid(parentEnt->entity)) {
                if (const auto *idComp = parentEnt->scene->registry().try_get<IdComponent>(parentEnt->entity)) {
                    parentId = idComp->id;
                }
            }
        }
    }

    const entt::entity entity = bridge->self->createEntity(name, transform, parentId);
    if (entity == entt::null) {
        lua_pushnil(L);
        return 1;
    }
    pushEntity(L, *bridge->scene, entity);
    return 1;
}

int entityAddComponent(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *ent = static_cast<EntityUserdata *>(luaL_checkudata(L, 1, kEntityMetatable));
    const char *typeName = luaL_checkstring(L, 2);
    int optsIndex = 0;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        optsIndex = 3;
    }

    if (!bridge || !bridge->self || !ent || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }

    shared::ComponentData data;
    if (!parseComponentFromLua(L, typeName, optsIndex, data)) {
        if (bridge->log && *bridge->log) {
            (*bridge->log)(ScriptLogLevel::Error, std::string("unknown component type '") + typeName + "' (expected snake_case name)");
        }
        lua_pushboolean(L, 0);
        return 1;
    }

    lua_pushboolean(L, bridge->self->addComponent(ent->entity, data) ? 1 : 0);
    return 1;
}

int entityRemoveComponent(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *ent = static_cast<EntityUserdata *>(luaL_checkudata(L, 1, kEntityMetatable));
    const char *typeName = luaL_checkstring(L, 2);
    if (!bridge || !bridge->self || !ent || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, bridge->self->removeComponent(ent->entity, typeName) ? 1 : 0);
    return 1;
}

int entityHasComponent(lua_State *L)
{
    EngineBridge *bridge = getBridge(L);
    const auto *ent = static_cast<EntityUserdata *>(luaL_checkudata(L, 1, kEntityMetatable));
    const char *typeName = luaL_checkstring(L, 2);
    if (!bridge || !bridge->self || !ent || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, bridge->self->hasComponent(ent->entity, typeName) ? 1 : 0);
    return 1;
}

} // namespace kaira::runtime::detail
