// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <filesystem>
#include <system_error>

namespace kaira::runner
{

/// checks for game.zip or data.zip next to executablePath.
/// returns the first matching regular file path, or an empty path if none exists.
inline std::filesystem::path findAdjacentPack(const std::filesystem::path &executablePath)
{
    const std::filesystem::path exeDir = executablePath.parent_path();
    if (exeDir.empty()) {
        return {};
    }

    static constexpr std::array<const char *, 2> kPackNames = {
        "game.zip",
        "data.zip",
    };

    for (const char *name : kPackNames) {
        const std::filesystem::path candidate = exeDir / name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec) && !ec) {
            return candidate;
        }
    }

    return {};
}

} // namespace kaira::runner
