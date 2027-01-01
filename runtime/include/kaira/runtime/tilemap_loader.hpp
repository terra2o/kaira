// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/tilemap.hpp"

#include <filesystem>
#include <string>

namespace kaira::runtime
{

class AssetSource;

/// loads a Tiled `.tmx` map (and its external `.tsx` tilesets) into `outData`
/// texture paths inside `outData.tilesets` are normalized relative to `projectRoot` when provided
bool loadTmxMap(const std::filesystem::path &tmxPath, const std::filesystem::path &projectRoot, shared::TilemapData &outData, std::string *outError = nullptr);

/// parses a Tiled `.tmx` map from XML text using `workingDir` for relative tileset/image lookups
bool loadTmxMapFromString(const std::string &xmlText,
                          const std::filesystem::path &workingDir,
                          const std::filesystem::path &projectRoot,
                          const std::string &sourceName,
                          shared::TilemapData &outData,
                          std::string *outError = nullptr);

/// loads a Tiled `.tmx` map from `source`, inlining external `.tsx` tilesets from the same source
/// before parsing so packed ZIP archives work without disk lookups
bool loadTmxMapFromSource(const AssetSource &source,
                          const std::string &mapPath,
                          const std::filesystem::path &projectRoot,
                          shared::TilemapData &outData,
                          std::string *outError = nullptr);

} // namespace kaira::runtime
