// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kaira::runtime
{

struct AudioClipResource;

/// validates raw encoded audio bytes with miniaudio and populates `outResource`
bool loadAudioClipFromMemory(std::vector<uint8_t> data, const std::string &sourceName, AudioClipResource &outResource, std::string *outError = nullptr);

/// reads an audio file from `path`, validates it with miniaudio, and populates `outResource`
bool loadAudioClipFromFile(const std::string &path, AudioClipResource &outResource, std::string *outError = nullptr);

} // namespace kaira::runtime
