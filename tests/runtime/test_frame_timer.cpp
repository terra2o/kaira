// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/frame_timer.hpp>

#include <cmath>
#include <iostream>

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

bool approxEqual(double a, double b, double eps = 1e-6)
{
    return std::fabs(a - b) <= eps;
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testFixedTimestepAccumulation()
{
    kaira::runtime::FixedTimestep step;
    step.setFixedDeltaTime(1.0 / 60.0);
    step.setMaxStepsPerFrame(8);

    CHECK(step.advance(0.01) == 0);
    CHECK(approxEqual(step.accumulator(), 0.01));
    CHECK(step.interpolationAlpha() >= 0.0 && step.interpolationAlpha() < 1.0);

    CHECK(step.advance(0.01) == 1);
    CHECK(step.advance(0.05) >= 2);
}

void testFixedTimestepClampAndReset()
{
    kaira::runtime::FixedTimestep step;
    step.setFixedDeltaTime(0.01);
    step.setMaxStepsPerFrame(3);

    // large delta is clamped to maxStepsPerFrame
    CHECK(step.advance(1.0) == 3);

    // invalid settings are ignored
    step.setFixedDeltaTime(-1.0);
    CHECK(approxEqual(step.fixedDeltaTime(), 0.01));
    step.setMaxStepsPerFrame(0);
    CHECK(step.maxStepsPerFrame() == 3);

    step.reset();
    CHECK(approxEqual(step.accumulator(), 0.0));
    CHECK(approxEqual(step.interpolationAlpha(), 0.0));
}

void testFrameTimerBasic()
{
    kaira::runtime::FrameTimer timer;
    timer.setMaxDeltaTime(0.1);
    CHECK(approxEqual(timer.maxDeltaTime(), 0.1));

    // invalid max delta is ignored
    timer.setMaxDeltaTime(0.0);
    CHECK(approxEqual(timer.maxDeltaTime(), 0.1));

    timer.reset();
    CHECK(timer.frameCount() == 0);
    CHECK(approxEqual(timer.elapsedTime(), 0.0));

    const double dt1 = timer.tick();
    CHECK(dt1 >= 0.0 && dt1 <= 0.1);
    CHECK(timer.frameCount() == 1);
}

} // namespace

int main()
{
    testFixedTimestepAccumulation();
    testFixedTimestepClampAndReset();
    testFrameTimerBasic();
    return g_failures == 0 ? 0 : 1;
}
