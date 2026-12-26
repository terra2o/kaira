// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <string>

namespace kaira::runtime
{

/// manages the runtime audio backend lifecycle, sound effects, and streaming music (pure C++20, no Qt/KF)
class AudioEngine
{
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine &) = delete;
    AudioEngine &operator=(const AudioEngine &) = delete;

    /// initializes the audio device and mixing engine; returns false on failure
    bool init();
    /// shuts down the audio backend and releases device resources
    void shutdown();

    /// returns true if `init()` succeeded and `shutdown()` has not run
    [[nodiscard]] bool isInitialized() const
    {
        return m_initialized;
    }

    /// plays a one-shot sound effect from a resolved file path; returns false on failure
    bool playSound(const std::string &path);

    /// streams music from a resolved file path, replacing any active track; returns false on failure
    bool playMusic(const std::string &path, bool loop = true);
    /// stops and unloads the active music track
    void stopMusic();
    /// pauses the active music track without unloading it
    void pauseMusic();
    /// resumes the active music track if one is loaded
    void resumeMusic();
    /// returns true if a music track is currently loaded and playing
    [[nodiscard]] bool isMusicPlaying() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_initialized = false;
};

} // namespace kaira::runtime
