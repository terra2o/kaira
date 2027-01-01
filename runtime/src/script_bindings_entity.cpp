// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "script_bindings_internal.hpp"

#include "kaira/runtime/camera2d_helpers.hpp"
#include "kaira/runtime/particle_system.hpp"
#include "kaira/runtime/physics_world.hpp"
#include "kaira/runtime/property_animation.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/sprite_animation.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <variant>

namespace kaira::runtime::detail
{

namespace
{

int entityGetId(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushinteger(L, 0);
        return 1;
    }
    const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity);
    lua_pushinteger(L, id ? static_cast<lua_Integer>(id->id) : 0);
    return 1;
}

int entityGetName(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushstring(L, "");
        return 1;
    }
    const auto *name = ent->scene->registry().try_get<NameComponent>(ent->entity);
    lua_pushstring(L, name ? name->name.c_str() : "");
    return 1;
}

int entityGetPosition(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity);
    if (!tr) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    lua_pushnumber(L, tr->local.position.x);
    lua_pushnumber(L, tr->local.position.y);
    return 2;
}

int entityGetWorldPosition(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    if (const auto *world = ent->scene->registry().try_get<WorldTransformComponent>(ent->entity)) {
        lua_pushnumber(L, world->world[2][0]);
        lua_pushnumber(L, world->world[2][1]);
        return 2;
    }
    const auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity);
    lua_pushnumber(L, tr ? tr->local.position.x : 0.0);
    lua_pushnumber(L, tr ? tr->local.position.y : 0.0);
    return 2;
}

void syncEntityBodyTransform(lua_State *L, const EntityUserdata *ent)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return;
    }
    const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity);
    if (!id || !(*bridge->physics)->hasBody(id->id)) {
        return;
    }
    ent->scene->updateWorldTransforms();
    if (const auto *world = ent->scene->registry().try_get<WorldTransformComponent>(ent->entity)) {
        const shared::Vec2 worldPos{world->world[2][0], world->world[2][1]};
        const float worldRot = std::atan2(world->world[0][1], world->world[0][0]);
        (*bridge->physics)->setBodyTransform(id->id, worldPos, worldRot);
    } else if (const auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity)) {
        (*bridge->physics)->setBodyTransform(id->id, tr->local.position, tr->local.rotation);
    }
}

int entitySetPosition(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity)) {
            tr->local.position.x = x;
            tr->local.position.y = y;
            syncEntityBodyTransform(L, ent);
        }
    }
    return 0;
}

int entityGetRotation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    const auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity);
    lua_pushnumber(L, tr ? tr->local.rotation : 0.0);
    return 1;
}

int entitySetRotation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto radians = static_cast<float>(luaL_checknumber(L, 2));
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity)) {
            tr->local.rotation = radians;
            syncEntityBodyTransform(L, ent);
        }
    }
    return 0;
}

int entityGetScale(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (!ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnumber(L, 1.0);
        lua_pushnumber(L, 1.0);
        return 2;
    }
    const auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity);
    if (!tr) {
        lua_pushnumber(L, 1.0);
        lua_pushnumber(L, 1.0);
        return 2;
    }
    lua_pushnumber(L, tr->local.scale.x);
    lua_pushnumber(L, tr->local.scale.y);
    return 2;
}

int entitySetScale(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *tr = ent->scene->registry().try_get<TransformComponent>(ent->entity)) {
            tr->local.scale.x = x;
            tr->local.scale.y = y;
        }
    }
    return 0;
}

int entitySetColor(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto r = static_cast<float>(luaL_checknumber(L, 2));
    const auto g = static_cast<float>(luaL_checknumber(L, 3));
    const auto b = static_cast<float>(luaL_checknumber(L, 4));
    const auto a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->color = {r, g, b, a};
        }
    }
    return 0;
}

int entityGetColor(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            lua_pushnumber(L, sprite->color.x);
            lua_pushnumber(L, sprite->color.y);
            lua_pushnumber(L, sprite->color.z);
            lua_pushnumber(L, sprite->color.w);
            return 4;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetVisible(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool visible = lua_toboolean(L, 2) != 0;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ent->scene->setEntityVisible(ent->entity, visible);
        auto &registry = ent->scene->registry();
        if (auto *sprite = registry.try_get<SpriteComponent>(ent->entity)) {
            sprite->visible = visible;
        }
        if (auto *tilemap = registry.try_get<TilemapComponent>(ent->entity)) {
            tilemap->visible = visible;
        }
    }
    return 0;
}

