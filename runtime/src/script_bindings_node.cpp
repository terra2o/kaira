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

int nodeGetId(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushinteger(L, 0);
        return 1;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    lua_pushinteger(L, id ? static_cast<lua_Integer>(id->id) : 0);
    return 1;
}

int nodeGetName(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushstring(L, "");
        return 1;
    }
    const auto *name = node->scene->registry().try_get<NameComponent>(node->entity);
    lua_pushstring(L, name ? name->name.c_str() : "");
    return 1;
}

int nodeGetPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    if (!tr) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    lua_pushnumber(L, tr->local.position.x);
    lua_pushnumber(L, tr->local.position.y);
    return 2;
}

int nodeGetWorldPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    if (const auto *world = node->scene->registry().try_get<WorldTransformComponent>(node->entity)) {
        lua_pushnumber(L, world->world[2][0]);
        lua_pushnumber(L, world->world[2][1]);
        return 2;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    lua_pushnumber(L, tr ? tr->local.position.x : 0.0);
    lua_pushnumber(L, tr ? tr->local.position.y : 0.0);
    return 2;
}

void syncNodeBodyTransform(lua_State *L, const NodeUserdata *node)
{
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    if (!id || !(*bridge->physics)->hasBody(id->id)) {
        return;
    }
    node->scene->updateWorldTransforms();
    if (const auto *world = node->scene->registry().try_get<WorldTransformComponent>(node->entity)) {
        const shared::Vec2 worldPos{world->world[2][0], world->world[2][1]};
        const float worldRot = std::atan2(world->world[0][1], world->world[0][0]);
        (*bridge->physics)->setBodyTransform(id->id, worldPos, worldRot);
    } else if (const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
        (*bridge->physics)->setBodyTransform(id->id, tr->local.position, tr->local.rotation);
    }
}

int nodeSetPosition(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.position.x = x;
            tr->local.position.y = y;
            syncNodeBodyTransform(L, node);
        }
    }
    return 0;
}

int nodeGetRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    lua_pushnumber(L, tr ? tr->local.rotation : 0.0);
    return 1;
}

int nodeSetRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto radians = static_cast<float>(luaL_checknumber(L, 2));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.rotation = radians;
            syncNodeBodyTransform(L, node);
        }
    }
    return 0;
}

int nodeGetScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (!node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 1.0);
        lua_pushnumber(L, 1.0);
        return 2;
    }
    const auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity);
    if (!tr) {
        lua_pushnumber(L, 1.0);
        lua_pushnumber(L, 1.0);
        return 2;
    }
    lua_pushnumber(L, tr->local.scale.x);
    lua_pushnumber(L, tr->local.scale.y);
    return 2;
}

int nodeSetScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tr = node->scene->registry().try_get<TransformComponent>(node->entity)) {
            tr->local.scale.x = x;
            tr->local.scale.y = y;
        }
    }
    return 0;
}

int nodeSetColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto r = static_cast<float>(luaL_checknumber(L, 2));
    const auto g = static_cast<float>(luaL_checknumber(L, 3));
    const auto b = static_cast<float>(luaL_checknumber(L, 4));
    const auto a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->color = {r, g, b, a};
        }
    }
    return 0;
}

int nodeGetColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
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

int nodeSetVisible(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool visible = lua_toboolean(L, 2) != 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *sprite = registry.try_get<SpriteComponent>(node->entity)) {
            sprite->visible = visible;
        }
        if (auto *tilemap = registry.try_get<TilemapComponent>(node->entity)) {
            tilemap->visible = visible;
        }
    }
    return 0;
}

int nodeIsVisible(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool visible = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *sprite = registry.try_get<SpriteComponent>(node->entity)) {
            visible = sprite->visible;
        } else if (const auto *tilemap = registry.try_get<TilemapComponent>(node->entity)) {
            visible = tilemap->visible;
        }
    }
    lua_pushboolean(L, visible ? 1 : 0);
    return 1;
}

int nodeSetFlipX(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool flipX = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->flipX = flipX;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetFlipX(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool flipX = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            flipX = sprite->flipX;
        }
    }
    lua_pushboolean(L, flipX ? 1 : 0);
    return 1;
}

int nodeSetFlipY(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool flipY = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->flipY = flipY;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetFlipY(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool flipY = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            flipY = sprite->flipY;
        }
    }
    lua_pushboolean(L, flipY ? 1 : 0);
    return 1;
}

