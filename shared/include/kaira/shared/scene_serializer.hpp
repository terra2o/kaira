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

namespace kaira::shared
{

/// current `.kscene` text format version
inline constexpr int kSceneFormatVersion = 1;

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
        out << "entity " << entity.id << ' ' << entity.parent << ' ' << std::quoted(entity.name) << '\n';
        out << "  pos " << entity.transform.position.x << ' ' << entity.transform.position.y << '\n';
        out << "  rot " << entity.transform.rotation << '\n';
        out << "  scale " << entity.transform.scale.x << ' ' << entity.transform.scale.y << '\n';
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

    {
        std::istringstream header(line);
        header.imbue(std::locale::classic());
        std::string magic;
        int version = 0;
        if (!(header >> magic >> version) || magic != "kaira_scene") {
            return {false, "invalid scene file header"};
        }
        if (version != kSceneFormatVersion) {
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
        }
    }

    loaded.syncNextId();
    outScene = std::move(loaded);
    return {true, {}};
}

} // namespace kaira::shared
