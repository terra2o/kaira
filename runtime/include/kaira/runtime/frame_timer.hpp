// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <cstdint>

namespace kaira::runtime
{

/// monotonic frame timer tracking delta time, elapsed time, and smoothed fps
class FrameTimer
{
public:
    using Clock = std::chrono::steady_clock;

    FrameTimer() = default;

    /// resets all counters and timestamps to the current time
    void reset();
    /// advances the timer by one frame and returns the clamped delta time in seconds
    double tick();

    /// returns the last clamped frame duration in seconds
    [[nodiscard]] double deltaTime() const
    {
        return m_deltaTime;
    }
    /// returns the last unclamped frame duration in seconds
    [[nodiscard]] double rawDeltaTime() const
    {
        return m_rawDeltaTime;
    }
    /// returns the last unclamped frame duration in milliseconds
    [[nodiscard]] double frameTimeMs() const
    {
        return m_rawDeltaTime * 1000.0;
    }
    /// returns the maximum allowed clamped delta time in seconds
    [[nodiscard]] double maxDeltaTime() const
    {
        return m_maxDeltaTime;
    }
    /// sets the maximum allowed clamped delta time in seconds (ignored if <= 0)
    void setMaxDeltaTime(double seconds);

    /// returns the total elapsed time since the last reset in seconds
    [[nodiscard]] double elapsedTime() const
    {
        return m_elapsedTime;
    }
    /// returns the total number of ticks recorded since the last reset
    [[nodiscard]] uint64_t frameCount() const
    {
        return m_frameCount;
    }
    /// returns the smoothed frames-per-second estimate
    [[nodiscard]] double fps() const
    {
        return m_fps;
    }

private:
    Clock::time_point m_startTime{};
    Clock::time_point m_lastTime{};
    double m_deltaTime = 0.0;
    double m_rawDeltaTime = 0.0;
    double m_maxDeltaTime = 0.25;
    double m_elapsedTime = 0.0;
    double m_fps = 0.0;
    double m_fpsAccumTime = 0.0;
    uint32_t m_fpsAccumFrames = 0;
    uint64_t m_frameCount = 0;
    bool m_started = false;
};

} // namespace kaira::runtime
