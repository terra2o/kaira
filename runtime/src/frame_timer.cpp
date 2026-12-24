// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/frame_timer.hpp"

#include <algorithm>

namespace kaira::runtime
{

namespace
{
constexpr double kFpsSampleWindow = 0.25;
}

void FrameTimer::reset()
{
    const auto now = Clock::now();
    m_startTime = now;
    m_lastTime = now;
    m_deltaTime = 0.0;
    m_rawDeltaTime = 0.0;
    m_elapsedTime = 0.0;
    m_fps = 0.0;
    m_fpsAccumTime = 0.0;
    m_fpsAccumFrames = 0;
    m_frameCount = 0;
    m_started = true;
}

double FrameTimer::tick()
{
    const auto now = Clock::now();
    if (!m_started) {
        m_startTime = now;
        m_lastTime = now;
        m_started = true;
        return 0.0;
    }

    const std::chrono::duration<double> frameDuration = now - m_lastTime;
    const std::chrono::duration<double> totalDuration = now - m_startTime;
    m_lastTime = now;

    m_rawDeltaTime = std::max(0.0, frameDuration.count());
    m_deltaTime = std::min(m_rawDeltaTime, m_maxDeltaTime);
    m_elapsedTime = std::max(0.0, totalDuration.count());
    ++m_frameCount;

    m_fpsAccumTime += m_rawDeltaTime;
    ++m_fpsAccumFrames;
    if (m_fpsAccumTime >= kFpsSampleWindow) {
        m_fps = static_cast<double>(m_fpsAccumFrames) / m_fpsAccumTime;
        m_fpsAccumTime = 0.0;
        m_fpsAccumFrames = 0;
    }

    return m_deltaTime;
}

void FrameTimer::setMaxDeltaTime(double seconds)
{
    if (seconds > 0.0) {
        m_maxDeltaTime = seconds;
    }
}

void FixedTimestep::reset()
{
    m_accumulator = 0.0;
    m_alpha = 0.0;
}

uint32_t FixedTimestep::advance(double deltaTime)
{
    if (deltaTime > 0.0) {
        m_accumulator += deltaTime;
    }

    uint32_t steps = 0;
    while (m_accumulator >= m_fixedDeltaTime && steps < m_maxStepsPerFrame) {
        m_accumulator -= m_fixedDeltaTime;
        ++steps;
    }

    // drop excess backlog after a long stall to avoid a spiral of death
    if (steps == m_maxStepsPerFrame && m_accumulator >= m_fixedDeltaTime) {
        m_accumulator = 0.0;
    }

    m_alpha = m_accumulator / m_fixedDeltaTime;
    return steps;
}

void FixedTimestep::setFixedDeltaTime(double seconds)
{
    if (seconds > 0.0) {
        m_fixedDeltaTime = seconds;
        m_alpha = m_accumulator / m_fixedDeltaTime;
    }
}

void FixedTimestep::setMaxStepsPerFrame(uint32_t maxSteps)
{
    if (maxSteps > 0) {
        m_maxStepsPerFrame = maxSteps;
    }
}

} // namespace kaira::runtime
