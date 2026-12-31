// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kaira::runtime
{

/// normalizes a virtual asset path to forward slashes without leading `./` or `/`
/// returns an empty string if the path is empty or attempts parent traversal (`..`)
[[nodiscard]] std::string normalizeAssetPath(std::string_view path);

/// abstract read-only interface for loading project assets from loose directories or archives
class AssetSource
{
public:
    virtual ~AssetSource() = default;

    /// returns true when `virtualPath` exists inside this asset source
    [[nodiscard]] virtual bool exists(std::string_view virtualPath) const = 0;

    /// reads the full binary contents of `virtualPath` into `outData`
    virtual bool readFile(std::string_view virtualPath, std::vector<uint8_t> &outData, std::string *outError = nullptr) const = 0;

    /// lists normalized virtual paths under `directory` (empty lists all entries)
    [[nodiscard]] virtual std::vector<std::string> listFiles(std::string_view directory = {}) const = 0;

    /// returns true for archive-backed sources and false for loose directories
    [[nodiscard]] virtual bool isPacked() const = 0;

    /// reads the full contents of `virtualPath` into a UTF-8 string buffer
    bool readTextFile(std::string_view virtualPath, std::string &outText, std::string *outError = nullptr) const;
};

} // namespace kaira::runtime
