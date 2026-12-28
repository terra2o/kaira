// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/resource_manager.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

std::string findSystemFont()
{
    const std::vector<std::string> candidates = {
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
    };

    std::error_code ec;
    for (const std::string &path : candidates) {
        if (std::filesystem::is_regular_file(path, ec) && !ec) {
            return path;
        }
    }
    return {};
}

void testInvalidFontPaths()
{
    kaira::runtime::ResourceManager manager;
    std::string error;

    const auto emptyHandle = manager.loadFont("", &error);
    CHECK(!emptyHandle.isValid());
    CHECK(!error.empty());

    error.clear();
    const auto missingHandle = manager.loadFont("/nonexistent/kaira_missing_font.ttf", &error);
    CHECK(!missingHandle.isValid());
    CHECK(!error.empty());

    // directory path should be rejected cleanly
    error.clear();
    const auto dirPath = std::filesystem::temp_directory_path();
    const auto dirHandle = manager.loadFont(dirPath.string(), &error);
    CHECK(!dirHandle.isValid());
    CHECK(!error.empty());
}

void testCorruptFontFileRejected()
{
    const std::filesystem::path tempPath = std::filesystem::temp_directory_path() / "kaira_corrupt_font_test.ttf";
    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        out << "not a valid font file";
    }

    kaira::runtime::ResourceManager manager;
    std::string error;
    const auto handle = manager.loadFont(tempPath.string(), &error);
    CHECK(!handle.isValid());
    CHECK(!error.empty());
    CHECK(!manager.hasFont(handle));

    std::error_code ec;
    std::filesystem::remove(tempPath, ec);
}

void testLoadValidSystemFont()
{
    const std::string fontPath = findSystemFont();
    if (fontPath.empty()) {
        std::cout << "SKIP valid font test: no system .ttf font found\n";
        return;
    }

    kaira::runtime::ResourceManager manager;
    std::string error;
    const auto handle = manager.loadFont(fontPath, &error);
    CHECK(handle.isValid());
    CHECK(error.empty());
    CHECK(manager.hasFont(handle));

    const auto *font = manager.getFont(handle);
    CHECK(font != nullptr);
    if (font != nullptr) {
        CHECK(font->path == fontPath);
        CHECK(!font->familyName.empty());
        CHECK(font->numFaces >= 1);
        CHECK(font->numGlyphs > 0);
        CHECK(font->unitsPerEm > 0);
        CHECK(!font->data.empty());
    }

    // loading the same path returns the cached handle
    const auto cachedHandle = manager.loadFont(fontPath, &error);
    CHECK(cachedHandle == handle);

    CHECK(manager.unloadFont(handle));
    CHECK(!manager.hasFont(handle));
    CHECK(manager.getFont(handle) == nullptr);
}

} // namespace

int main()
{
    testInvalidFontPaths();
    testCorruptFontFileRejected();
    testLoadValidSystemFont();
    return g_failures == 0 ? 0 : 1;
}
