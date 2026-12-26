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

/// oldest `.kscene` text format version that can be loaded and migrated
inline constexpr int kMinSceneFormatVersion = 1;
/// current `.kscene` text format version
inline constexpr int kSceneFormatVersion = 4;

/// outcome of loading or saving a `.kscene` file
struct SceneIoResult
{
    bool ok = false;       ///< true on success
    std::string error;     ///< human-readable error message when `ok` is false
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
    if (version < kMinSceneFormatVersion || version > kSceneFormatVersion) {
        return {false,
                "unsupported scene format version " + std::to_string(version)
                    + " (supported: " + std::to_string(kMinSceneFormatVersion)
                    + ".." + std::to_string(kSceneFormatVersion) + ")"};
    }
    outVersion = version;
    return {true, {}, version, false};
}

inline SceneIoResult migrateScene(Scene &scene, int fromVersion)
{
    (void)scene;
    for (int version = fromVersion; version < kSceneFormatVersion; ++version) {
        // v1 -> v2, v2 -> v3, and v3 -> v4 only added optional component lines, so older scenes are already compatible
        if (version == 1 || version == 2 || version == 3) {
            continue;
        }
        return {false,
                "missing scene migration from version " + std::to_string(version)
                    + " to " + std::to_string(version + 1)};
    }
    return {true, {}, fromVersion, fromVersion < kSceneFormatVersion};
}

inline SceneIoResult parseEntityLine(std::istringstream &iss,
                                     std::size_t lineNumber,
                                     Scene &loaded,
                                     Entity *&currentEntity)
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
    if (!(iss >> std::quoted(sprite.texturePath)
          >> sprite.color.x >> sprite.color.y >> sprite.color.z >> sprite.color.w
          >> sprite.size.x >> sprite.size.y
          >> sprite.layer
          >> flipX >> flipY >> visible)) {
        return {false, "invalid sprite on line " + std::to_string(lineNumber)};
    }
    sprite.flipX = intToBool(flipX);
    sprite.flipY = intToBool(flipY);
    sprite.visible = intToBool(visible);
    entity.setComponent(std::move(sprite));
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
    }
    entity.setComponent(camera);
    return {true, {}};
}

inline SceneIoResult parseCollider2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    Collider2DComponent collider;
    std::string shapeName;
    int isTrigger = 0;
    if (!(iss >> shapeName
          >> collider.offset.x >> collider.offset.y
          >> collider.size.x >> collider.size.y
          >> collider.radius
          >> isTrigger)) {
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
    entity.setComponent(collider);
    return {true, {}};
}

inline SceneIoResult parseRigidBody2DLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    RigidBody2DComponent body;
    std::string typeName;
    int fixedRotation = 0;
    if (!(iss >> typeName
          >> body.gravityScale
          >> body.mass
          >> body.linearDamping
          >> body.friction
          >> body.restitution
          >> fixedRotation)) {
        return {false, "invalid rigidbody2d on line " + std::to_string(lineNumber)};
    }
    if (typeName == "static") {
        body.bodyType = RigidBody2DType::Static;
    } else if (typeName == "kinematic") {
        body.bodyType = RigidBody2DType::Kinematic;
    } else if (typeName == "dynamic") {
        body.bodyType = RigidBody2DType::Dynamic;
    } else {
        return {false, "invalid rigidbody2d type on line " + std::to_string(lineNumber)};
    }
    body.fixedRotation = intToBool(fixedRotation);
    entity.setComponent(body);
    return {true, {}};
}

inline SceneIoResult parseAudioSourceLine(std::istringstream &iss, std::size_t lineNumber, Entity &entity)
{
    AudioSourceComponent source;
    int loop = 0;
    int playOnStart = 0;
    if (!(iss >> std::quoted(source.audioPath)
          >> source.volume
          >> source.pitch
          >> loop
          >> playOnStart)) {
        return {false, "invalid audio_source on line " + std::to_string(lineNumber)};
    }
    source.loop = intToBool(loop);
    source.playOnStart = intToBool(playOnStart);
    entity.setComponent(std::move(source));
    return {true, {}};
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

inline SceneIoResult parseSceneLine(const std::string &line,
                                    std::size_t lineNumber,
                                    Scene &loaded,
                                    Entity *&currentEntity)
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

    if (keyword == "entity") {
        return parseEntityLine(iss, lineNumber, loaded, currentEntity);
    }

    if (currentEntity == nullptr) {
        if (keyword == "pos" || keyword == "rot" || keyword == "scale"
            || keyword == "sprite" || keyword == "camera2d" || keyword == "collider2d"
            || keyword == "rigidbody2d" || keyword == "audio_source" || keyword == "script") {
            return {false, keyword + " outside entity block on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }

    if (keyword == "pos") {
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
    } else if (keyword == "camera2d") {
        return parseCamera2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "collider2d") {
        return parseCollider2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "rigidbody2d") {
        return parseRigidBody2DLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "audio_source") {
        return parseAudioSourceLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "script") {
        return parseScriptLine(iss, lineNumber, *currentEntity);
    }

    return {true, {}};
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
        << ' ' << boolToInt(camera.ignoreRotation)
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

inline void writeComponent(std::ostream &out, const RigidBody2DComponent &body)
{
    const char *typeName = "dynamic";
    if (body.bodyType == RigidBody2DType::Static) {
        typeName = "static";
    } else if (body.bodyType == RigidBody2DType::Kinematic) {
        typeName = "kinematic";
    }
    out << "  rigidbody2d"
        << ' ' << typeName
        << ' ' << body.gravityScale
        << ' ' << body.mass
        << ' ' << body.linearDamping
        << ' ' << body.friction
        << ' ' << body.restitution
        << ' ' << boolToInt(body.fixedRotation)
        << '\n';
}

inline void writeComponent(std::ostream &out, const AudioSourceComponent &source)
{
    out << "  audio_source"
        << ' ' << std::quoted(source.audioPath)
        << ' ' << source.volume
        << ' ' << source.pitch
        << ' ' << boolToInt(source.loop)
        << ' ' << boolToInt(source.playOnStart)
        << '\n';
}

inline void writeComponent(std::ostream &out, const ScriptComponent &script)
{
    out << "  script"
        << ' ' << std::quoted(script.scriptPath)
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

    int loadedVersion = 0;
    const SceneIoResult headerResult = detail::parseHeader(in, loadedVersion);
    if (!headerResult.ok) {
        return headerResult;
    }

    Scene loaded;
    Entity *currentEntity = nullptr;
    std::string line;
    std::size_t lineNumber = 1;

    while (std::getline(in, line)) {
        ++lineNumber;
        const SceneIoResult lineResult = detail::parseSceneLine(line, lineNumber, loaded, currentEntity);
        if (!lineResult.ok) {
            return lineResult;
        }
    }

    loaded.syncNextId();

    bool migrated = false;
    if (loadedVersion < kSceneFormatVersion) {
        const SceneIoResult migrationResult = detail::migrateScene(loaded, loadedVersion);
        if (!migrationResult.ok) {
            return migrationResult;
        }
        migrated = true;
    }

    outScene = std::move(loaded);
    return {true, {}, loadedVersion, migrated};
}

} // namespace kaira::shared
