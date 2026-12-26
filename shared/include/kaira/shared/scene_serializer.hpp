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
#include <variant>

namespace kaira::shared
{

namespace detail
{

inline int boolToInt(bool value)
{
    return value ? 1 : 0;
}

inline void writeComponent(std::ostream &out, const SpriteComponent &sprite)
{
    out << "  sprite"
        << ' ' << std::quoted(sprite.texturePath)
        << ' ' << sprite.color.x << ' ' << sprite.color.y << ' ' << sprite.color.z << ' ' << sprite.color.w
        << ' ' << sprite.size.x << ' ' << sprite.size.y
        << ' ' << sprite.layer
        << ' ' << boolToInt(sprite.flipX)
        << ' ' << boolToInt(sprite.flipY)
        << ' ' << boolToInt(sprite.visible)
        << '\n';
}

inline void writeComponent(std::ostream &out, const Camera2DComponent &camera)
{
    out << "  camera2d"
        << ' ' << camera.zoom
        << ' ' << camera.nearPlane
        << ' ' << camera.farPlane
        << ' ' << boolToInt(camera.primary)
        << '\n';
}

inline void writeComponent(std::ostream &out, const Collider2DComponent &collider)
{
    const char *shapeName = (collider.shape == Collider2DShape::Circle) ? "circle" : "box";
    out << "  collider2d"
        << ' ' << shapeName
        << ' ' << collider.offset.x << ' ' << collider.offset.y
        << ' ' << collider.size.x << ' ' << collider.size.y
        << ' ' << collider.radius
        << ' ' << boolToInt(collider.isTrigger)
        << '\n';
}

inline void writeEntity(std::ostream &out, const Entity &entity)
{
    out << "entity " << entity.id << ' ' << entity.parent << ' ' << std::quoted(entity.name) << '\n';
    out << "  pos " << entity.transform.position.x << ' ' << entity.transform.position.y << '\n';
    out << "  rot " << entity.transform.rotation << '\n';
    out << "  scale " << entity.transform.scale.x << ' ' << entity.transform.scale.y << '\n';

    for (const auto &comp : entity.components) {
        std::visit([&out](const auto &c) { writeComponent(out, c); }, comp);
    }
}

} // namespace detail

/// current `.kscene` text format version
inline constexpr int kSceneFormatVersion = 2;

/// outcome of loading or saving a `.kscene` file
struct SceneIoResult
{
    bool ok = false;   ///< true on success
    std::string error; ///< human-readable error message when `ok` is false
};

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

    for (const auto &entity : scene.entities) {
        detail::writeEntity(out, entity);
    }

    if (!out.good()) {
        return {false, "write error while saving scene"};
    }

    return {true, {}};
}

