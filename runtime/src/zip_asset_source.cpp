// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/zip_asset_source.hpp"

#include <miniz.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_map>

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

struct ZipAssetSource::Impl {
    mutable std::mutex mutex;
    mz_zip_archive archive{};
    bool opened = false;
    std::filesystem::path archivePath;
    std::unordered_map<std::string, mz_uint> entries;
};

ZipAssetSource::ZipAssetSource()
    : m_impl(std::make_unique<Impl>())
{
}

ZipAssetSource::~ZipAssetSource()
{
    close();
}

bool ZipAssetSource::open(const std::filesystem::path &zipPath, std::string *outError)
{
    close();

    std::lock_guard<std::mutex> lock(m_impl->mutex);
    std::memset(&m_impl->archive, 0, sizeof(m_impl->archive));

    if (!mz_zip_reader_init_file(&m_impl->archive, zipPath.string().c_str(), 0)) {
        const mz_zip_error err = mz_zip_get_last_error(&m_impl->archive);
        setError(outError, "failed to open zip archive '" + zipPath.string() + "': " + mz_zip_get_error_string(err));
        return false;
    }

    const mz_uint fileCount = mz_zip_reader_get_num_files(&m_impl->archive);
    m_impl->entries.reserve(fileCount);

    for (mz_uint i = 0; i < fileCount; ++i) {
        if (mz_zip_reader_is_file_a_directory(&m_impl->archive, i)) {
            continue;
        }

        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&m_impl->archive, i, &stat)) {
            continue;
        }

        std::string normalized = normalizeAssetPath(stat.m_filename);
        if (!normalized.empty()) {
            m_impl->entries.emplace(std::move(normalized), i);
        }
    }

    m_impl->archivePath = zipPath;
    m_impl->opened = true;
    return true;
}

void ZipAssetSource::close()
{
    if (!m_impl) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (m_impl->opened) {
        mz_zip_reader_end(&m_impl->archive);
        m_impl->opened = false;
    }
    m_impl->entries.clear();
    m_impl->archivePath.clear();
    std::memset(&m_impl->archive, 0, sizeof(m_impl->archive));
}

bool ZipAssetSource::isOpen() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->opened;
}

const std::filesystem::path &ZipAssetSource::archivePath() const
{
    return m_impl->archivePath;
}

bool ZipAssetSource::exists(std::string_view virtualPath) const
{
    const std::string normalized = normalizeAssetPath(virtualPath);
    if (normalized.empty()) {
        return false;
    }

    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->opened && m_impl->entries.find(normalized) != m_impl->entries.end();
}

bool ZipAssetSource::readFile(std::string_view virtualPath, std::vector<uint8_t> &outData, std::string *outError) const
{
    const std::string normalized = normalizeAssetPath(virtualPath);
    if (normalized.empty()) {
        setError(outError, "invalid asset path: " + std::string(virtualPath));
        return false;
    }

    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (!m_impl->opened) {
        setError(outError, "zip archive is not open");
        return false;
    }

    const auto it = m_impl->entries.find(normalized);
    if (it == m_impl->entries.end()) {
        setError(outError, "asset not found in zip archive: " + normalized);
        return false;
    }

    mz_zip_archive_file_stat stat{};
    if (!mz_zip_reader_file_stat(&m_impl->archive, it->second, &stat)) {
        const mz_zip_error err = mz_zip_get_last_error(&m_impl->archive);
        setError(outError, "failed to stat zip entry '" + normalized + "': " + mz_zip_get_error_string(err));
        return false;
    }

    outData.resize(static_cast<std::size_t>(stat.m_uncomp_size));
    if (!outData.empty() && !mz_zip_reader_extract_to_mem(&m_impl->archive, it->second, outData.data(), outData.size(), 0)) {
        const mz_zip_error err = mz_zip_get_last_error(&m_impl->archive);
        outData.clear();
        setError(outError, "failed to extract zip entry '" + normalized + "': " + mz_zip_get_error_string(err));
        return false;
    }

    return true;
}

std::vector<std::string> ZipAssetSource::listFiles(std::string_view directory) const
{
    std::vector<std::string> results;

    std::string prefix;
    if (!directory.empty()) {
        prefix = normalizeAssetPath(directory);
        if (prefix.empty()) {
            return results;
        }
        prefix.push_back('/');
    }

    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (!m_impl->opened) {
        return results;
    }

    for (const auto &[path, index] : m_impl->entries) {
        (void)index;
        if (prefix.empty() || path.starts_with(prefix)) {
            results.push_back(path);
        }
    }

    std::sort(results.begin(), results.end());
    return results;
}

bool ZipAssetSource::isPacked() const
{
    return true;
}

} // namespace kaira::runtime
