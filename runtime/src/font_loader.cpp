// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "font_loader.hpp"

#include "kaira/runtime/resource_manager.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace kaira::runtime
{

namespace
{

void setError(std::string *outError, const std::string &message)
{
    if (outError != nullptr) {
        *outError = message;
    }
}

struct ScopedFtFace {
    FT_Face face = nullptr;

    ~ScopedFtFace()
    {
        if (face != nullptr) {
            FT_Done_Face(face);
        }
    }

    ScopedFtFace() = default;
    ScopedFtFace(const ScopedFtFace &) = delete;
    ScopedFtFace &operator=(const ScopedFtFace &) = delete;
};

bool readRegularFile(const std::string &path, std::vector<uint8_t> &outBytes, std::string *outError)
{
    std::error_code ec;
    const std::filesystem::path fsPath(path);
    if (!std::filesystem::is_regular_file(fsPath, ec) || ec) {
        setError(outError, "font file does not exist or is not a regular file: " + path);
        return false;
    }

    std::ifstream file(fsPath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        setError(outError, "failed to open font file: " + path);
        return false;
    }

    const std::streamsize fileSize = file.tellg();
    if (fileSize <= 0) {
        setError(outError, "font file is empty or unreadable: " + path);
        return false;
    }

    if (fileSize > static_cast<std::streamsize>(std::numeric_limits<FT_Long>::max())) {
        setError(outError, "font file is too large for FreeType: " + path);
        return false;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), fileSize)) {
        setError(outError, "failed to read font file: " + path);
        return false;
    }

    outBytes = std::move(bytes);
    return true;
}

} // namespace

FontLoader::~FontLoader()
{
    if (m_library != nullptr) {
        FT_Done_FreeType(static_cast<FT_Library>(m_library));
        m_library = nullptr;
    }
}

bool FontLoader::ensureLibrary(std::string *outError)
{
    if (m_library != nullptr) {
        return true;
    }

    FT_Library library = nullptr;
    const FT_Error err = FT_Init_FreeType(&library);
    if (err != 0 || library == nullptr) {
        setError(outError, "failed to initialize FreeType (error " + std::to_string(err) + ")");
        return false;
    }

    m_library = library;
    return true;
}

bool FontLoader::load(const std::string &path, FontResource &outResource, std::string *outError)
{
    std::vector<uint8_t> bytes;
    if (!readRegularFile(path, bytes, outError)) {
        return false;
    }

    return loadFromMemory(std::move(bytes), path, outResource, outError);
}

bool FontLoader::loadFromMemory(std::vector<uint8_t> data, const std::string &sourceName, FontResource &outResource, std::string *outError)
{
    if (data.empty()) {
        setError(outError, "font data is empty: " + sourceName);
        return false;
    }

    if (data.size() > static_cast<size_t>(std::numeric_limits<FT_Long>::max())) {
        setError(outError, "font data is too large for FreeType: " + sourceName);
        return false;
    }

    if (!ensureLibrary(outError)) {
        return false;
    }

    ScopedFtFace scopedFace;
    const FT_Error err = FT_New_Memory_Face(static_cast<FT_Library>(m_library), data.data(), static_cast<FT_Long>(data.size()), 0, &scopedFace.face);
    if (err != 0 || scopedFace.face == nullptr) {
        setError(outError, "FreeType failed to parse font '" + sourceName + "' (error " + std::to_string(err) + ")");
        return false;
    }

    const FT_Face face = scopedFace.face;
    FontResource loaded;
    loaded.path = sourceName;
    loaded.familyName = face->family_name != nullptr ? std::string(face->family_name) : std::string{};
    loaded.styleName = face->style_name != nullptr ? std::string(face->style_name) : std::string{};
    loaded.numFaces = static_cast<int32_t>(face->num_faces);
    loaded.numGlyphs = static_cast<int32_t>(face->num_glyphs);
    loaded.unitsPerEm = static_cast<int32_t>(face->units_per_EM);
    loaded.ascender = static_cast<int32_t>(face->ascender);
    loaded.descender = static_cast<int32_t>(face->descender);
    loaded.height = static_cast<int32_t>(face->height);
    loaded.data = std::move(data);

    outResource = std::move(loaded);
    return true;
}

} // namespace kaira::runtime
