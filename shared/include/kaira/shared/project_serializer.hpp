// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/project.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

namespace kaira::shared
{

/// outcome of loading or saving a `project.kaira` manifest
struct ProjectIoResult {
    bool ok = false; ///< true on success
    std::string error; ///< human-readable error message when `ok` is false
    int loadedVersion = 0; ///< format version read from disk on load (0 if not applicable)
    bool migrated = false; ///< true when an older format version was migrated in memory
};

namespace detail
{

inline std::string trim(const std::string &value)
{
    const auto isSpace = [](unsigned char ch) {
        return std::isspace(ch) != 0;
    };
    const auto begin = std::find_if_not(value.begin(), value.end(), isSpace);
    if (begin == value.end()) {
        return {};
    }
    const auto end = std::find_if_not(value.rbegin(), value.rend(), isSpace).base();
    return std::string(begin, end);
}

inline bool parseQuotedOrRawString(const std::string &raw, std::string &out)
{
    if (raw.empty()) {
        out.clear();
        return true;
    }

    if (raw.front() == '"') {
        std::istringstream iss(raw);
        iss.imbue(std::locale::classic());
        if (!(iss >> std::quoted(out))) {
            return false;
        }
        std::string trailing;
        iss >> trailing;
        return trailing.empty();
    }

    out = raw;
    return true;
}

inline ProjectIoResult parseSectionHeader(const std::string &trimmed, std::size_t lineNumber, std::string &currentSection, bool &sawProjectSection)
{
    if (trimmed.back() != ']') {
        return {false, "malformed section header on line " + std::to_string(lineNumber)};
    }
    currentSection = trim(trimmed.substr(1, trimmed.size() - 2));
    if (currentSection.empty()) {
        return {false, "empty section name on line " + std::to_string(lineNumber)};
    }
    if (currentSection == "project") {
        sawProjectSection = true;
    }
    return {true, {}};
}

inline ProjectIoResult parseFormatVersion(const std::string &rawValue, std::size_t lineNumber, Project &loaded, bool &sawFormatVersion)
{
    std::istringstream iss(rawValue);
    iss.imbue(std::locale::classic());
    int version = 0;
    std::string trailing;
    if (!(iss >> version) || (iss >> trailing)) {
        return {false, "invalid format_version on line " + std::to_string(lineNumber)};
    }
    if (version < kMinProjectFormatVersion || version > kProjectFormatVersion) {
        return {false,
                "unsupported project format version " + std::to_string(version) + " (supported: " + std::to_string(kMinProjectFormatVersion) + ".."
                    + std::to_string(kProjectFormatVersion) + ")"};
    }
    loaded.formatVersion = version;
    sawFormatVersion = true;
    return {true, {}, version, false};
}

inline ProjectIoResult migrateProject(Project &project, int fromVersion)
{
    for (int version = fromVersion; version < kProjectFormatVersion; ++version) {
        // add sequential version -> version + 1 migration steps here as the schema evolves
        return {false, "missing project migration from version " + std::to_string(version) + " to " + std::to_string(version + 1)};
    }
    project.formatVersion = kProjectFormatVersion;
    return {true, {}, fromVersion, fromVersion < kProjectFormatVersion};
}

inline std::string scriptingModeToString(ScriptingMode mode)
{
    switch (mode) {
    case ScriptingMode::Cpp:
        return "cpp";
    case ScriptingMode::Hybrid:
        return "hybrid";
    case ScriptingMode::Lua:
        return "lua";
    }
    return "lua";
}

inline bool parseScriptingMode(const std::string &value, ScriptingMode &outMode)
{
    if (value == "lua") {
        outMode = ScriptingMode::Lua;
        return true;
    }
    if (value == "cpp") {
        outMode = ScriptingMode::Cpp;
        return true;
    }
    if (value == "hybrid") {
        outMode = ScriptingMode::Hybrid;
        return true;
    }
    return false;
}

inline ProjectIoResult
parseProjectEntry(const std::string &key, const std::string &rawValue, std::size_t lineNumber, Project &loaded, bool &sawFormatVersion, bool &sawName)
{
    if (key == "format_version") {
        return parseFormatVersion(rawValue, lineNumber, loaded, sawFormatVersion);
    }
    if (key == "name") {
        if (!parseQuotedOrRawString(rawValue, loaded.name)) {
            return {false, "invalid project name on line " + std::to_string(lineNumber)};
        }
        sawName = true;
        return {true, {}};
    }
    if (key == "kaira_version") {
        if (!parseQuotedOrRawString(rawValue, loaded.kairaVersion)) {
            return {false, "invalid kaira_version on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }
    if (key == "entry_scene") {
        if (!parseQuotedOrRawString(rawValue, loaded.entryScene)) {
            return {false, "invalid entry_scene on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }
    if (key == "texture_filter") {
        std::string filterName;
        if (!parseQuotedOrRawString(rawValue, filterName)) {
            return {false, "invalid texture_filter on line " + std::to_string(lineNumber)};
        }
        if (filterName == "nearest") {
            loaded.textureFilter = TextureFilter::Nearest;
        } else if (filterName == "linear") {
            loaded.textureFilter = TextureFilter::Linear;
        } else {
            return {false, "invalid texture_filter '" + filterName + "' on line " + std::to_string(lineNumber) + " (expected linear or nearest)"};
        }
        return {true, {}};
    }
    if (key == "gravity") {
        std::istringstream iss(rawValue);
        iss.imbue(std::locale::classic());
        float gx = 0.0f;
        float gy = 0.0f;
        std::string trailing;
        if (!(iss >> gx >> gy) || (iss >> trailing) || !std::isfinite(gx) || !std::isfinite(gy)) {
            return {false, "invalid gravity on line " + std::to_string(lineNumber) + " (expected '<gx> <gy>')"};
        }
        loaded.gravity = {gx, gy};
        return {true, {}};
    }
    if (key == "scripting_mode") {
        std::string modeName;
        if (!parseQuotedOrRawString(rawValue, modeName)) {
            return {false, "invalid scripting_mode on line " + std::to_string(lineNumber)};
        }
        if (!parseScriptingMode(modeName, loaded.scriptingMode)) {
            return {false, "invalid scripting_mode '" + modeName + "' on line " + std::to_string(lineNumber) + " (expected lua, cpp, or hybrid)"};
        }
        return {true, {}};
    }
    if (key == "cpp_build_dir") {
        if (!parseQuotedOrRawString(rawValue, loaded.cppBuildDir)) {
            return {false, "invalid cpp_build_dir on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }
    if (key == "cpp_target") {
        if (!parseQuotedOrRawString(rawValue, loaded.cppTarget)) {
            return {false, "invalid cpp_target on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }
    if (key == "cpp_executable") {
        if (!parseQuotedOrRawString(rawValue, loaded.cppExecutable)) {
            return {false, "invalid cpp_executable on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }
    if (key == "icon") {
        if (!parseQuotedOrRawString(rawValue, loaded.icon)) {
            return {false, "invalid icon on line " + std::to_string(lineNumber)};
        }
        return {true, {}};
    }
    return {true, {}};
}

} // namespace detail

/// writes a `Project` manifest to `path` as an INI-style file using the classic locale
inline ProjectIoResult saveProject(const Project &project, const std::string &path)
{
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        return {false, "failed to open file for writing"};
    }

    // force classic locale so numbers never use locale-specific formatting
    out.imbue(std::locale::classic());

    out << "[project]\n";
    // always write the current schema version so migrated projects upgrade on save
    out << "format_version = " << kProjectFormatVersion << '\n';
    out << "name = " << std::quoted(project.name) << '\n';
    out << "kaira_version = " << std::quoted(project.kairaVersion) << '\n';
    out << "entry_scene = " << std::quoted(project.entryScene) << '\n';
    out << "texture_filter = " << (project.textureFilter == TextureFilter::Nearest ? "nearest" : "linear") << '\n';
    out << "gravity = " << project.gravity.x << ' ' << project.gravity.y << '\n';
    if (project.scriptingMode != ScriptingMode::Lua) {
        out << "scripting_mode = " << detail::scriptingModeToString(project.scriptingMode) << '\n';
    }
    if (!project.cppBuildDir.empty()) {
        out << "cpp_build_dir = " << std::quoted(project.cppBuildDir) << '\n';
    }
    if (!project.cppTarget.empty()) {
        out << "cpp_target = " << std::quoted(project.cppTarget) << '\n';
    }
    if (!project.cppExecutable.empty()) {
        out << "cpp_executable = " << std::quoted(project.cppExecutable) << '\n';
    }
    if (!project.icon.empty()) {
        out << "icon = " << std::quoted(project.icon) << '\n';
    }

    if (!out.good()) {
        return {false, "write error while saving project"};
    }

    return {true, {}};
}

/// reads and validates a `project.kaira` manifest from `in` into `outProject`
inline ProjectIoResult loadProjectFromStream(std::istream &in, Project &outProject)
{
    in.imbue(std::locale::classic());

    Project loaded;
    std::string currentSection;
    bool sawProjectSection = false;
    bool sawFormatVersion = false;
    bool sawName = false;
    std::size_t lineNumber = 0;
    std::string line;

    while (std::getline(in, line)) {
        ++lineNumber;
        const std::string trimmed = detail::trim(line);
        if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';') {
            continue;
        }

        if (trimmed.front() == '[') {
            const ProjectIoResult headerResult = detail::parseSectionHeader(trimmed, lineNumber, currentSection, sawProjectSection);
            if (!headerResult.ok) {
                return headerResult;
            }
            continue;
        }

        const std::size_t eqPos = trimmed.find('=');
        if (eqPos == std::string::npos) {
            return {false, "expected key = value on line " + std::to_string(lineNumber)};
        }

        const std::string key = detail::trim(trimmed.substr(0, eqPos));
        const std::string rawValue = detail::trim(trimmed.substr(eqPos + 1));
        if (key.empty()) {
            return {false, "empty key on line " + std::to_string(lineNumber)};
        }

        // ignore unknown sections for forward compatibility
        if (currentSection != "project") {
            continue;
        }

        const ProjectIoResult entryResult = detail::parseProjectEntry(key, rawValue, lineNumber, loaded, sawFormatVersion, sawName);
        if (!entryResult.ok) {
            return entryResult;
        }
    }

    if (!sawProjectSection) {
        return {false, "missing [project] section"};
    }
    if (!sawFormatVersion) {
        return {false, "missing required key: format_version"};
    }
    if (!sawName || loaded.name.empty()) {
        return {false, "missing required key: name"};
    }

    const int loadedVersion = loaded.formatVersion;
    bool migrated = false;
    if (loadedVersion < kProjectFormatVersion) {
        const ProjectIoResult migrationResult = detail::migrateProject(loaded, loadedVersion);
        if (!migrationResult.ok) {
            return migrationResult;
        }
        migrated = true;
    }

    outProject = std::move(loaded);
    return {true, {}, loadedVersion, migrated};
}

/// reads and validates a `project.kaira` manifest from UTF-8 text into `outProject`
inline ProjectIoResult loadProjectFromString(std::string_view text, Project &outProject)
{
    std::istringstream in{std::string(text)};
    return loadProjectFromStream(in, outProject);
}

/// reads and validates a `project.kaira` manifest from `path` into `outProject`
inline ProjectIoResult loadProject(const std::string &path, Project &outProject)
{
    std::ifstream in(path);
    if (!in.is_open()) {
        return {false, "failed to open file for reading"};
    }
    return loadProjectFromStream(in, outProject);
}

} // namespace kaira::shared
