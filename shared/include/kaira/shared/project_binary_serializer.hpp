// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/binary_io.hpp>
#include <kaira/shared/project.hpp>
#include <kaira/shared/project_serializer.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace kaira::shared
{

/// default filename for a cooked binary project manifest inside a pack
inline constexpr const char *kBinaryProjectManifestFilename = "project.kairab";
/// current cooked binary project manifest format version
inline constexpr std::uint32_t kBinaryProjectFormatVersion = 2;

namespace detail
{

inline constexpr std::array<std::uint8_t, 4> kBinaryProjectMagic = {'K', 'P', 'R', 'B'};

inline ProjectIoResult writeProjectBinary(const Project &project, BinaryWriter &writer)
{
    const std::uint8_t filterTag = project.textureFilter == TextureFilter::Nearest ? 1u : 0u;
    std::uint8_t modeTag = 0u;
    if (project.scriptingMode == ScriptingMode::Cpp) {
        modeTag = 1u;
    } else if (project.scriptingMode == ScriptingMode::Hybrid) {
        modeTag = 2u;
    }

    if (!writer.writeBytes(kBinaryProjectMagic.data(), kBinaryProjectMagic.size()) || !writer.writeU32(kBinaryProjectFormatVersion) || !writer.writeU32(0u)
        || !writer.writeU32(static_cast<std::uint32_t>(kProjectFormatVersion)) || !writer.writeString(project.name) || !writer.writeString(project.kairaVersion)
        || !writer.writeString(project.entryScene) || !writer.writeU8(filterTag) || !writer.writeVec2(project.gravity) || !writer.writeU8(modeTag)
        || !writer.writeString(project.cppBuildDir) || !writer.writeString(project.cppTarget) || !writer.writeString(project.cppExecutable)
        || !writer.writeString(project.icon)) {
        return {false, writer.error()};
    }

    return {true, {}};
}

inline ProjectIoResult readProjectBinary(BinaryReader &reader, Project &outProject)
{
    std::array<std::uint8_t, 4> magic{};
    std::uint32_t version = 0;
    std::uint32_t flags = 0;
    if (!reader.readBytes(magic.data(), magic.size())) {
        return {false, "invalid or truncated binary project header"};
    }
    if (magic != kBinaryProjectMagic) {
        return {false, "invalid binary project magic header"};
    }
    if (!reader.readU32(version) || !reader.readU32(flags)) {
        return {false, "truncated binary project header"};
    }
    if (version < 1u || version > kBinaryProjectFormatVersion) {
        return {false,
                "unsupported binary project version " + std::to_string(version) + " (supported: 1.." + std::to_string(kBinaryProjectFormatVersion) + ")"};
    }

    Project loaded;
    std::uint32_t schemaVersion = 0;
    std::uint8_t filterTag = 0;
    std::uint8_t modeTag = 0;
    if (!reader.readU32(schemaVersion) || !reader.readString(loaded.name) || !reader.readString(loaded.kairaVersion) || !reader.readString(loaded.entryScene)
        || !reader.readU8(filterTag) || !reader.readVec2(loaded.gravity) || !reader.readU8(modeTag) || !reader.readString(loaded.cppBuildDir)
        || !reader.readString(loaded.cppTarget) || !reader.readString(loaded.cppExecutable)) {
        return {false, reader.error()};
    }
    if (version >= 2u && !reader.readString(loaded.icon)) {
        return {false, reader.error()};
    }

    if (schemaVersion < static_cast<std::uint32_t>(kMinProjectFormatVersion) || schemaVersion > static_cast<std::uint32_t>(kProjectFormatVersion)) {
        return {false, "unsupported project schema version " + std::to_string(schemaVersion)};
    }
    loaded.formatVersion = static_cast<int>(schemaVersion);

    if (loaded.name.empty()) {
        return {false, "missing required project name in binary manifest"};
    }

    if (filterTag == 0u) {
        loaded.textureFilter = TextureFilter::Linear;
    } else if (filterTag == 1u) {
        loaded.textureFilter = TextureFilter::Nearest;
    } else {
        return {false, "unknown texture filter tag in binary project manifest"};
    }

    if (modeTag == 0u) {
        loaded.scriptingMode = ScriptingMode::Lua;
    } else if (modeTag == 1u) {
        loaded.scriptingMode = ScriptingMode::Cpp;
    } else if (modeTag == 2u) {
        loaded.scriptingMode = ScriptingMode::Hybrid;
    } else {
        return {false, "unknown scripting mode tag in binary project manifest"};
    }

    if (!reader.atEnd()) {
        return {false, "unexpected trailing bytes in binary project manifest"};
    }

    outProject = std::move(loaded);
    return {true, {}, static_cast<int>(version), false};
}

} // namespace detail

/// writes `project` in cooked little-endian binary format to `out`
inline ProjectIoResult saveProjectBinaryToStream(const Project &project, std::ostream &out)
{
    detail::BinaryWriter writer(out);
    return detail::writeProjectBinary(project, writer);
}

/// serializes `project` in cooked little-endian binary format into `outBytes`
inline ProjectIoResult saveProjectBinaryToBytes(const Project &project, std::vector<std::uint8_t> &outBytes)
{
    outBytes.clear();
    detail::BinaryWriter writer(outBytes);
    return detail::writeProjectBinary(project, writer);
}

/// writes `project` in cooked little-endian binary format to `path`
inline ProjectIoResult saveProjectBinary(const Project &project, const std::string &path)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return {false, "failed to open file for writing"};
    }
    return saveProjectBinaryToStream(project, out);
}

/// reads and validates a cooked binary `project.kairab` manifest from `in` into `outProject`
inline ProjectIoResult loadProjectBinaryFromStream(std::istream &in, Project &outProject)
{
    detail::BinaryReader reader(in);
    return detail::readProjectBinary(reader, outProject);
}

/// reads and validates a cooked binary `project.kairab` manifest from `bytes` into `outProject`
inline ProjectIoResult loadProjectBinaryFromBytes(std::span<const std::uint8_t> bytes, Project &outProject)
{
    detail::BinaryReader reader(bytes);
    return detail::readProjectBinary(reader, outProject);
}

/// reads and validates a cooked binary `project.kairab` manifest from a raw byte buffer into `outProject`
inline ProjectIoResult loadProjectBinaryFromBuffer(const std::uint8_t *data, std::size_t size, Project &outProject)
{
    if (data == nullptr && size > 0) {
        return {false, "null binary project buffer"};
    }
    return loadProjectBinaryFromBytes(std::span<const std::uint8_t>(data, size), outProject);
}

/// reads and validates a cooked binary `project.kairab` manifest from `path` into `outProject`
inline ProjectIoResult loadProjectBinary(const std::string &path, Project &outProject)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return {false, "failed to open file for reading"};
    }
    return loadProjectBinaryFromStream(in, outProject);
}

} // namespace kaira::shared
