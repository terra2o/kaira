// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <RmlUi/Core/FileInterface.h>

#include <cstdint>
#include <cstdio>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kaira::runtime
{

class ResourceManager;

/// RmlUi file interface serving embedded `?kaira/templates/...` files with optional project overrides
class RmlFileInterface final : public Rml::FileInterface
{
public:
    void setResourceManager(ResourceManager *resources);

    Rml::FileHandle Open(const Rml::String &path) override;
    void Close(Rml::FileHandle file) override;
    size_t Read(void *buffer, size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    size_t Tell(Rml::FileHandle file) override;

private:
    struct OpenHandle {
        std::FILE *file = nullptr;
        std::string_view memory;
        std::vector<uint8_t> ownedData;
        size_t offset = 0;
    };

    Rml::FileHandle registerHandle(OpenHandle handle);
    OpenHandle *findHandle(Rml::FileHandle file);
    const OpenHandle *findHandle(Rml::FileHandle file) const;

    ResourceManager *m_resources = nullptr;
    uint64_t m_nextHandle = 1;
    std::unordered_map<uint64_t, OpenHandle> m_handles;
};

} // namespace kaira::runtime