int entityIsVisible(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool visible = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        visible = ent->scene->isEntityVisible(ent->entity);
        const auto &registry = ent->scene->registry();
        if (const auto *sprite = registry.try_get<SpriteComponent>(ent->entity)) {
            visible = visible && sprite->visible;
        } else if (const auto *tilemap = registry.try_get<TilemapComponent>(ent->entity)) {
            visible = visible && tilemap->visible;
        }
    }
    lua_pushboolean(L, visible ? 1 : 0);
    return 1;
}

int entitySetFlipX(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool flipX = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->flipX = flipX;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetFlipX(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool flipX = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            flipX = sprite->flipX;
        }
    }
    lua_pushboolean(L, flipX ? 1 : 0);
    return 1;
}

int entitySetFlipY(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool flipY = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->flipY = flipY;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetFlipY(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool flipY = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            flipY = sprite->flipY;
        }
    }
    lua_pushboolean(L, flipY ? 1 : 0);
    return 1;
}

int entitySetSpriteSize(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto w = static_cast<float>(luaL_checknumber(L, 2));
    const auto h = static_cast<float>(luaL_checknumber(L, 3));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->size = {w, h};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetSpriteSize(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            lua_pushnumber(L, sprite->size.x);
            lua_pushnumber(L, sprite->size.y);
            return 2;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetSpriteLayer(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const int layer = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->layer = layer;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetSpriteLayer(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            lua_pushinteger(L, sprite->layer);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetTexture(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    std::string texturePath;
    if (!lua_isnoneornil(L, 2)) {
        texturePath = luaL_checkstring(L, 2);
    }
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->texturePath = std::move(texturePath);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetTexture(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            if (!sprite->texturePath.empty()) {
                lua_pushlstring(L, sprite->texturePath.data(), sprite->texturePath.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetTilemapTint(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto r = static_cast<float>(luaL_checknumber(L, 2));
    const auto g = static_cast<float>(luaL_checknumber(L, 3));
    const auto b = static_cast<float>(luaL_checknumber(L, 4));
    const auto a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *tilemap = ent->scene->registry().try_get<TilemapComponent>(ent->entity)) {
            tilemap->tint = {r, g, b, a};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetTilemapTint(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *tilemap = ent->scene->registry().try_get<TilemapComponent>(ent->entity)) {
            lua_pushnumber(L, tilemap->tint.x);
            lua_pushnumber(L, tilemap->tint.y);
            lua_pushnumber(L, tilemap->tint.z);
            lua_pushnumber(L, tilemap->tint.w);
            return 4;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetTilemapBaseLayer(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const int baseLayer = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *tilemap = ent->scene->registry().try_get<TilemapComponent>(ent->entity)) {
            tilemap->baseLayer = baseLayer;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetTilemapBaseLayer(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *tilemap = ent->scene->registry().try_get<TilemapComponent>(ent->entity)) {
            lua_pushinteger(L, tilemap->baseLayer);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityGetShader(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            if (!sprite->shaderPath.empty()) {
                lua_pushlstring(L, sprite->shaderPath.data(), sprite->shaderPath.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetShader(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    std::string shaderPath;
    if (!lua_isnoneornil(L, 2)) {
        shaderPath = luaL_checkstring(L, 2);
    }
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->shaderPath = std::move(shaderPath);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entitySetShaderParam(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *name = luaL_checkstring(L, 2);
    const int valueArgs = lua_gettop(L) - 2;

    shared::SpriteShaderValue value;
    if (valueArgs == 1) {
        value = static_cast<float>(luaL_checknumber(L, 3));
    } else if (valueArgs == 2) {
        value = shared::Vec2{
            static_cast<float>(luaL_checknumber(L, 3)),
            static_cast<float>(luaL_checknumber(L, 4)),
        };
    } else if (valueArgs == 4) {
        value = shared::Vec4{
            static_cast<float>(luaL_checknumber(L, 3)),
            static_cast<float>(luaL_checknumber(L, 4)),
            static_cast<float>(luaL_checknumber(L, 5)),
            static_cast<float>(luaL_checknumber(L, 6)),
        };
    } else {
        return luaL_error(L, "setShaderParam expects 1 (float), 2 (vec2), or 4 (vec4) numeric values");
    }

    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            for (auto &param : sprite->shaderParams) {
                if (param.name == name) {
                    param.value = value;
                    lua_pushboolean(L, 1);
                    return 1;
                }
            }
            sprite->shaderParams.push_back({name, value});
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetShaderParam(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *name = luaL_checkstring(L, 2);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            for (const auto &param : sprite->shaderParams) {
                if (param.name != name) {
                    continue;
                }
                return std::visit(
                    [L](const auto &v) -> int {
                        using T = std::decay_t<decltype(v)>;
                        if constexpr (std::is_same_v<T, float>) {
                            lua_pushnumber(L, v);
                            return 1;
                        } else if constexpr (std::is_same_v<T, shared::Vec2>) {
                            lua_pushnumber(L, v.x);
                            lua_pushnumber(L, v.y);
                            return 2;
                        } else {
                            lua_pushnumber(L, v.x);
                            lua_pushnumber(L, v.y);
                            lua_pushnumber(L, v.z);
                            lua_pushnumber(L, v.w);
                            return 4;
                        }
                    },
                    param.value);
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityClearShaderParams(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->shaderParams.clear();
        }
    }
    return 0;
}

int entitySetAtlasRegion(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    const auto width = static_cast<float>(luaL_checknumber(L, 4));
    const auto height = static_cast<float>(luaL_checknumber(L, 5));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->useAtlas = true;
            sprite->atlasRegion = {x, y, width, height};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetAtlasRegion(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity); sprite != nullptr && sprite->useAtlas) {
            lua_pushnumber(L, sprite->atlasRegion.x);
            lua_pushnumber(L, sprite->atlasRegion.y);
            lua_pushnumber(L, sprite->atlasRegion.width);
            lua_pushnumber(L, sprite->atlasRegion.height);
            return 4;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityClearAtlasRegion(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *sprite = ent->scene->registry().try_get<SpriteComponent>(ent->entity)) {
            sprite->useAtlas = false;
        }
    }
    return 0;
}

int entityPlayAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *clipName = luaL_checkstring(L, 2);
    const bool restart = lua_toboolean(L, 3) != 0;
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ok = playSpriteAnimation(*ent->scene, ent->entity, clipName, restart);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityStopAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        stopSpriteAnimation(*ent->scene, ent->entity);
    }
    return 0;
}

int entityPauseAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        pauseSpriteAnimation(*ent->scene, ent->entity);
    }
    return 0;
}

int entitySetAnimationFrame(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto frame = static_cast<int>(luaL_checkinteger(L, 2));
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        setSpriteAnimationFrame(*ent->scene, ent->entity, frame);
    }
    return 0;
}

int entityGetAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *anim = ent->scene->registry().try_get<AnimatedSprite2DComponent>(ent->entity)) {
            if (!anim->currentClip.empty()) {
                lua_pushlstring(L, anim->currentClip.data(), anim->currentClip.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityIsAnimationPlaying(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool playing = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *anim = ent->scene->registry().try_get<AnimatedSprite2DComponent>(ent->entity)) {
            playing = anim->playing;
        }
    }
    lua_pushboolean(L, playing ? 1 : 0);
    return 1;
}

int entityStartParticles(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ok = startParticleEmitter(*ent->scene, ent->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityStopParticles(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ok = stopParticleEmitter(*ent->scene, ent->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityRestartParticles(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ok = restartParticleEmitter(*ent->scene, ent->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityEmitBurst(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const int count = lua_isnoneornil(L, 2) ? -1 : static_cast<int>(luaL_checkinteger(L, 2));
    int spawned = 0;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        spawned = emitParticleBurst(*ent->scene, ent->entity, count);
    }
    lua_pushinteger(L, spawned);
    return 1;
}

int entityClearParticles(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ok = clearParticleEmitter(*ent->scene, ent->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityIsParticlesEmitting(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool emitting = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *emitter = ent->scene->registry().try_get<ParticleEmitter2DComponent>(ent->entity)) {
            emitting = emitter->emitting;
        }
    }
    lua_pushboolean(L, emitting ? 1 : 0);
    return 1;
}

int entityGetParticleCount(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    lua_Integer count = 0;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *emitter = ent->scene->registry().try_get<ParticleEmitter2DComponent>(ent->entity)) {
            count = static_cast<lua_Integer>(emitter->particles.size());
        }
    }
    lua_pushinteger(L, count);
    return 1;
}

int entitySetLightEnabled(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        auto &registry = ent->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(ent->entity)) {
            point->enabled = enabled;
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(ent->entity)) {
            dir->enabled = enabled;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entityIsLightEnabled(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool enabled = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        const auto &registry = ent->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(ent->entity)) {
            enabled = point->enabled;
        } else if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(ent->entity)) {
            enabled = dir->enabled;
        }
    }
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int entitySetLightColor(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float r = static_cast<float>(luaL_checknumber(L, 2));
    const float g = static_cast<float>(luaL_checknumber(L, 3));
    const float b = static_cast<float>(luaL_checknumber(L, 4));
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        auto &registry = ent->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(ent->entity)) {
            point->color = {r, g, b, point->color.w};
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(ent->entity)) {
            dir->color = {r, g, b, dir->color.w};
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entitySetLightIntensity(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float intensity = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        auto &registry = ent->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(ent->entity)) {
            point->intensity = intensity;
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(ent->entity)) {
            dir->intensity = intensity;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entitySetLightRadius(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float radius = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *point = ent->scene->registry().try_get<PointLight2DComponent>(ent->entity)) {
            point->radius = radius;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entitySetLightCastShadows(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool castShadows = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *point = ent->scene->registry().try_get<PointLight2DComponent>(ent->entity)) {
            point->castShadows = castShadows;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entityGetLightColor(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        const auto &registry = ent->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(ent->entity)) {
            lua_pushnumber(L, point->color.x);
            lua_pushnumber(L, point->color.y);
            lua_pushnumber(L, point->color.z);
            return 3;
        }
        if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(ent->entity)) {
            lua_pushnumber(L, dir->color.x);
            lua_pushnumber(L, dir->color.y);
            lua_pushnumber(L, dir->color.z);
            return 3;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityGetLightIntensity(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        const auto &registry = ent->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(ent->entity)) {
            lua_pushnumber(L, point->intensity);
            return 1;
        }
        if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(ent->entity)) {
            lua_pushnumber(L, dir->intensity);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityGetLightRadius(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *point = ent->scene->registry().try_get<PointLight2DComponent>(ent->entity)) {
            lua_pushnumber(L, point->radius);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetLightFalloff(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float falloff = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *point = ent->scene->registry().try_get<PointLight2DComponent>(ent->entity)) {
            point->falloff = std::max(0.01f, falloff);
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entityGetLightFalloff(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *point = ent->scene->registry().try_get<PointLight2DComponent>(ent->entity)) {
            lua_pushnumber(L, point->falloff);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityGetLightCastShadows(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool castShadows = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *point = ent->scene->registry().try_get<PointLight2DComponent>(ent->entity)) {
            castShadows = point->castShadows;
        }
    }
    lua_pushboolean(L, castShadows ? 1 : 0);
    return 1;
}

int entitySetOccluderEnabled(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *occluder = ent->scene->registry().try_get<LightOccluder2DComponent>(ent->entity)) {
            occluder->enabled = enabled;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int entityIsOccluderEnabled(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool enabled = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *occluder = ent->scene->registry().try_get<LightOccluder2DComponent>(ent->entity)) {
            enabled = occluder->enabled;
        }
    }
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int entitySetCameraZoom(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float zoom = static_cast<float>(luaL_checknumber(L, 2));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            cam->zoom = std::max(0.01f, zoom);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetCameraZoom(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            lua_pushnumber(L, cam->zoom);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entitySetCameraIgnoreRotation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool ignore = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            cam->ignoreRotation = ignore;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityIsCameraIgnoreRotation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool ignore = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            ignore = cam->ignoreRotation;
        }
    }
    lua_pushboolean(L, ignore ? 1 : 0);
    return 1;
}

int entitySetCameraPrimary(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool primary = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        auto &registry = ent->scene->registry();
        if (auto *cam = registry.try_get<Camera2DComponent>(ent->entity)) {
            if (primary) {
                auto view = registry.view<Camera2DComponent>();
                for (const entt::entity other : view) {
                    view.get<Camera2DComponent>(other).primary = false;
                }
            }
            cam->primary = primary;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityIsCameraPrimary(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool primary = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            primary = cam->primary;
        }
    }
    lua_pushboolean(L, primary ? 1 : 0);
    return 1;
}

int entitySetCameraFollowTarget(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    shared::EntityId targetId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 2)) {
        const auto *targetNode = checkEntity(L, 2);
        if (targetNode->scene && targetNode->scene->registry().valid(targetNode->entity)) {
            if (const auto *idComp = targetNode->scene->registry().try_get<IdComponent>(targetNode->entity)) {
                targetId = idComp->id;
            }
        }
    }
    const bool snap = lua_toboolean(L, 3) != 0;
    const bool ok = (ent->scene != nullptr) && setCameraFollowTarget(*ent->scene, ent->entity, targetId, snap);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entitySnapCameraToTarget(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool ok = (ent->scene != nullptr) && snapCameraToTarget(*ent->scene, ent->entity);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entitySetCameraSmoothing(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    float speed = 5.0f;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            speed = cam->positionSmoothingSpeed;
        }
    }
    if (!lua_isnoneornil(L, 3)) {
        speed = static_cast<float>(luaL_checknumber(L, 3));
    }
    const bool ok = (ent->scene != nullptr) && setCameraSmoothing(*ent->scene, ent->entity, enabled, speed);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entitySetCameraFollowOffset(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const bool ok = (ent->scene != nullptr) && setCameraFollowOffset(*ent->scene, ent->entity, shared::Vec2{x, y});
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entitySetCameraLimits(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    float left = -10000.0f;
    float right = 10000.0f;
    float bottom = -10000.0f;
    float top = 10000.0f;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *cam = ent->scene->registry().try_get<Camera2DComponent>(ent->entity)) {
            left = cam->limitLeft;
            right = cam->limitRight;
            bottom = cam->limitBottom;
            top = cam->limitTop;
        }
    }
    if (!lua_isnoneornil(L, 3)) {
        left = static_cast<float>(luaL_checknumber(L, 3));
    }
    if (!lua_isnoneornil(L, 4)) {
        right = static_cast<float>(luaL_checknumber(L, 4));
    }
    if (!lua_isnoneornil(L, 5)) {
        bottom = static_cast<float>(luaL_checknumber(L, 5));
    }
    if (!lua_isnoneornil(L, 6)) {
        top = static_cast<float>(luaL_checknumber(L, 6));
    }
    const bool ok = (ent->scene != nullptr) && setCameraLimits(*ent->scene, ent->entity, enabled, left, right, bottom, top);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityAddCameraTrauma(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float amount = static_cast<float>(luaL_checknumber(L, 2));
    const bool ok = (ent->scene != nullptr) && addCameraTrauma(*ent->scene, ent->entity, amount);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityShakeCamera(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float offsetMagnitude = static_cast<float>(luaL_checknumber(L, 2));
    const float duration = static_cast<float>(luaL_checknumber(L, 3));
    const float maxRotation = lua_isnoneornil(L, 4) ? 0.0f : static_cast<float>(luaL_checknumber(L, 4));
    const bool ok = (ent->scene != nullptr) && triggerCameraShake(*ent->scene, ent->entity, offsetMagnitude, duration, maxRotation);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityStopCameraShake(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const bool ok = (ent->scene != nullptr) && stopCameraShake(*ent->scene, ent->entity);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityPlayPropertyAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const char *clipName = luaL_checkstring(L, 2);
    const bool restart = lua_toboolean(L, 3) != 0;
    EngineBridge *bridge = getBridge(L);
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        ok = playPropertyAnimation(*ent->scene, ent->entity, clipName, restart, bridge ? bridge->self : nullptr);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityPausePropertyAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        pausePropertyAnimation(*ent->scene, ent->entity);
    }
    return 0;
}

int entityStopPropertyAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        stopPropertyAnimation(*ent->scene, ent->entity, bridge ? bridge->self : nullptr);
    }
    return 0;
}

int entitySeekPropertyAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const double time = static_cast<double>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        seekPropertyAnimation(*ent->scene, ent->entity, time, bridge ? bridge->self : nullptr);
    }
    return 0;
}

int entityGetPropertyAnimation(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *player = ent->scene->registry().try_get<AnimationPlayerComponent>(ent->entity)) {
            if (!player->currentClip.empty()) {
                lua_pushlstring(L, player->currentClip.data(), player->currentClip.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityIsPropertyAnimationPlaying(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    bool playing = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *player = ent->scene->registry().try_get<AnimationPlayerComponent>(ent->entity)) {
            playing = player->playing;
        }
    }
    lua_pushboolean(L, playing ? 1 : 0);
    return 1;
}

int entitySetPropertyAnimationSpeedScale(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const float scale = static_cast<float>(luaL_checknumber(L, 2));
    bool ok = false;
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (auto *player = ent->scene->registry().try_get<AnimationPlayerComponent>(ent->entity)) {
            player->speedScale = scale;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int entityGetPropertyAnimationSpeedScale(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    if (ent->scene && ent->scene->registry().valid(ent->entity)) {
        if (const auto *player = ent->scene->registry().try_get<AnimationPlayerComponent>(ent->entity)) {
            lua_pushnumber(L, player->speedScale);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int entityGetVelocity(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity);
    if (!id) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const shared::Vec2 vel = (*bridge->physics)->linearVelocity(id->id);
    lua_pushnumber(L, vel.x);
    lua_pushnumber(L, vel.y);
    return 2;
}

int entitySetVelocity(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto vx = static_cast<float>(luaL_checknumber(L, 2));
    const auto vy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 0;
    }
    if (const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
        (*bridge->physics)->setLinearVelocity(id->id, {vx, vy});
    }
    return 0;
}

int entityGetAngularVelocity(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity);
    const float w = id ? (*bridge->physics)->angularVelocity(id->id) : 0.0f;
    lua_pushnumber(L, w);
    return 1;
}

int entitySetAngularVelocity(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto w = static_cast<float>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 0;
    }
    if (const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
        (*bridge->physics)->setAngularVelocity(id->id, w);
    }
    return 0;
}

int entityApplyForce(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto fx = static_cast<float>(luaL_checknumber(L, 2));
    const auto fy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 0;
    }
    if (const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
        (*bridge->physics)->applyForce(id->id, {fx, fy});
    }
    return 0;
}

int entityApplyImpulse(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto ix = static_cast<float>(luaL_checknumber(L, 2));
    const auto iy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 0;
    }
    if (const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
        (*bridge->physics)->applyImpulse(id->id, {ix, iy});
    }
    return 0;
}

int entityApplyTorque(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto torque = static_cast<float>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        return 0;
    }
    if (const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity)) {
        (*bridge->physics)->applyTorque(id->id, torque);
    }
    return 0;
}

int entityMoveAndSlide(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto vx = static_cast<float>(luaL_checknumber(L, 2));
    const auto vy = static_cast<float>(luaL_checknumber(L, 3));
    const auto dt = static_cast<float>(luaL_checknumber(L, 4));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushnil(L);
        return 1;
    }
    auto &registry = ent->scene->registry();
    const auto *id = registry.try_get<IdComponent>(ent->entity);
    if (!id) {
        lua_pushnil(L);
        return 1;
    }
    shared::CharacterBody2DComponent config;
    if (const auto *cb = registry.try_get<CharacterBody2DComponent>(ent->entity)) {
        config.motionMode = cb->motionMode;
        config.upDirection = cb->upDirection;
        config.floorMaxAngle = cb->floorMaxAngle;
        config.floorSnapLength = cb->floorSnapLength;
        config.floorStopOnSlope = cb->floorStopOnSlope;
        config.slideOnCeiling = cb->slideOnCeiling;
        config.wallMinSlideAngle = cb->wallMinSlideAngle;
        config.safeMargin = cb->safeMargin;
        config.collisionLayer = cb->collisionLayer;
        config.collisionMask = cb->collisionMask;
    }
    const CharacterMoveResult2D res = (*bridge->physics)->moveAndSlide(id->id, {vx, vy}, dt, config);
    if (auto *tr = registry.try_get<TransformComponent>(ent->entity)) {
        shared::Vec2 localPos = res.position;
        if (const auto *hierarchy = registry.try_get<HierarchyComponent>(ent->entity); hierarchy != nullptr && hierarchy->parent != shared::kInvalidEntityId) {
            const entt::entity parentEntity = ent->scene->findEntity(hierarchy->parent);
            const auto *parentWorld = parentEntity != entt::null ? registry.try_get<WorldTransformComponent>(parentEntity) : nullptr;
            if (parentWorld != nullptr && std::fabs(glm::determinant(parentWorld->world)) > 1e-6f) {
                const shared::Mat3 parentInv = glm::inverse(parentWorld->world);
                const glm::vec3 p = parentInv * glm::vec3(res.position.x, res.position.y, 1.0f);
                localPos = {p.x, p.y};
            }
        }
        tr->local.position = localPos;
        ent->scene->updateWorldTransforms();
    }
    lua_createtable(L, 0, 10);
    lua_pushnumber(L, res.position.x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, res.position.y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, res.velocity.x);
    lua_setfield(L, -2, "vx");
    lua_pushnumber(L, res.velocity.y);
    lua_setfield(L, -2, "vy");
    lua_pushboolean(L, res.onFloor ? 1 : 0);
    lua_setfield(L, -2, "onFloor");
    lua_pushboolean(L, res.onWall ? 1 : 0);
    lua_setfield(L, -2, "onWall");
    lua_pushboolean(L, res.onCeiling ? 1 : 0);
    lua_setfield(L, -2, "onCeiling");
    lua_pushnumber(L, res.floorNormal.x);
    lua_setfield(L, -2, "floorNormalX");
    lua_pushnumber(L, res.floorNormal.y);
    lua_setfield(L, -2, "floorNormalY");
    lua_pushnumber(L, res.wallNormal.x);
    lua_setfield(L, -2, "wallNormalX");
    lua_pushnumber(L, res.wallNormal.y);
    lua_setfield(L, -2, "wallNormalY");
    return 1;
}

int entityIsGrounded(lua_State *L)
{
    const auto *ent = checkEntity(L, 1);
    const auto distance = static_cast<float>(luaL_optnumber(L, 2, 0.1));
    const auto maxSlopeDegrees = static_cast<float>(luaL_optnumber(L, 3, 60.0));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !ent->scene || !ent->scene->registry().valid(ent->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const auto *id = ent->scene->registry().try_get<IdComponent>(ent->entity);
    const bool grounded = id ? (*bridge->physics)->isGrounded(id->id, distance, maxSlopeDegrees) : false;
    lua_pushboolean(L, grounded ? 1 : 0);
    return 1;
}

} // namespace

const luaL_Reg kEntityMethods[] = {
    {"getId", entityGetId},
    {"getName", entityGetName},
    {"getPosition", entityGetPosition},
    {"getWorldPosition", entityGetWorldPosition},
    {"setPosition", entitySetPosition},
    {"getRotation", entityGetRotation},
    {"setRotation", entitySetRotation},
    {"getScale", entityGetScale},
    {"setScale", entitySetScale},
    {"setColor", entitySetColor},
    {"getColor", entityGetColor},
    {"setVisible", entitySetVisible},
    {"isVisible", entityIsVisible},
    {"setFlipX", entitySetFlipX},
    {"getFlipX", entityGetFlipX},
    {"setFlipY", entitySetFlipY},
    {"getFlipY", entityGetFlipY},
    {"setSpriteSize", entitySetSpriteSize},
    {"getSpriteSize", entityGetSpriteSize},
    {"setSpriteLayer", entitySetSpriteLayer},
    {"getSpriteLayer", entityGetSpriteLayer},
    {"setTexture", entitySetTexture},
    {"getTexture", entityGetTexture},
    {"setTilemapTint", entitySetTilemapTint},
    {"getTilemapTint", entityGetTilemapTint},
    {"setTilemapBaseLayer", entitySetTilemapBaseLayer},
    {"getTilemapBaseLayer", entityGetTilemapBaseLayer},
    {"getShader", entityGetShader},
    {"setShader", entitySetShader},
    {"getShaderParam", entityGetShaderParam},
    {"setShaderParam", entitySetShaderParam},
    {"clearShaderParams", entityClearShaderParams},
    {"setAtlasRegion", entitySetAtlasRegion},
    {"getAtlasRegion", entityGetAtlasRegion},
    {"clearAtlasRegion", entityClearAtlasRegion},
    {"playAnimation", entityPlayAnimation},
    {"stopAnimation", entityStopAnimation},
    {"pauseAnimation", entityPauseAnimation},
    {"setAnimationFrame", entitySetAnimationFrame},
    {"getAnimation", entityGetAnimation},
    {"isAnimationPlaying", entityIsAnimationPlaying},
    {"startParticles", entityStartParticles},
    {"stopParticles", entityStopParticles},
    {"restartParticles", entityRestartParticles},
    {"emitBurst", entityEmitBurst},
    {"clearParticles", entityClearParticles},
    {"isParticlesEmitting", entityIsParticlesEmitting},
    {"getParticleCount", entityGetParticleCount},
    {"setLightEnabled", entitySetLightEnabled},
    {"isLightEnabled", entityIsLightEnabled},
    {"setLightColor", entitySetLightColor},
    {"setLightIntensity", entitySetLightIntensity},
    {"setLightRadius", entitySetLightRadius},
    {"setLightCastShadows", entitySetLightCastShadows},
    {"getLightColor", entityGetLightColor},
    {"getLightIntensity", entityGetLightIntensity},
    {"getLightRadius", entityGetLightRadius},
    {"setLightFalloff", entitySetLightFalloff},
    {"getLightFalloff", entityGetLightFalloff},
    {"getLightCastShadows", entityGetLightCastShadows},
    {"setOccluderEnabled", entitySetOccluderEnabled},
    {"isOccluderEnabled", entityIsOccluderEnabled},
    {"setCameraZoom", entitySetCameraZoom},
    {"getCameraZoom", entityGetCameraZoom},
    {"setCameraIgnoreRotation", entitySetCameraIgnoreRotation},
    {"isCameraIgnoreRotation", entityIsCameraIgnoreRotation},
    {"setCameraPrimary", entitySetCameraPrimary},
    {"isCameraPrimary", entityIsCameraPrimary},
    {"setCameraFollowTarget", entitySetCameraFollowTarget},
    {"snapCameraToTarget", entitySnapCameraToTarget},
    {"setCameraSmoothing", entitySetCameraSmoothing},
    {"setCameraFollowOffset", entitySetCameraFollowOffset},
    {"setCameraLimits", entitySetCameraLimits},
    {"addCameraTrauma", entityAddCameraTrauma},
    {"shakeCamera", entityShakeCamera},
    {"stopCameraShake", entityStopCameraShake},
    {"playPropertyAnimation", entityPlayPropertyAnimation},
    {"pausePropertyAnimation", entityPausePropertyAnimation},
    {"stopPropertyAnimation", entityStopPropertyAnimation},
    {"seekPropertyAnimation", entitySeekPropertyAnimation},
    {"getPropertyAnimation", entityGetPropertyAnimation},
    {"isPropertyAnimationPlaying", entityIsPropertyAnimationPlaying},
    {"setPropertyAnimationSpeedScale", entitySetPropertyAnimationSpeedScale},
    {"getPropertyAnimationSpeedScale", entityGetPropertyAnimationSpeedScale},
    {"getVelocity", entityGetVelocity},
    {"setVelocity", entitySetVelocity},
    {"getAngularVelocity", entityGetAngularVelocity},
    {"setAngularVelocity", entitySetAngularVelocity},
    {"applyForce", entityApplyForce},
    {"applyImpulse", entityApplyImpulse},
    {"applyTorque", entityApplyTorque},
    {"moveAndSlide", entityMoveAndSlide},
    {"isGrounded", entityIsGrounded},
    {"connect", entityConnectSignal},
    {"disconnect", entityDisconnectSignal},
    {"emit", entityEmitSignal},
    {"destroy", entityDestroy},
    {"isValid", entityIsValid},
    {"getParent", entityGetParent},
    {"setParent", entitySetParent},
    {"getChildren", entityGetChildren},
    {"findChild", entityFindChild},
    {"findByPath", entityFindByPath},
    {"isDescendantOf", entityIsDescendantOf},
    {"isEnabled", entityIsEnabled},
    {"setEnabled", entitySetEnabled},
    {"isVisibleInHierarchy", entityIsVisibleInHierarchy},
    {"isEnabledInHierarchy", entityIsEnabledInHierarchy},
    {"addComponent", entityAddComponent},
    {"removeComponent", entityRemoveComponent},
    {"hasComponent", entityHasComponent},
    {nullptr, nullptr},
};

} // namespace kaira::runtime::detail
