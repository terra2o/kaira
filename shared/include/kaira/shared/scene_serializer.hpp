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

/// current `.kscene` text format version
inline constexpr int kSceneFormatVersion = 6;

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
    if (version != kSceneFormatVersion && version != 5) {
        return {false,
                "unsupported scene format version " + std::to_string(version)
                    + " (expected: " + std::to_string(kSceneFormatVersion) + ")"};
    }
    outVersion = version;
    return {true, {}, version, false};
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
    int hasDebugColor = 0;
    if (iss >> hasDebugColor
        >> collider.debugColor.r
        >> collider.debugColor.g
        >> collider.debugColor.b
        >> collider.debugColor.a) {
        collider.hasDebugColor = intToBool(hasDebugColor);
    }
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

inline SceneIoResult parseOverrideValue(std::istringstream &iss,
                                        const std::string &typeTag,
                                        std::size_t lineNumber,
                                        const char *contextLabel,
                                        OverrideValue &outValue)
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
    return {false,
            std::string("unknown ") + contextLabel + " value type '" + typeTag + "' on line "
                + std::to_string(lineNumber)};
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

inline SceneIoResult parseTargetPath(const std::string &token,
                                     std::size_t lineNumber,
                                     std::vector<std::uint64_t> &outPath)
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
    if (!(iss >> std::quoted(tilemap.mapPath)
          >> tilemap.pixelsPerUnit
          >> tilemap.baseLayer
          >> collisionFlag
          >> visibleFlag
          >> tilemap.tint.x >> tilemap.tint.y >> tilemap.tint.z >> tilemap.tint.w)) {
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
            || keyword == "rigidbody2d" || keyword == "audio_source" || keyword == "script"
            || keyword == "script_prop" || keyword == "scene_instance" || keyword == "override"
            || keyword == "tilemap") {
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
    } else if (keyword == "script_prop") {
        return parseScriptPropLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "scene_instance") {
        return parseSceneInstanceLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "override") {
        return parseOverrideLine(iss, lineNumber, *currentEntity);
    } else if (keyword == "tilemap") {
        return parseTilemapLine(iss, lineNumber, *currentEntity);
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
        << ' ' << boolToInt(collider.hasDebugColor)
        << ' ' << collider.debugColor.r << ' ' << collider.debugColor.g
        << ' ' << collider.debugColor.b << ' ' << collider.debugColor.a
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

inline void writeComponent(std::ostream &out, const ScriptComponent &script)
{
    out << "  script"
        << ' ' << std::quoted(script.scriptPath)
        << '\n';
    for (const auto &prop : script.properties) {
        out << "  script_prop " << std::quoted(prop.name) << ' ';
        writeOverrideValue(out, prop.value);
        out << '\n';
    }
}

inline void writeComponent(std::ostream &out, const SceneInstanceComponent &instance)
{
    out << "  scene_instance " << std::quoted(instance.scenePath) << '\n';
    for (const auto &entityOverride : instance.overrides) {
        for (const auto &prop : entityOverride.properties) {
            out << "  override ";
            for (std::size_t i = 0; i < entityOverride.targetPath.size(); ++i) {
                if (i > 0) {
                    out << '/';
                }
                out << entityOverride.targetPath[i];
            }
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
    out << "  tilemap"
        << ' ' << std::quoted(tilemap.mapPath)
        << ' ' << tilemap.pixelsPerUnit
        << ' ' << tilemap.baseLayer
        << ' ' << boolToInt(tilemap.generateCollision)
        << ' ' << boolToInt(tilemap.visible)
        << ' ' << tilemap.tint.x << ' ' << tilemap.tint.y << ' ' << tilemap.tint.z << ' ' << tilemap.tint.w
        << ' ' << filterName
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

    const bool migrated = (loadedVersion < kSceneFormatVersion);

    outScene = std::move(loaded);
    return {true, {}, loadedVersion, migrated};
}

} // namespace kaira::shared
