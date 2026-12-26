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
    ma_sound music{};
    bool musicLoaded = false;

    void uninitMusic()
    {
        if (!musicLoaded) {
            return;
        }
        ma_sound_uninit(&music);
        musicLoaded = false;
    }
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

    m_impl->uninitMusic();
    ma_engine_uninit(&m_impl->engine);
    m_initialized = false;
}

bool AudioEngine::playSound(const std::string &path)
{
    if (!m_initialized || path.empty()) {
        return false;
    }

    const ma_result result = ma_engine_play_sound(&m_impl->engine, path.c_str(), nullptr);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to play sound '%s' (miniaudio error %d)\n", path.c_str(), static_cast<int>(result));
        return false;
    }

    return true;
}

bool AudioEngine::playMusic(const std::string &path, bool loop)
{
    if (!m_initialized || path.empty()) {
        return false;
    }

    m_impl->uninitMusic();

    const ma_result result = ma_sound_init_from_file(&m_impl->engine, path.c_str(), MA_SOUND_FLAG_STREAM, nullptr, nullptr, &m_impl->music);
    if (result != MA_SUCCESS) {
        std::fprintf(stderr, "kaira: failed to load music '%s' (miniaudio error %d)\n", path.c_str(), static_cast<int>(result));
        return false;
    }

    m_impl->musicLoaded = true;
    ma_sound_set_looping(&m_impl->music, loop ? MA_TRUE : MA_FALSE);
    ma_sound_start(&m_impl->music);
    return true;
}

void AudioEngine::stopMusic()
{
    if (!m_initialized || !m_impl) {
        return;
    }

    m_impl->uninitMusic();
}

void AudioEngine::pauseMusic()
{
    if (!m_initialized || !m_impl->musicLoaded) {
        return;
    }

    ma_sound_stop(&m_impl->music);
}

void AudioEngine::resumeMusic()
{
    if (!m_initialized || !m_impl->musicLoaded) {
        return;
    }

    ma_sound_start(&m_impl->music);
}

bool AudioEngine::isMusicPlaying() const
{
    if (!m_initialized || !m_impl->musicLoaded) {
        return false;
    }

    return ma_sound_is_playing(&m_impl->music) == MA_TRUE;
}

} // namespace kaira::runtime
