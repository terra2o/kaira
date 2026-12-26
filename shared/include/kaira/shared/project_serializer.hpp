// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/project.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace kaira::shared
{

/// outcome of loading or saving a `project.kaira` manifest
struct ProjectIoResult
{
    bool ok = false;   ///< true on success
    std::string error; ///< human-readable error message when `ok` is false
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

inline ProjectIoResult parseSectionHeader(const std::string &trimmed,
                                          std::size_t lineNumber,
                                          std::string &currentSection,
                                          bool &sawProjectSection)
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

inline ProjectIoResult parseFormatVersion(const std::string &rawValue,
                                          std::size_t lineNumber,
                                          Project &loaded,
                                          bool &sawFormatVersion)
{
    std::istringstream iss(rawValue);
    iss.imbue(std::locale::classic());
    int version = 0;
    std::string trailing;
    if (!(iss >> version) || (iss >> trailing)) {
        return {false, "invalid format_version on line " + std::to_string(lineNumber)};
    }
    if (version != kProjectFormatVersion) {
        return {false, "unsupported project format version " + std::to_string(version)};
    }
    loaded.formatVersion = version;
    sawFormatVersion = true;
    return {true, {}};
}

inline ProjectIoResult parseProjectEntry(const std::string &key,
                                         const std::string &rawValue,
                                         std::size_t lineNumber,
                                         Project &loaded,
                                         bool &sawFormatVersion,
                                         bool &sawName)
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
    out << "format_version = " << project.formatVersion << '\n';
    out << "name = " << std::quoted(project.name) << '\n';
    out << "kaira_version = " << std::quoted(project.kairaVersion) << '\n';
    out << "entry_scene = " << std::quoted(project.entryScene) << '\n';

    if (!out.good()) {
        return {false, "write error while saving project"};
    }

    return {true, {}};
}

/// reads and validates a `project.kaira` manifest from `path` into `outProject`
inline ProjectIoResult loadProject(const std::string &path, Project &outProject)
{
    std::ifstream in(path);
    if (!in.is_open()) {
        return {false, "failed to open file for reading"};
    }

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
            const ProjectIoResult headerResult =
                detail::parseSectionHeader(trimmed, lineNumber, currentSection, sawProjectSection);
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

        const ProjectIoResult entryResult =
            detail::parseProjectEntry(key, rawValue, lineNumber, loaded, sawFormatVersion, sawName);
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

    outProject = std::move(loaded);
    return {true, {}};
}

} // namespace kaira::shared
