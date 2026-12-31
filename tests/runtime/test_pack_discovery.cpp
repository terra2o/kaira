// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "pack_discovery.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_failures;
    }
}

void writeDummyFile(const std::filesystem::path &path)
{
    std::ofstream out(path, std::ios::binary);
    out << "zip";
}

} // namespace

int main()
{
    const std::filesystem::path tempRoot = std::filesystem::temp_directory_path() / "kaira_test_pack_discovery";
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    std::filesystem::create_directories(tempRoot, ec);

    const std::filesystem::path fakeExe = tempRoot / "kaira_runtime_runner";

    check(kaira::runner::findAdjacentPack(fakeExe).empty(), "empty directory should return no pack");
    check(kaira::runner::findAdjacentPack("relative_exe_without_dir").empty(), "path without parent dir should return no pack");

    const std::filesystem::path gameZip = tempRoot / "game.zip";
    const std::filesystem::path dataZip = tempRoot / "data.zip";

    std::filesystem::create_directory(gameZip, ec);
    check(kaira::runner::findAdjacentPack(fakeExe).empty(), "directory named game.zip must be ignored");
    std::filesystem::remove(gameZip, ec);

    writeDummyFile(dataZip);
    check(kaira::runner::findAdjacentPack(fakeExe) == dataZip, "data.zip should be discovered when game.zip is absent");

    writeDummyFile(gameZip);
    check(kaira::runner::findAdjacentPack(fakeExe) == gameZip, "game.zip should take precedence over data.zip");

    std::filesystem::remove_all(tempRoot, ec);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
