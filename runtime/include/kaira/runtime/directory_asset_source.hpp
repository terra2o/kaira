// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/asset_source.hpp"

#include <filesystem>

namespace kaira::runtime
{

/// asset source backed by a loose directory on the local filesystem
class DirectoryAssetSource final : public AssetSource
{
public:
    /// constructs a directory source rooted at `root`
    explicit DirectoryAssetSource(std::filesystem::path root);

    /// returns the configured root directory
    [[nodiscard]] const std::filesystem::path &root() const;

    [[nodiscard]] bool exists(std::string_view virtualPath) const override;
    bool readFile(std::string_view virtualPath, std::vector<uint8_t> &outData, std::string *outError = nullptr) const override;
    [[nodiscard]] std::vector<std::string> listFiles(std::string_view directory = {}) const override;
    [[nodiscard]] bool isPacked() const override;

private:
    bool resolvePath(std::string_view virtualPath, std::filesystem::path &outPath) const;

    std::filesystem::path m_root;
};

} // namespace kaira::runtime
