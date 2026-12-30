// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "shader_loader.hpp"

#include "kaira/runtime/resource_manager.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>
#include <vector>

namespace kaira::runtime
{

namespace
{

constexpr uint32_t kSpirvMagic = 0x07230203u;
constexpr size_t kSpirvHeaderBytes = 20;

void setError(std::string *outError, const std::string &message)
{
    if (outError != nullptr) {
        *outError = message;
    }
}

bool readRegularFile(const std::string &path, std::vector<uint8_t> &outBytes, std::string *outError)
{
    std::error_code ec;
    const std::filesystem::path fsPath(path);
    if (!std::filesystem::is_regular_file(fsPath, ec) || ec) {
        setError(outError, "shader file does not exist or is not a regular file: " + path);
        return false;
    }

    std::ifstream file(fsPath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        setError(outError, "failed to open shader file: " + path);
        return false;
    }

    const std::streamsize fileSize = file.tellg();
    if (fileSize <= 0) {
        setError(outError, "shader file is empty or unreadable: " + path);
        return false;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), fileSize)) {
        setError(outError, "failed to read shader file: " + path);
        return false;
    }

    outBytes = std::move(bytes);
    return true;
}

} // namespace

bool parseSpirvBytes(const uint8_t *data, size_t size, ShaderResource &outResource, std::string *outError)
{
    if (data == nullptr || size == 0) {
        setError(outError, "SPIR-V buffer is empty");
        return false;
    }
    if (size < kSpirvHeaderBytes) {
        setError(outError, "SPIR-V buffer is smaller than the 20-byte header");
        return false;
    }
    if ((size % sizeof(uint32_t)) != 0) {
        setError(outError, "SPIR-V buffer size is not a multiple of 4 bytes");
        return false;
    }

    std::vector<uint32_t> words(size / sizeof(uint32_t));
    std::memcpy(words.data(), data, size);

    if (words[0] != kSpirvMagic) {
        setError(outError, "invalid SPIR-V magic number");
        return false;
    }

    outResource.spirvVersion = words[1];
    outResource.generator = words[2];
    outResource.bound = words[3];
    outResource.code = std::move(words);
    return true;
}

bool loadSpirvShader(const std::string &path, ShaderResource &outResource, std::string *outError)
{
    std::vector<uint8_t> bytes;
    if (!readRegularFile(path, bytes, outError)) {
        return false;
    }

    ShaderResource loaded;
    loaded.path = path;
    if (!parseSpirvBytes(bytes.data(), bytes.size(), loaded, outError)) {
        return false;
    }

    outResource = std::move(loaded);
    return true;
}

} // namespace kaira::runtime
