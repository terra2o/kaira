// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kaira::runtime
{

struct FontResource;

/// owns a lazily initialized FreeType library instance for loading and validating font files
class FontLoader
{
public:
    FontLoader() = default;
    ~FontLoader();

    FontLoader(const FontLoader &) = delete;
    FontLoader &operator=(const FontLoader &) = delete;

    /// reads `path`, validates face 0 with FreeType, and populates `outResource`
    bool load(const std::string &path, FontResource &outResource, std::string *outError = nullptr);
    /// validates face 0 from raw font bytes in `data` with FreeType and populates `outResource`
    bool loadFromMemory(std::vector<uint8_t> data, const std::string &sourceName, FontResource &outResource, std::string *outError = nullptr);

private:
    bool ensureLibrary(std::string *outError);

    void *m_library = nullptr;
};

} // namespace kaira::runtime