int nodeSetSpriteSize(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto w = static_cast<float>(luaL_checknumber(L, 2));
    const auto h = static_cast<float>(luaL_checknumber(L, 3));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->size = {w, h};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetSpriteSize(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            lua_pushnumber(L, sprite->size.x);
            lua_pushnumber(L, sprite->size.y);
            return 2;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetSpriteLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const int layer = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->layer = layer;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetSpriteLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            lua_pushinteger(L, sprite->layer);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetTexture(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    std::string texturePath;
    if (!lua_isnoneornil(L, 2)) {
        texturePath = luaL_checkstring(L, 2);
    }
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->texturePath = std::move(texturePath);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetTexture(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            if (!sprite->texturePath.empty()) {
                lua_pushlstring(L, sprite->texturePath.data(), sprite->texturePath.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetTilemapTint(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto r = static_cast<float>(luaL_checknumber(L, 2));
    const auto g = static_cast<float>(luaL_checknumber(L, 3));
    const auto b = static_cast<float>(luaL_checknumber(L, 4));
    const auto a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            tilemap->tint = {r, g, b, a};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetTilemapTint(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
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

int nodeSetTilemapBaseLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const int baseLayer = static_cast<int>(luaL_checkinteger(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            tilemap->baseLayer = baseLayer;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetTilemapBaseLayer(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *tilemap = node->scene->registry().try_get<TilemapComponent>(node->entity)) {
            lua_pushinteger(L, tilemap->baseLayer);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetShader(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            if (!sprite->shaderPath.empty()) {
                lua_pushlstring(L, sprite->shaderPath.data(), sprite->shaderPath.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetShader(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    std::string shaderPath;
    if (!lua_isnoneornil(L, 2)) {
        shaderPath = luaL_checkstring(L, 2);
    }
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->shaderPath = std::move(shaderPath);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetShaderParam(lua_State *L)
{
    const auto *node = checkNode(L, 1);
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
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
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

int nodeGetShaderParam(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *name = luaL_checkstring(L, 2);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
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

int nodeClearShaderParams(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->shaderParams.clear();
        }
    }
    return 0;
}

int nodeSetAtlasRegion(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto x = static_cast<float>(luaL_checknumber(L, 2));
    const auto y = static_cast<float>(luaL_checknumber(L, 3));
    const auto width = static_cast<float>(luaL_checknumber(L, 4));
    const auto height = static_cast<float>(luaL_checknumber(L, 5));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->useAtlas = true;
            sprite->atlasRegion = {x, y, width, height};
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetAtlasRegion(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity); sprite != nullptr && sprite->useAtlas) {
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

int nodeClearAtlasRegion(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *sprite = node->scene->registry().try_get<SpriteComponent>(node->entity)) {
            sprite->useAtlas = false;
        }
    }
    return 0;
}

int nodePlayAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *clipName = luaL_checkstring(L, 2);
    const bool restart = lua_toboolean(L, 3) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = playSpriteAnimation(*node->scene, node->entity, clipName, restart);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeStopAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        stopSpriteAnimation(*node->scene, node->entity);
    }
    return 0;
}

int nodePauseAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        pauseSpriteAnimation(*node->scene, node->entity);
    }
    return 0;
}

int nodeSetAnimationFrame(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto frame = static_cast<int>(luaL_checkinteger(L, 2));
    if (node->scene && node->scene->registry().valid(node->entity)) {
        setSpriteAnimationFrame(*node->scene, node->entity, frame);
    }
    return 0;
}

int nodeGetAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *anim = node->scene->registry().try_get<AnimatedSprite2DComponent>(node->entity)) {
            if (!anim->currentClip.empty()) {
                lua_pushlstring(L, anim->currentClip.data(), anim->currentClip.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeIsAnimationPlaying(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool playing = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *anim = node->scene->registry().try_get<AnimatedSprite2DComponent>(node->entity)) {
            playing = anim->playing;
        }
    }
    lua_pushboolean(L, playing ? 1 : 0);
    return 1;
}

int nodeStartParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = startParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeStopParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = stopParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeRestartParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = restartParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeEmitBurst(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const int count = lua_isnoneornil(L, 2) ? -1 : static_cast<int>(luaL_checkinteger(L, 2));
    int spawned = 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        spawned = emitParticleBurst(*node->scene, node->entity, count);
    }
    lua_pushinteger(L, spawned);
    return 1;
}

int nodeClearParticles(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = clearParticleEmitter(*node->scene, node->entity);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeIsParticlesEmitting(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool emitting = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *emitter = node->scene->registry().try_get<ParticleEmitter2DComponent>(node->entity)) {
            emitting = emitter->emitting;
        }
    }
    lua_pushboolean(L, emitting ? 1 : 0);
    return 1;
}

int nodeGetParticleCount(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    lua_Integer count = 0;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *emitter = node->scene->registry().try_get<ParticleEmitter2DComponent>(node->entity)) {
            count = static_cast<lua_Integer>(emitter->particles.size());
        }
    }
    lua_pushinteger(L, count);
    return 1;
}

int nodeSetLightEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            point->enabled = enabled;
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            dir->enabled = enabled;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeIsLightEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool enabled = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            enabled = point->enabled;
        } else if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            enabled = dir->enabled;
        }
    }
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int nodeSetLightColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float r = static_cast<float>(luaL_checknumber(L, 2));
    const float g = static_cast<float>(luaL_checknumber(L, 3));
    const float b = static_cast<float>(luaL_checknumber(L, 4));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            point->color = {r, g, b, point->color.w};
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            dir->color = {r, g, b, dir->color.w};
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeSetLightIntensity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float intensity = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            point->intensity = intensity;
            updated = true;
        }
        if (auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            dir->intensity = intensity;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeSetLightRadius(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float radius = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            point->radius = radius;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeSetLightCastShadows(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool castShadows = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            point->castShadows = castShadows;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeGetLightColor(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->color.x);
            lua_pushnumber(L, point->color.y);
            lua_pushnumber(L, point->color.z);
            return 3;
        }
        if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            lua_pushnumber(L, dir->color.x);
            lua_pushnumber(L, dir->color.y);
            lua_pushnumber(L, dir->color.z);
            return 3;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetLightIntensity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        const auto &registry = node->scene->registry();
        if (const auto *point = registry.try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->intensity);
            return 1;
        }
        if (const auto *dir = registry.try_get<DirectionalLight2DComponent>(node->entity)) {
            lua_pushnumber(L, dir->intensity);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetLightRadius(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->radius);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetLightFalloff(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float falloff = static_cast<float>(luaL_checknumber(L, 2));
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            point->falloff = std::max(0.01f, falloff);
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeGetLightFalloff(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            lua_pushnumber(L, point->falloff);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetLightCastShadows(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool castShadows = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *point = node->scene->registry().try_get<PointLight2DComponent>(node->entity)) {
            castShadows = point->castShadows;
        }
    }
    lua_pushboolean(L, castShadows ? 1 : 0);
    return 1;
}

int nodeSetOccluderEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    bool updated = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *occluder = node->scene->registry().try_get<LightOccluder2DComponent>(node->entity)) {
            occluder->enabled = enabled;
            updated = true;
        }
    }
    lua_pushboolean(L, updated ? 1 : 0);
    return 1;
}

int nodeIsOccluderEnabled(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool enabled = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *occluder = node->scene->registry().try_get<LightOccluder2DComponent>(node->entity)) {
            enabled = occluder->enabled;
        }
    }
    lua_pushboolean(L, enabled ? 1 : 0);
    return 1;
}

