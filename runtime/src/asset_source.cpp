// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/asset_source.hpp"

#include <algorithm>

namespace kaira::runtime
{

std::string normalizeAssetPath(std::string_view path)
{
    if (path.empty()) {
        return {};
    }

    std::string normalized;
    normalized.reserve(path.size());
    for (char ch : path) {
        normalized.push_back(ch == '\\' ? '/' : ch);
    }

    std::vector<std::string_view> segments;
    std::size_t start = 0;
    while (start <= normalized.size()) {
        const std::size_t slash = normalized.find('/', start);
        const std::size_t end = (slash == std::string::npos) ? normalized.size() : slash;
        const std::string_view segment(normalized.data() + start, end - start);

        if (segment.empty() || segment == ".") {
            if (slash == std::string::npos) {
                break;
            }
            start = slash + 1;
            continue;
        }

        if (segment == "..") {
            return {};
        }

        segments.push_back(segment);

        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }

    if (segments.empty()) {
        return {};
    }

    std::string result;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) {
            result.push_back('/');
        }
        result.append(segments[i]);
    }
    return result;
}

bool AssetSource::readTextFile(std::string_view virtualPath, std::string &outText, std::string *outError) const
{
    std::vector<uint8_t> bytes;
    if (!readFile(virtualPath, bytes, outError)) {
        return false;
    }

    outText.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    return true;
}

} // namespace kaira::runtime
