// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace kaira::runtime
{

struct ShaderResource;

/// validates raw SPIR-V bytes and populates `outResource` header metadata and word buffer
bool parseSpirvBytes(const uint8_t *data, size_t size, ShaderResource &outResource, std::string *outError = nullptr);

/// reads a SPIR-V binary file from `path`, validates it, and populates `outResource`
bool loadSpirvShader(const std::string &path, ShaderResource &outResource, std::string *outError = nullptr);

} // namespace kaira::runtime
