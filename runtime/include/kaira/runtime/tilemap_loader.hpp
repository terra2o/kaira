// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/tilemap.hpp"

#include <filesystem>
#include <string>

namespace kaira::runtime
{

/// loads a Tiled `.tmx` map (and its external `.tsx` tilesets) into `outData`
/// texture paths inside `outData.tilesets` are normalized relative to `projectRoot` when provided
bool loadTmxMap(const std::filesystem::path &tmxPath,
                const std::filesystem::path &projectRoot,
                shared::TilemapData &outData,
                std::string *outError = nullptr);

} // namespace kaira::runtime
