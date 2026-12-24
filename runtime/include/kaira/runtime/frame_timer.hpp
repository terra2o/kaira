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

/// accumulator-based fixed-timestep helper for simulation updates separate from rendering
class FixedTimestep
{
public:
    FixedTimestep() = default;

    /// resets the accumulated time and interpolation alpha
    void reset();
    /// adds frame delta time (in seconds) and returns the number of fixed steps to execute
    uint32_t advance(double deltaTime);

    /// returns the fixed step duration in seconds
    [[nodiscard]] double fixedDeltaTime() const
    {
        return m_fixedDeltaTime;
    }
    /// sets the fixed step duration in seconds (ignored if <= 0)
    void setFixedDeltaTime(double seconds);

    /// returns the maximum number of fixed steps executed per frame
    [[nodiscard]] uint32_t maxStepsPerFrame() const
    {
        return m_maxStepsPerFrame;
    }
    /// sets the maximum number of fixed steps executed per frame (ignored if == 0)
    void setMaxStepsPerFrame(uint32_t maxSteps);

    /// returns the unconsumed accumulated time in seconds
    [[nodiscard]] double accumulator() const
    {
        return m_accumulator;
    }
    /// returns the interpolation factor in [0, 1) between the previous and next fixed step
    [[nodiscard]] double interpolationAlpha() const
    {
        return m_alpha;
    }

private:
    double m_fixedDeltaTime = 1.0 / 60.0;
    double m_accumulator = 0.0;
    double m_alpha = 0.0;
    uint32_t m_maxStepsPerFrame = 8;
};

} // namespace kaira::runtime
