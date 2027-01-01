// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/components.hpp"
#include "kaira/shared/math.hpp"

#include <entt.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kaira::runtime
{

class RuntimeScene;
class ScriptEngine;

/// unique identifier assigned to a tween owned by `TweenManager`
using TweenId = std::uint64_t;
/// sentinel representing no tween
inline constexpr TweenId kInvalidTweenId = 0;

/// easing curves supported by `Tween`
enum class EaseType {
    Linear,
    QuadIn,
    QuadOut,
    QuadInOut,
    CubicIn,
    CubicOut,
    CubicInOut,
    SineIn,
    SineOut,
    SineInOut,
    ExpoIn,
    ExpoOut,
    ExpoInOut,
    BackIn,
    BackOut,
    BackInOut,
    BounceOut,
};

/// evaluates `ease` at normalized progress `t` (clamped to `[0, 1]`)
[[nodiscard]] float evaluateEase(EaseType ease, float t);

/// parses an easing name (e.g. `"quad_out"`, `"quadOut"`, `"linear"`) into `outEase`
[[nodiscard]] bool easeTypeFromString(std::string_view name, EaseType &outEase);

/// sequences sequential and parallel tween actions with easing and callbacks
class Tween
{
public:
    using FloatSetter = std::function<void(float)>;
    using Vec2Setter = std::function<void(const shared::Vec2 &)>;
    using Vec4Setter = std::function<void(const shared::Vec4 &)>;
    using Callback = std::function<void()>;

    explicit Tween(TweenId id);

    /// returns the unique identifier for this tween
    [[nodiscard]] TweenId id() const
    {
        return m_id;
    }

    /// sets the default easing curve used by subsequent actions when none is specified
    Tween &setEase(EaseType ease);
    /// makes the next added action run in parallel with the previous step
    Tween &parallel();
    /// sets loop count (`<= 1` plays once except negative values which loop infinitely)
    Tween &setLoops(int count);

    /// appends a float value tween from `from` to `to` over `duration` seconds
    Tween &tweenFloat(float from, float to, double duration, EaseType ease, FloatSetter setter);
    /// appends a float value tween using the current default easing curve
    Tween &tweenFloat(float from, float to, double duration, FloatSetter setter);

    /// appends a 2D vector tween from `from` to `to` over `duration` seconds
    Tween &tweenVec2(const shared::Vec2 &from, const shared::Vec2 &to, double duration, EaseType ease, Vec2Setter setter);
    /// appends a 2D vector tween using the current default easing curve
    Tween &tweenVec2(const shared::Vec2 &from, const shared::Vec2 &to, double duration, Vec2Setter setter);

    /// appends a 4D vector/color tween from `from` to `to` over `duration` seconds
    Tween &tweenVec4(const shared::Vec4 &from, const shared::Vec4 &to, double duration, EaseType ease, Vec4Setter setter);
    /// appends a 4D vector/color tween using the current default easing curve
    Tween &tweenVec4(const shared::Vec4 &from, const shared::Vec4 &to, double duration, Vec4Setter setter);

    /// appends a property tween on `entity` (`"pos"`, `"rot"`, `"scale"`, `"sprite.color"`, or `"script.<prop>"`).
    /// caller must clear or destroy this tween (via `TweenManager::clear()`) before `scene` or `scripts` is destroyed or replaced
    Tween &tweenProperty(RuntimeScene &scene,
                         entt::entity entity,
                         std::string_view propertyPath,
                         const shared::OverrideValue &targetValue,
                         double duration,
                         EaseType ease,
                         ScriptEngine *scripts = nullptr);
    /// appends a property tween using the current default easing curve
    Tween &tweenProperty(RuntimeScene &scene,
                         entt::entity entity,
                         std::string_view propertyPath,
                         const shared::OverrideValue &targetValue,
                         double duration,
                         ScriptEngine *scripts = nullptr);

    /// appends a delay step lasting `duration` seconds
    Tween &tweenInterval(double duration);
    /// appends an instant callback invoked when this step starts
    Tween &tweenCallback(Callback callback);

    /// registers a callback fired when the tween finishes naturally (not when killed)
    Tween &onComplete(Callback callback);

    /// pauses playback while keeping current step progress
    void pause();
    /// resumes playback after `pause()`
    void resume();
    /// stops playback immediately without firing `onComplete`
    void kill();

    /// returns true while the tween is active and not paused
    [[nodiscard]] bool isRunning() const
    {
        return !m_paused && !m_finished && !m_killed;
    }
    /// returns true when paused and not finished or killed
    [[nodiscard]] bool isPaused() const
    {
        return m_paused && !m_finished && !m_killed;
    }
    /// returns true once all steps and finite loops completed naturally
    [[nodiscard]] bool isFinished() const
    {
        return m_finished;
    }
    /// returns true after `kill()` has been called
    [[nodiscard]] bool isKilled() const
    {
        return m_killed;
    }

    /// advances the tween by `deltaTime` seconds; returns true when it is still alive
    bool advance(double deltaTime);

private:
    struct Action {
        double duration = 0.0;
        double elapsed = 0.0;
        EaseType ease = EaseType::Linear;
        bool started = false;
        bool finished = false;
        std::function<void()> onStart;
        std::function<void(float easedT)> onUpdate;
    };

    struct Step {
        std::vector<Action> actions;
    };

    void addAction(Action action);
    void resetSteps();
    void startStep(Step &step);
    void finishNaturally();

    TweenId m_id = kInvalidTweenId;
    EaseType m_defaultEase = EaseType::Linear;
    bool m_parallelNext = false;
    int m_loopsRemaining = 1;
    bool m_infiniteLoop = false;
    bool m_paused = false;
    bool m_finished = false;
    bool m_killed = false;
    std::size_t m_currentStep = 0;
    std::vector<Step> m_steps;
    std::vector<Callback> m_completeCallbacks;
};

/// owns and ticks active `Tween` instances
class TweenManager
{
public:
    /// creates a new active tween and returns its shared handle
    std::shared_ptr<Tween> createTween();
    /// looks up an active tween by ID, returning `nullptr` if missing
    [[nodiscard]] std::shared_ptr<Tween> findTween(TweenId id) const;
    /// kills and removes the tween with `id`; returns true if found
    bool kill(TweenId id);
    /// advances all active tweens by `deltaTime` seconds and removes finished or killed ones
    void update(double deltaTime);
    /// destroys all active tweens immediately without firing completion callbacks.
    /// must be called before tearing down any `RuntimeScene` or `ScriptEngine` referenced by `tweenProperty()`
    void clear();
    /// returns the number of currently tracked tweens
    [[nodiscard]] std::size_t activeCount() const
    {
        return m_tweens.size();
    }

private:
    TweenId m_nextId = 1;
    std::unordered_map<TweenId, std::shared_ptr<Tween>> m_tweens;
};

} // namespace kaira::runtime
