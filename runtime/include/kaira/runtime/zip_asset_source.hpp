// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/asset_source.hpp"

#include <filesystem>
#include <memory>

namespace kaira::runtime
{

/// asset source backed by a ZIP archive read through vendored miniz
class ZipAssetSource final : public AssetSource
{
public:
    ZipAssetSource();
    ~ZipAssetSource() override;

    ZipAssetSource(const ZipAssetSource &) = delete;
    ZipAssetSource &operator=(const ZipAssetSource &) = delete;

    /// opens the ZIP archive at `zipPath` and indexes all file entries
    bool open(const std::filesystem::path &zipPath, std::string *outError = nullptr);

    /// closes the active archive and clears the entry index
    void close();

    /// returns true when a ZIP archive is currently open
    [[nodiscard]] bool isOpen() const;

    /// returns the path of the opened archive, or empty when closed
    [[nodiscard]] const std::filesystem::path &archivePath() const;

    [[nodiscard]] bool exists(std::string_view virtualPath) const override;
    bool readFile(std::string_view virtualPath, std::vector<uint8_t> &outData, std::string *outError = nullptr) const override;
    [[nodiscard]] std::vector<std::string> listFiles(std::string_view directory = {}) const override;
    [[nodiscard]] bool isPacked() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kaira::runtime
