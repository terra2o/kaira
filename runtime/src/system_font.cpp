// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "system_font.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace kaira::runtime
{

namespace
{

bool isReadableRegularFile(const std::filesystem::path &path)
{
    std::error_code ec;
    return !path.empty() && std::filesystem::is_regular_file(path, ec) && !ec;
}

#if defined(__linux__) || defined(__FreeBSD__)
std::string queryFontconfigSans()
{
    FILE *pipe = popen("fc-match -f \"%{file}\" sans-serif 2>/dev/null", "r");
    if (!pipe) {
        return {};
    }

    std::string result;
    std::array<char, 512> buffer{};
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    const int status = pclose(pipe);
    if (status != 0) {
        return {};
    }

    while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == ' ')) {
        result.pop_back();
    }

    return isReadableRegularFile(result) ? result : std::string{};
}
#endif

} // namespace

std::string findSystemSansFont()
{
#if defined(_WIN32)
    const char *winDir = std::getenv("WINDIR");
    if (winDir != nullptr && *winDir != '\0') {
        const std::filesystem::path fontsDir = std::filesystem::path(winDir) / "Fonts";
        static constexpr std::array<const char *, 3> kWindowsCandidates = {
            "segoeui.ttf",
            "arial.ttf",
            "calibri.ttf",
        };
        for (const char *name : kWindowsCandidates) {
            const std::filesystem::path candidate = fontsDir / name;
            if (isReadableRegularFile(candidate)) {
                return candidate.string();
            }
        }
    }
    return {};
#elif defined(__APPLE__)
    static constexpr std::array<const char *, 4> kAppleCandidates = {
        "/System/Library/Fonts/SFNS.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/Library/Fonts/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
    };
    for (const char *candidate : kAppleCandidates) {
        if (isReadableRegularFile(candidate)) {
            return candidate;
        }
    }
    return {};
#elif defined(__ANDROID__)
    static constexpr std::array<const char *, 2> kAndroidCandidates = {
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/NotoSans-Regular.ttf",
    };
    for (const char *candidate : kAndroidCandidates) {
        if (isReadableRegularFile(candidate)) {
            return candidate;
        }
    }
    return {};
#else
#if defined(__linux__) || defined(__FreeBSD__)
    if (std::string matched = queryFontconfigSans(); !matched.empty()) {
        return matched;
    }
#endif
    static constexpr std::array<const char *, 9> kUnixCandidates = {
        "/usr/share/fonts/adwaita-sans-fonts/AdwaitaSans-Regular.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/abattis-cantarell-fonts/Cantarell-Regular.otf",
    };
    for (const char *candidate : kUnixCandidates) {
        if (isReadableRegularFile(candidate)) {
            return candidate;
        }
    }
    return {};
#endif
}

} // namespace kaira::runtime