/// reads and validates a `.kscene` file from `path` into `outScene`
inline SceneIoResult loadScene(const std::string &path, Scene &outScene)
{
    std::ifstream in(path);
    if (!in.is_open()) {
        return {false, "failed to open file for reading"};
    }

    in.imbue(std::locale::classic());

    std::string line;
    if (!std::getline(in, line)) {
        return {false, "scene file is empty"};
    }

    int version = 0;
    {
        std::istringstream header(line);
        header.imbue(std::locale::classic());
        std::string magic;
        if (!(header >> magic >> version) || magic != "kaira_scene") {
            return {false, "invalid scene file header"};
        }
        if (version < 1 || version > kSceneFormatVersion) {
            return {false, "unsupported scene format version"};
        }
    }

    Scene loaded;
    Entity *currentEntity = nullptr;
    std::size_t lineNumber = 1;

    while (std::getline(in, line)) {
        ++lineNumber;
        std::istringstream iss(line);
        iss.imbue(std::locale::classic());

        std::string keyword;
        if (!(iss >> keyword)) {
            continue;
        }

        if (keyword == "name") {
            if (!(iss >> std::quoted(loaded.name))) {
                return {false, "invalid scene name on line " + std::to_string(lineNumber)};
            }
        } else if (keyword == "entity") {
            Entity entity;
            if (!(iss >> entity.id >> entity.parent >> std::quoted(entity.name))) {
                return {false, "invalid entity declaration on line " + std::to_string(lineNumber)};
            }
            if (entity.id == kInvalidEntityId) {
                return {false, "invalid entity id on line " + std::to_string(lineNumber)};
            }
            loaded.entities.push_back(std::move(entity));
            currentEntity = &loaded.entities.back();
        } else if (keyword == "pos") {
            if (currentEntity == nullptr) {
                return {false, "pos outside entity block on line " + std::to_string(lineNumber)};
            }
            auto &p = currentEntity->transform.position;
            if (!(iss >> p.x >> p.y)) {
                return {false, "invalid pos on line " + std::to_string(lineNumber)};
            }
        } else if (keyword == "rot") {
            if (currentEntity == nullptr) {
                return {false, "rot outside entity block on line " + std::to_string(lineNumber)};
            }
            if (!(iss >> currentEntity->transform.rotation)) {
                return {false, "invalid rot on line " + std::to_string(lineNumber)};
            }
        } else if (keyword == "scale") {
            if (currentEntity == nullptr) {
                return {false, "scale outside entity block on line " + std::to_string(lineNumber)};
            }
            auto &s = currentEntity->transform.scale;
            if (!(iss >> s.x >> s.y)) {
                return {false, "invalid scale on line " + std::to_string(lineNumber)};
            }
        } else if (keyword == "sprite") {
            if (currentEntity == nullptr) {
                return {false, "sprite outside entity block on line " + std::to_string(lineNumber)};
            }
            SpriteComponent sprite;
            int flipX = 0;
            int flipY = 0;
            int visible = 1;
            if (!(iss >> std::quoted(sprite.texturePath) >> sprite.color.x >> sprite.color.y >> sprite.color.z >>
                  sprite.color.w >> sprite.size.x >> sprite.size.y >> sprite.layer >> flipX >> flipY >> visible)) {
                return {false, "invalid sprite on line " + std::to_string(lineNumber)};
            }
            sprite.flipX = (flipX != 0);
            sprite.flipY = (flipY != 0);
            sprite.visible = (visible != 0);
            currentEntity->setComponent(std::move(sprite));
        } else if (keyword == "camera2d") {
            if (currentEntity == nullptr) {
                return {false, "camera2d outside entity block on line " + std::to_string(lineNumber)};
            }
            Camera2DComponent camera;
            int primary = 0;
            if (!(iss >> camera.zoom >> camera.nearPlane >> camera.farPlane >> primary)) {
                return {false, "invalid camera2d on line " + std::to_string(lineNumber)};
            }
            camera.primary = (primary != 0);
            currentEntity->setComponent(camera);
        } else if (keyword == "collider2d") {
            if (currentEntity == nullptr) {
                return {false, "collider2d outside entity block on line " + std::to_string(lineNumber)};
            }
            Collider2DComponent collider;
            std::string shapeName;
            int isTrigger = 0;
            if (!(iss >> shapeName >> collider.offset.x >> collider.offset.y >> collider.size.x >> collider.size.y >>
                  collider.radius >> isTrigger)) {
                return {false, "invalid collider2d on line " + std::to_string(lineNumber)};
            }
            if (shapeName == "circle") {
                collider.shape = Collider2DShape::Circle;
            } else if (shapeName == "box") {
                collider.shape = Collider2DShape::Box;
            } else {
                return {false, "invalid collider2d shape on line " + std::to_string(lineNumber)};
            }
            collider.isTrigger = (isTrigger != 0);
            currentEntity->setComponent(collider);
        }
    }

    loaded.syncNextId();
    outScene = std::move(loaded);
    return {true, {}};
}

} // namespace kaira::shared
