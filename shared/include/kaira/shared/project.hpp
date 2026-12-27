// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

namespace kaira::shared
{

/// default filename for a Kaira project manifest
inline constexpr const char *kProjectManifestFilename = "project.kaira";
/// oldest `project.kaira` format version that can be loaded and migrated
inline constexpr int kMinProjectFormatVersion = 1;
/// current `project.kaira` format version
inline constexpr int kProjectFormatVersion = 1;

/// default sampling filter applied to loaded textures
enum class TextureFilter
{
    Linear,  ///< smooth bilinear filtering
    Nearest, ///< crisp pixel-art nearest-neighbor filtering
};

/// metadata describing a Kaira project (`project.kaira`)
struct Project
{
    int formatVersion = kProjectFormatVersion;              ///< manifest schema version
    std::string name;                                       ///< display name of the project
    std::string kairaVersion;                               ///< Kaira version that created or saved the project
    std::string entryScene;                                 ///< project-relative path to the startup `.kscene` file
    TextureFilter textureFilter = TextureFilter::Linear;    ///< default texture sampling mode for this project
};

} // namespace kaira::shared
