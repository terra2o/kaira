// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

namespace kaira::shared
{

inline constexpr const char *kProjectManifestFilename = "project.kaira";
inline constexpr int kProjectFormatVersion = 1;

struct Project
{
    int formatVersion = kProjectFormatVersion;
    std::string name;
    std::string kairaVersion;
    std::string entryScene;
};

} // namespace kaira::shared
