// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "shader_loader.hpp"

#include <kaira/runtime/resource_manager.hpp>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

std::vector<uint32_t> makeSpirvWords(uint32_t version = 0x00010300u, uint32_t generator = 0x000D0001u, uint32_t bound = 12u)
{
    return {
        0x07230203u, // SPIR-V magic number
        version,
        generator,
        bound,
        0u, // schema
        0x00020011u, // OpCapability
        1u, // Shader
    };
}

void writeBytes(const std::filesystem::path &path, const void *data, size_t size)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
}

struct TempFile {
    std::filesystem::path path;

    explicit TempFile(const std::string &name)
        : path(std::filesystem::temp_directory_path() / name)
    {
    }

    ~TempFile()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

void testParseSpirvBytesValidation()
{
    kaira::runtime::ShaderResource res;
    std::string error;

    // empty buffer
    CHECK(!kaira::runtime::parseSpirvBytes(nullptr, 0, res, &error));
    CHECK(!error.empty());

    // shorter than 20-byte header
    const uint8_t shortBytes[16]{};
    error.clear();
    CHECK(!kaira::runtime::parseSpirvBytes(shortBytes, sizeof(shortBytes), res, &error));
    CHECK(!error.empty());

    // not aligned to 4 bytes
    const uint8_t unaligned[22]{};
    error.clear();
    CHECK(!kaira::runtime::parseSpirvBytes(unaligned, sizeof(unaligned), res, &error));
    CHECK(!error.empty());

    // wrong magic number
    std::vector<uint32_t> badMagic = makeSpirvWords();
    badMagic[0] = 0xDEADBEEFu;
    error.clear();
    CHECK(!kaira::runtime::parseSpirvBytes(reinterpret_cast<const uint8_t *>(badMagic.data()), badMagic.size() * sizeof(uint32_t), res, &error));
    CHECK(!error.empty());

    // valid SPIR-V header and words
    const std::vector<uint32_t> valid = makeSpirvWords(0x00010500u, 42u, 19u);
    error.clear();
    CHECK(kaira::runtime::parseSpirvBytes(reinterpret_cast<const uint8_t *>(valid.data()), valid.size() * sizeof(uint32_t), res, &error));
    CHECK(error.empty());
    CHECK(res.spirvVersion == 0x00010500u);
    CHECK(res.generator == 42u);
    CHECK(res.bound == 19u);
    CHECK(res.code == valid);
}

void testResourceManagerShaderLifecycle()
{
    TempFile tmp("kaira_test_shader.spv");
    const std::vector<uint32_t> wordsV1 = makeSpirvWords(0x00010300u, 1u, 10u);
    writeBytes(tmp.path, wordsV1.data(), wordsV1.size() * sizeof(uint32_t));

    kaira::runtime::ResourceManager resources;
    int createCalls = 0;
    int destroyCalls = 0;
    int nextToken = 1;
    resources.setShaderBackend({
        .create =
            [&](kaira::runtime::ShaderResource &resource, std::string *) {
                ++createCalls;
                resource.backend = reinterpret_cast<void *>(static_cast<uintptr_t>(nextToken++));
                return true;
            },
        .destroy =
            [&](kaira::runtime::ShaderResource &resource) {
                ++destroyCalls;
                resource.backend = nullptr;
            },
    });

    std::string error;
    const auto handle = resources.loadShader(tmp.path.string(), &error);
    CHECK(handle.isValid());
    CHECK(error.empty());
    CHECK(createCalls == 1);
    CHECK(destroyCalls == 0);

    // repeated load returns the cached handle without recreating backend state
    const auto handleAgain = resources.loadShader(tmp.path.string(), &error);
    CHECK(handleAgain == handle);
    CHECK(createCalls == 1);

    const auto *res = resources.getShader(handle);
    CHECK(res != nullptr);
    CHECK(res->version == 1);
    CHECK(res->bound == 10u);
    CHECK(res->code == wordsV1);
    CHECK(res->backend != nullptr);

    // reload updates bytecode and increments version while keeping handle alive
    const std::vector<uint32_t> wordsV2 = makeSpirvWords(0x00010400u, 2u, 25u);
    writeBytes(tmp.path, wordsV2.data(), wordsV2.size() * sizeof(uint32_t));
    CHECK(resources.reloadShader(tmp.path.string(), &error));
    CHECK(createCalls == 2);
    CHECK(destroyCalls == 1);

    res = resources.getShader(handle);
    CHECK(res != nullptr);
    CHECK(res->version == 2);
    CHECK(res->spirvVersion == 0x00010400u);
    CHECK(res->bound == 25u);
    CHECK(res->code == wordsV2);

    // unload destroys backend state and invalidates handle
    CHECK(resources.unloadShader(handle));
    CHECK(destroyCalls == 2);
    CHECK(!resources.hasShader(handle));
    CHECK(resources.getShader(handle) == nullptr);

    // clear destroys remaining shaders
    const auto handle2 = resources.loadShader(tmp.path.string(), &error);
    CHECK(handle2.isValid());
    CHECK(createCalls == 3);
    resources.clear();
    CHECK(destroyCalls == 3);
    CHECK(!resources.hasShader(handle2));
}

} // namespace

int main()
{
    testParseSpirvBytesValidation();
    testResourceManagerShaderLifecycle();
    return g_failures == 0 ? 0 : 1;
}
