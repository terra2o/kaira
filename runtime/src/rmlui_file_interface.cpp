// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "rmlui_file_interface.hpp"

#include "kaira/runtime/resource_manager.hpp"
#include "rmlui_builtin_templates.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace kaira::runtime
{

namespace
{

bool computeSeekOffset(size_t size, size_t current, long offset, int origin, size_t &outOffset)
{
    long long base = 0;
    switch (origin) {
    case SEEK_SET:
        base = 0;
        break;
    case SEEK_CUR:
        base = static_cast<long long>(current);
        break;
    case SEEK_END:
        base = static_cast<long long>(size);
        break;
    default:
        return false;
    }

    const long long target = base + static_cast<long long>(offset);
    if (target < 0 || static_cast<size_t>(target) > size) {
        return false;
    }
    outOffset = static_cast<size_t>(target);
    return true;
}

bool isExistingRegularFile(const std::string &path)
{
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && !ec;
}

} // namespace

void RmlFileInterface::setResourceManager(ResourceManager *resources)
{
    m_resources = resources;
}

Rml::FileHandle RmlFileInterface::registerHandle(OpenHandle handle)
{
    const uint64_t id = m_nextHandle++;
    if (!handle.ownedData.empty()) {
        handle.memory = std::string_view(reinterpret_cast<const char *>(handle.ownedData.data()), handle.ownedData.size());
    }
    auto [it, inserted] = m_handles.emplace(id, std::move(handle));
    (void)inserted;
    if (!it->second.ownedData.empty()) {
        it->second.memory = std::string_view(reinterpret_cast<const char *>(it->second.ownedData.data()), it->second.ownedData.size());
    }
    return static_cast<Rml::FileHandle>(id);
}

RmlFileInterface::OpenHandle *RmlFileInterface::findHandle(Rml::FileHandle file)
{
    const auto it = m_handles.find(static_cast<uint64_t>(file));
    return (it == m_handles.end()) ? nullptr : &it->second;
}

const RmlFileInterface::OpenHandle *RmlFileInterface::findHandle(Rml::FileHandle file) const
{
    const auto it = m_handles.find(static_cast<uint64_t>(file));
    return (it == m_handles.end()) ? nullptr : &it->second;
}

Rml::FileHandle RmlFileInterface::Open(const Rml::String &path)
{
    if (path.empty()) {
        return 0;
    }

    const std::string_view uri(path.data(), path.size());
    if (uri.starts_with(kBuiltinUiTemplatePrefix)) {
        const std::string_view overrideRel = builtinTemplateOverridePath(uri);
        if (!overrideRel.empty() && m_resources != nullptr) {
            if (m_resources->isPacked()) {
                std::vector<uint8_t> bytes;
                if (m_resources->readAssetBytes(overrideRel, bytes)) {
                    OpenHandle handle;
                    handle.ownedData = std::move(bytes);
                    return registerHandle(std::move(handle));
                }
            } else {
                const std::string resolved = m_resources->resolveAssetPath(overrideRel);
                if (isExistingRegularFile(resolved)) {
                    if (std::FILE *fp = std::fopen(resolved.c_str(), "rb")) {
                        return registerHandle(OpenHandle{.file = fp});
                    }
                }
            }
        }

        const std::string_view embedded = lookupBuiltinUiTemplate(uri);
        if (!embedded.empty()) {
            return registerHandle(OpenHandle{.memory = embedded});
        }
        return 0;
    }

    if (m_resources != nullptr && m_resources->isPacked()) {
        std::vector<uint8_t> bytes;
        if (m_resources->readAssetBytes(uri, bytes)) {
            OpenHandle handle;
            handle.ownedData = std::move(bytes);
            return registerHandle(std::move(handle));
        }
        return 0;
    }

    std::FILE *fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        return 0;
    }
    return registerHandle(OpenHandle{.file = fp});
}

void RmlFileInterface::Close(Rml::FileHandle file)
{
    const auto it = m_handles.find(static_cast<uint64_t>(file));
    if (it == m_handles.end()) {
        return;
    }
    if (it->second.file != nullptr) {
        std::fclose(it->second.file);
    }
    m_handles.erase(it);
}

size_t RmlFileInterface::Read(void *buffer, size_t size, Rml::FileHandle file)
{
    OpenHandle *handle = findHandle(file);
    if (handle == nullptr || buffer == nullptr || size == 0) {
        return 0;
    }

    if (handle->file != nullptr) {
        return std::fread(buffer, 1, size, handle->file);
    }

    const size_t remaining = (handle->offset < handle->memory.size()) ? (handle->memory.size() - handle->offset) : 0;
    const size_t toCopy = std::min(size, remaining);
    if (toCopy > 0) {
        std::memcpy(buffer, handle->memory.data() + handle->offset, toCopy);
        handle->offset += toCopy;
    }
    return toCopy;
}

bool RmlFileInterface::Seek(Rml::FileHandle file, long offset, int origin)
{
    OpenHandle *handle = findHandle(file);
    if (handle == nullptr) {
        return false;
    }

    if (handle->file != nullptr) {
        return std::fseek(handle->file, offset, origin) == 0;
    }

    size_t nextOffset = 0;
    if (!computeSeekOffset(handle->memory.size(), handle->offset, offset, origin, nextOffset)) {
        return false;
    }
    handle->offset = nextOffset;
    return true;
}

size_t RmlFileInterface::Tell(Rml::FileHandle file)
{
    const OpenHandle *handle = findHandle(file);
    if (handle == nullptr) {
        return 0;
    }

    if (handle->file != nullptr) {
        const long pos = std::ftell(handle->file);
        return (pos >= 0) ? static_cast<size_t>(pos) : 0;
    }
    return handle->offset;
}

} // namespace kaira::runtime
