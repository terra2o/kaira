// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/math.hpp>

#include <string>

namespace kaira::shared
{

/// default filename for a Kaira project manifest
inline constexpr const char *kProjectManifestFilename = "project.kaira";
/// oldest `project.kaira` format version that can be loaded and migrated
inline constexpr int kMinProjectFormatVersion = 1;
/// current `project.kaira` format version
inline constexpr int kProjectFormatVersion = 1;
/// default 2D physics world gravity in m/s^2
inline constexpr Vec2 kDefaultGravity{0.0f, -9.81f};

/// default sampling filter applied to loaded textures
enum class TextureFilter {
    Linear, ///< smooth bilinear filtering
    Nearest, ///< crisp pixel-art nearest-neighbor filtering
};

/// scripting backend used when building and launching a project
enum class ScriptingMode {
    Lua, ///< Lua scripts executed by `kaira_runtime_runner` (default)
    Cpp, ///< standalone C++20 executable with Lua disabled
    Hybrid, ///< standalone C++20 executable with Lua enabled
};

/// metadata describing a Kaira project (`project.kaira`)
struct Project {
    int formatVersion = kProjectFormatVersion; ///< manifest schema version
    std::string name; ///< display name of the project
    std::string kairaVersion; ///< Kaira version that created or saved the project
    std::string entryScene; ///< project-relative path to the startup `.kscene` file
    TextureFilter textureFilter = TextureFilter::Linear; ///< default texture sampling mode for this project
    Vec2 gravity = kDefaultGravity; ///< default 2D physics world gravity in m/s^2
    ScriptingMode scriptingMode = ScriptingMode::Lua; ///< active scripting backend for this project
    std::string cppBuildDir; ///< optional project-relative CMake build directory
    std::string cppTarget; ///< optional CMake target name (empty builds default target)
    std::string cppExecutable; ///< optional executable path relative to build dir or project root
    std::string icon; ///< optional project-relative path to the game icon image (PNG, JPEG, BMP, or TGA)
};

} // namespace kaira::shared