int nodeSetCameraZoom(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float zoom = static_cast<float>(luaL_checknumber(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            cam->zoom = std::max(0.01f, zoom);
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetCameraZoom(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            lua_pushnumber(L, cam->zoom);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeSetCameraIgnoreRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool ignore = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            cam->ignoreRotation = ignore;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeIsCameraIgnoreRotation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool ignore = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            ignore = cam->ignoreRotation;
        }
    }
    lua_pushboolean(L, ignore ? 1 : 0);
    return 1;
}

int nodeSetCameraPrimary(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool primary = lua_toboolean(L, 2) != 0;
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        auto &registry = node->scene->registry();
        if (auto *cam = registry.try_get<Camera2DComponent>(node->entity)) {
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

int nodeIsCameraPrimary(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool primary = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            primary = cam->primary;
        }
    }
    lua_pushboolean(L, primary ? 1 : 0);
    return 1;
}

int nodeSetCameraFollowTarget(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    shared::EntityId targetId = shared::kInvalidEntityId;
    if (!lua_isnoneornil(L, 2)) {
        const auto *targetNode = checkNode(L, 2);
        if (targetNode->scene && targetNode->scene->registry().valid(targetNode->entity)) {
            if (const auto *idComp = targetNode->scene->registry().try_get<IdComponent>(targetNode->entity)) {
                targetId = idComp->id;
            }
        }
    }
    const bool snap = lua_toboolean(L, 3) != 0;
    const bool ok = (node->scene != nullptr) && setCameraFollowTarget(*node->scene, node->entity, targetId, snap);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSnapCameraToTarget(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool ok = (node->scene != nullptr) && snapCameraToTarget(*node->scene, node->entity);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetCameraSmoothing(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    float speed = 5.0f;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
            speed = cam->positionSmoothingSpeed;
        }
    }
    if (!lua_isnoneornil(L, 3)) {
        speed = static_cast<float>(luaL_checknumber(L, 3));
    }
    const bool ok = (node->scene != nullptr) && setCameraSmoothing(*node->scene, node->entity, enabled, speed);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetCameraFollowOffset(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const bool ok = (node->scene != nullptr) && setCameraFollowOffset(*node->scene, node->entity, shared::Vec2{x, y});
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeSetCameraLimits(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool enabled = lua_toboolean(L, 2) != 0;
    float left = -10000.0f;
    float right = 10000.0f;
    float bottom = -10000.0f;
    float top = 10000.0f;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *cam = node->scene->registry().try_get<Camera2DComponent>(node->entity)) {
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
    const bool ok = (node->scene != nullptr) && setCameraLimits(*node->scene, node->entity, enabled, left, right, bottom, top);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeAddCameraTrauma(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float amount = static_cast<float>(luaL_checknumber(L, 2));
    const bool ok = (node->scene != nullptr) && addCameraTrauma(*node->scene, node->entity, amount);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeShakeCamera(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float offsetMagnitude = static_cast<float>(luaL_checknumber(L, 2));
    const float duration = static_cast<float>(luaL_checknumber(L, 3));
    const float maxRotation = lua_isnoneornil(L, 4) ? 0.0f : static_cast<float>(luaL_checknumber(L, 4));
    const bool ok = (node->scene != nullptr) && triggerCameraShake(*node->scene, node->entity, offsetMagnitude, duration, maxRotation);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeStopCameraShake(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const bool ok = (node->scene != nullptr) && stopCameraShake(*node->scene, node->entity);
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodePlayPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const char *clipName = luaL_checkstring(L, 2);
    const bool restart = lua_toboolean(L, 3) != 0;
    EngineBridge *bridge = getBridge(L);
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        ok = playPropertyAnimation(*node->scene, node->entity, clipName, restart, bridge ? bridge->self : nullptr);
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodePausePropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        pausePropertyAnimation(*node->scene, node->entity);
    }
    return 0;
}

int nodeStopPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        stopPropertyAnimation(*node->scene, node->entity, bridge ? bridge->self : nullptr);
    }
    return 0;
}

int nodeSeekPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const double time = static_cast<double>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        seekPropertyAnimation(*node->scene, node->entity, time, bridge ? bridge->self : nullptr);
    }
    return 0;
}

int nodeGetPropertyAnimation(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            if (!player->currentClip.empty()) {
                lua_pushlstring(L, player->currentClip.data(), player->currentClip.size());
                return 1;
            }
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeIsPropertyAnimationPlaying(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    bool playing = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            playing = player->playing;
        }
    }
    lua_pushboolean(L, playing ? 1 : 0);
    return 1;
}

int nodeSetPropertyAnimationSpeedScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const float scale = static_cast<float>(luaL_checknumber(L, 2));
    bool ok = false;
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            player->speedScale = scale;
            ok = true;
        }
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int nodeGetPropertyAnimationSpeedScale(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    if (node->scene && node->scene->registry().valid(node->entity)) {
        if (const auto *player = node->scene->registry().try_get<AnimationPlayerComponent>(node->entity)) {
            lua_pushnumber(L, player->speedScale);
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int nodeGetVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 2;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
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

int nodeSetVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto vx = static_cast<float>(luaL_checknumber(L, 2));
    const auto vy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->setLinearVelocity(id->id, {vx, vy});
    }
    return 0;
}

int nodeGetAngularVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnumber(L, 0.0);
        return 1;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    const float w = id ? (*bridge->physics)->angularVelocity(id->id) : 0.0f;
    lua_pushnumber(L, w);
    return 1;
}

int nodeSetAngularVelocity(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto w = static_cast<float>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->setAngularVelocity(id->id, w);
    }
    return 0;
}

int nodeApplyForce(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto fx = static_cast<float>(luaL_checknumber(L, 2));
    const auto fy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->applyForce(id->id, {fx, fy});
    }
    return 0;
}

int nodeApplyImpulse(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto ix = static_cast<float>(luaL_checknumber(L, 2));
    const auto iy = static_cast<float>(luaL_checknumber(L, 3));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->applyImpulse(id->id, {ix, iy});
    }
    return 0;
}

