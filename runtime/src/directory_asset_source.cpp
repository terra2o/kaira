// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/directory_asset_source.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>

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

} // namespace

DirectoryAssetSource::DirectoryAssetSource(std::filesystem::path root)
    : m_root(root.empty() ? std::filesystem::path{} : std::move(root).lexically_normal())
{
}

const std::filesystem::path &DirectoryAssetSource::root() const
{
    return m_root;
}

bool DirectoryAssetSource::resolvePath(std::string_view virtualPath, std::filesystem::path &outPath) const
{
    if (m_root.empty()) {
        return false;
    }

    const std::string normalized = normalizeAssetPath(virtualPath);
    if (normalized.empty()) {
        return false;
    }

    outPath = (m_root / normalized).lexically_normal();
    return true;
}

bool DirectoryAssetSource::exists(std::string_view virtualPath) const
{
    std::filesystem::path fullPath;
    if (!resolvePath(virtualPath, fullPath)) {
        return false;
    }

    std::error_code ec;
    return std::filesystem::is_regular_file(fullPath, ec) && !ec;
}

bool DirectoryAssetSource::readFile(std::string_view virtualPath, std::vector<uint8_t> &outData, std::string *outError) const
{
    std::filesystem::path fullPath;
    if (!resolvePath(virtualPath, fullPath)) {
        setError(outError, "invalid asset path: " + std::string(virtualPath));
        return false;
    }

    std::ifstream in(fullPath, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        setError(outError, "failed to open asset file: " + fullPath.string());
        return false;
    }

    const std::streampos endPos = in.tellg();
    if (endPos < 0) {
        setError(outError, "failed to determine asset file size: " + fullPath.string());
        return false;
    }

    const std::size_t size = static_cast<std::size_t>(endPos);
    outData.resize(size);
    in.seekg(0, std::ios::beg);
    if (size > 0 && !in.read(reinterpret_cast<char *>(outData.data()), static_cast<std::streamsize>(size))) {
        outData.clear();
        setError(outError, "failed to read asset file: " + fullPath.string());
        return false;
    }

    return true;
}

std::vector<std::string> DirectoryAssetSource::listFiles(std::string_view directory) const
{
    std::vector<std::string> results;
    if (m_root.empty()) {
        return results;
    }

    std::filesystem::path baseDir = m_root;
    if (!directory.empty()) {
        const std::string normalizedDir = normalizeAssetPath(directory);
        if (normalizedDir.empty()) {
            return results;
        }
        baseDir = (m_root / normalizedDir).lexically_normal();
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(baseDir, ec) || ec) {
        return results;
    }

    for (const auto &entry : std::filesystem::recursive_directory_iterator(baseDir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) {
            break;
        }
        std::error_code statusEc;
        if (!entry.is_regular_file(statusEc) || statusEc) {
            continue;
        }
        const std::filesystem::path rel = std::filesystem::relative(entry.path(), m_root, statusEc);
        if (statusEc) {
            continue;
        }
        std::string normalized = normalizeAssetPath(rel.generic_string());
        if (!normalized.empty()) {
            results.push_back(std::move(normalized));
        }
    }

    std::sort(results.begin(), results.end());
    return results;
}

bool DirectoryAssetSource::isPacked() const
{
    return false;
}

} // namespace kaira::runtime
