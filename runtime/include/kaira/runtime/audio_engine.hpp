// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>

namespace kaira::runtime
{

/// manages the runtime audio backend lifecycle (pure C++20, no Qt/KF)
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

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_initialized = false;
};

} // namespace kaira::runtime
