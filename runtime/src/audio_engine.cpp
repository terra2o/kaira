// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/audio_engine.hpp"

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <cstdio>

namespace kaira::runtime
{

struct AudioEngine::Impl {
    ma_engine engine{};
};

AudioEngine::AudioEngine()
    : m_impl(std::make_unique<Impl>())
{
}

AudioEngine::~AudioEngine()
{
    shutdown();
}

bool AudioEngine::init()
{
    if (m_initialized) {
        return true;
    }

    const ma_result result = ma_engine_init(nullptr, &m_impl->engine);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to initialize audio engine (miniaudio error %d)\n", static_cast<int>(result));
        return false;
    }

    m_initialized = true;
    return true;
}

void AudioEngine::shutdown()
{
    if (!m_initialized || !m_impl) {
        return;
    }

    ma_engine_uninit(&m_impl->engine);
    m_initialized = false;
}

} // namespace kaira::runtime