int nodeApplyTorque(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto torque = static_cast<float>(luaL_checknumber(L, 2));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        return 0;
    }
    if (const auto *id = node->scene->registry().try_get<IdComponent>(node->entity)) {
        (*bridge->physics)->applyTorque(id->id, torque);
    }
    return 0;
}

int nodeMoveAndSlide(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto vx = static_cast<float>(luaL_checknumber(L, 2));
    const auto vy = static_cast<float>(luaL_checknumber(L, 3));
    const auto dt = static_cast<float>(luaL_checknumber(L, 4));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushnil(L);
        return 1;
    }
    auto &registry = node->scene->registry();
    const auto *id = registry.try_get<IdComponent>(node->entity);
    if (!id) {
        lua_pushnil(L);
        return 1;
    }
    shared::CharacterBody2DComponent config;
    if (const auto *cb = registry.try_get<CharacterBody2DComponent>(node->entity)) {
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
    if (auto *tr = registry.try_get<TransformComponent>(node->entity)) {
        shared::Vec2 localPos = res.position;
        if (const auto *hierarchy = registry.try_get<HierarchyComponent>(node->entity); hierarchy != nullptr && hierarchy->parent != shared::kInvalidEntityId) {
            const entt::entity parentEntity = node->scene->findEntity(hierarchy->parent);
            const auto *parentWorld = parentEntity != entt::null ? registry.try_get<WorldTransformComponent>(parentEntity) : nullptr;
            if (parentWorld != nullptr && std::fabs(glm::determinant(parentWorld->world)) > 1e-6f) {
                const shared::Mat3 parentInv = glm::inverse(parentWorld->world);
                const glm::vec3 p = parentInv * glm::vec3(res.position.x, res.position.y, 1.0f);
                localPos = {p.x, p.y};
            }
        }
        tr->local.position = localPos;
        node->scene->updateWorldTransforms();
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

int nodeIsGrounded(lua_State *L)
{
    const auto *node = checkNode(L, 1);
    const auto distance = static_cast<float>(luaL_optnumber(L, 2, 0.1));
    const auto maxSlopeDegrees = static_cast<float>(luaL_optnumber(L, 3, 60.0));
    EngineBridge *bridge = getBridge(L);
    if (!bridge || !bridge->physics || !*bridge->physics || !node->scene || !node->scene->registry().valid(node->entity)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const auto *id = node->scene->registry().try_get<IdComponent>(node->entity);
    const bool grounded = id ? (*bridge->physics)->isGrounded(id->id, distance, maxSlopeDegrees) : false;
    lua_pushboolean(L, grounded ? 1 : 0);
    return 1;
}

} // namespace

const luaL_Reg kNodeMethods[] = {
    {"getId", nodeGetId},
    {"getName", nodeGetName},
    {"getPosition", nodeGetPosition},
    {"getWorldPosition", nodeGetWorldPosition},
    {"setPosition", nodeSetPosition},
    {"getRotation", nodeGetRotation},
    {"setRotation", nodeSetRotation},
    {"getScale", nodeGetScale},
    {"setScale", nodeSetScale},
    {"setColor", nodeSetColor},
    {"getColor", nodeGetColor},
    {"setVisible", nodeSetVisible},
    {"isVisible", nodeIsVisible},
    {"setFlipX", nodeSetFlipX},
    {"getFlipX", nodeGetFlipX},
    {"setFlipY", nodeSetFlipY},
    {"getFlipY", nodeGetFlipY},
    {"setSpriteSize", nodeSetSpriteSize},
    {"getSpriteSize", nodeGetSpriteSize},
    {"setSpriteLayer", nodeSetSpriteLayer},
    {"getSpriteLayer", nodeGetSpriteLayer},
    {"setTexture", nodeSetTexture},
    {"getTexture", nodeGetTexture},
    {"setTilemapTint", nodeSetTilemapTint},
    {"getTilemapTint", nodeGetTilemapTint},
    {"setTilemapBaseLayer", nodeSetTilemapBaseLayer},
    {"getTilemapBaseLayer", nodeGetTilemapBaseLayer},
    {"getShader", nodeGetShader},
    {"setShader", nodeSetShader},
    {"getShaderParam", nodeGetShaderParam},
    {"setShaderParam", nodeSetShaderParam},
    {"clearShaderParams", nodeClearShaderParams},
    {"setAtlasRegion", nodeSetAtlasRegion},
    {"getAtlasRegion", nodeGetAtlasRegion},
    {"clearAtlasRegion", nodeClearAtlasRegion},
    {"playAnimation", nodePlayAnimation},
    {"stopAnimation", nodeStopAnimation},
    {"pauseAnimation", nodePauseAnimation},
    {"setAnimationFrame", nodeSetAnimationFrame},
    {"getAnimation", nodeGetAnimation},
    {"isAnimationPlaying", nodeIsAnimationPlaying},
    {"startParticles", nodeStartParticles},
    {"stopParticles", nodeStopParticles},
    {"restartParticles", nodeRestartParticles},
    {"emitBurst", nodeEmitBurst},
    {"clearParticles", nodeClearParticles},
    {"isParticlesEmitting", nodeIsParticlesEmitting},
    {"getParticleCount", nodeGetParticleCount},
    {"setLightEnabled", nodeSetLightEnabled},
    {"isLightEnabled", nodeIsLightEnabled},
    {"setLightColor", nodeSetLightColor},
    {"setLightIntensity", nodeSetLightIntensity},
    {"setLightRadius", nodeSetLightRadius},
    {"setLightCastShadows", nodeSetLightCastShadows},
    {"getLightColor", nodeGetLightColor},
    {"getLightIntensity", nodeGetLightIntensity},
    {"getLightRadius", nodeGetLightRadius},
    {"setLightFalloff", nodeSetLightFalloff},
    {"getLightFalloff", nodeGetLightFalloff},
    {"getLightCastShadows", nodeGetLightCastShadows},
    {"setOccluderEnabled", nodeSetOccluderEnabled},
    {"isOccluderEnabled", nodeIsOccluderEnabled},
    {"setCameraZoom", nodeSetCameraZoom},
    {"getCameraZoom", nodeGetCameraZoom},
    {"setCameraIgnoreRotation", nodeSetCameraIgnoreRotation},
    {"isCameraIgnoreRotation", nodeIsCameraIgnoreRotation},
    {"setCameraPrimary", nodeSetCameraPrimary},
    {"isCameraPrimary", nodeIsCameraPrimary},
    {"setCameraFollowTarget", nodeSetCameraFollowTarget},
    {"snapCameraToTarget", nodeSnapCameraToTarget},
    {"setCameraSmoothing", nodeSetCameraSmoothing},
    {"setCameraFollowOffset", nodeSetCameraFollowOffset},
    {"setCameraLimits", nodeSetCameraLimits},
    {"addCameraTrauma", nodeAddCameraTrauma},
    {"shakeCamera", nodeShakeCamera},
    {"stopCameraShake", nodeStopCameraShake},
    {"playPropertyAnimation", nodePlayPropertyAnimation},
    {"pausePropertyAnimation", nodePausePropertyAnimation},
    {"stopPropertyAnimation", nodeStopPropertyAnimation},
    {"seekPropertyAnimation", nodeSeekPropertyAnimation},
    {"getPropertyAnimation", nodeGetPropertyAnimation},
    {"isPropertyAnimationPlaying", nodeIsPropertyAnimationPlaying},
    {"setPropertyAnimationSpeedScale", nodeSetPropertyAnimationSpeedScale},
    {"getPropertyAnimationSpeedScale", nodeGetPropertyAnimationSpeedScale},
    {"getVelocity", nodeGetVelocity},
    {"setVelocity", nodeSetVelocity},
    {"getAngularVelocity", nodeGetAngularVelocity},
    {"setAngularVelocity", nodeSetAngularVelocity},
    {"applyForce", nodeApplyForce},
    {"applyImpulse", nodeApplyImpulse},
    {"applyTorque", nodeApplyTorque},
    {"moveAndSlide", nodeMoveAndSlide},
    {"isGrounded", nodeIsGrounded},
    {"connect", nodeConnectSignal},
    {"disconnect", nodeDisconnectSignal},
    {"emit", nodeEmitSignal},
    {"destroy", nodeDestroy},
    {"isValid", nodeIsValid},
    {"getParent", nodeGetParent},
    {"addComponent", nodeAddComponent},
    {"removeComponent", nodeRemoveComponent},
    {"hasComponent", nodeHasComponent},
    {nullptr, nullptr},
};

} // namespace kaira::runtime::detail
