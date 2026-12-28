// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/tween.hpp"

#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>
#include <variant>

namespace kaira::runtime
{

namespace
{

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kBackC1 = 1.70158f;
constexpr float kBackC2 = kBackC1 * 1.525f;
constexpr float kBackC3 = kBackC1 + 1.0f;

std::string normalizeEaseName(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    for (const char ch : input) {
        if (ch == '_' || ch == '-' || ch == ' ') {
            continue;
        }
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

float bounceOut(float t)
{
    constexpr float n1 = 7.5625f;
    constexpr float d1 = 2.75f;
    if (t < 1.0f / d1) {
        return n1 * t * t;
    }
    if (t < 2.0f / d1) {
        t -= 1.5f / d1;
        return n1 * t * t + 0.75f;
    }
    if (t < 2.5f / d1) {
        t -= 2.25f / d1;
        return n1 * t * t + 0.9375f;
    }
    t -= 2.625f / d1;
    return n1 * t * t + 0.984375f;
}

float lerpFloat(float a, float b, float t)
{
    return a + (b - a) * t;
}

shared::Vec2 lerpVec2(const shared::Vec2 &a, const shared::Vec2 &b, float t)
{
    return shared::Vec2{
        lerpFloat(a.x, b.x, t),
        lerpFloat(a.y, b.y, t),
    };
}

shared::Vec4 lerpVec4(const shared::Vec4 &a, const shared::Vec4 &b, float t)
{
    return shared::Vec4{
        lerpFloat(a.x, b.x, t),
        lerpFloat(a.y, b.y, t),
        lerpFloat(a.z, b.z, t),
        lerpFloat(a.w, b.w, t),
    };
}

void setScriptPropertyOverride(ScriptComponent &script, std::string_view propName, const shared::OverrideValue &value)
{
    for (auto &existing : script.properties) {
        if (existing.name == propName) {
            existing.value = value;
            return;
        }
    }
    script.properties.push_back(shared::ScriptProperty{std::string(propName), value});
}

bool readPropertyValue(const RuntimeScene &scene, entt::entity entity, std::string_view path, shared::OverrideValue &outValue)
{
    const auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return false;
    }

    if (path == "pos") {
        if (const auto *transform = registry.try_get<TransformComponent>(entity)) {
            outValue = transform->local.position;
            return true;
        }
        return false;
    }
    if (path == "rot") {
        if (const auto *transform = registry.try_get<TransformComponent>(entity)) {
            outValue = transform->local.rotation;
            return true;
        }
        return false;
    }
    if (path == "scale") {
        if (const auto *transform = registry.try_get<TransformComponent>(entity)) {
            outValue = transform->local.scale;
            return true;
        }
        return false;
    }
    if (path == "sprite.color") {
        if (const auto *sprite = registry.try_get<SpriteComponent>(entity)) {
            outValue = sprite->color;
            return true;
        }
        return false;
    }
    if (path.starts_with("script.")) {
        const std::string_view propName = path.substr(7);
        if (propName.empty()) {
            return false;
        }
        if (const auto *script = registry.try_get<ScriptComponent>(entity)) {
            for (const auto &prop : script->properties) {
                if (prop.name == propName) {
                    outValue = prop.value;
                    return true;
                }
            }
        }
        return false;
    }
    return false;
}

void writePropertyValue(RuntimeScene &scene, entt::entity entity, std::string_view path, const shared::OverrideValue &value, ScriptEngine *scripts)
{
    auto &registry = scene.registry();
    if (!registry.valid(entity)) {
        return;
    }

    if (path == "pos") {
        if (const auto *v = std::get_if<shared::Vec2>(&value)) {
            if (auto *transform = registry.try_get<TransformComponent>(entity)) {
                transform->local.position = *v;
            }
        }
        return;
    }
    if (path == "rot") {
        if (const auto *v = std::get_if<float>(&value)) {
            if (auto *transform = registry.try_get<TransformComponent>(entity)) {
                transform->local.rotation = *v;
            }
        }
        return;
    }
    if (path == "scale") {
        if (const auto *v = std::get_if<shared::Vec2>(&value)) {
            if (auto *transform = registry.try_get<TransformComponent>(entity)) {
                transform->local.scale = *v;
            }
        }
        return;
    }
    if (path == "sprite.color") {
        if (const auto *v = std::get_if<shared::Vec4>(&value)) {
            if (auto *sprite = registry.try_get<SpriteComponent>(entity)) {
                sprite->color = *v;
            }
        }
        return;
    }
    if (path.starts_with("script.")) {
        const std::string_view propName = path.substr(7);
        if (propName.empty()) {
            return;
        }
        if (auto *script = registry.try_get<ScriptComponent>(entity)) {
            setScriptPropertyOverride(*script, propName, value);
        }
        if (scripts != nullptr) {
            scripts->setEntityProperty(entity, propName, value);
        }
    }
}

shared::OverrideValue interpolateOverrideValue(const shared::OverrideValue &a, const shared::OverrideValue &b, float t)
{
    if (a.index() != b.index()) {
        return b;
    }
    if (const auto *fa = std::get_if<float>(&a)) {
        return lerpFloat(*fa, std::get<float>(b), t);
    }
    if (const auto *v2a = std::get_if<shared::Vec2>(&a)) {
        return lerpVec2(*v2a, std::get<shared::Vec2>(b), t);
    }
    if (const auto *v4a = std::get_if<shared::Vec4>(&a)) {
        return lerpVec4(*v4a, std::get<shared::Vec4>(b), t);
    }
    return b;
}

} // namespace

float evaluateEase(EaseType ease, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    switch (ease) {
    case EaseType::Linear:
        return t;
    case EaseType::QuadIn:
        return t * t;
    case EaseType::QuadOut:
        return 1.0f - (1.0f - t) * (1.0f - t);
    case EaseType::QuadInOut:
        return t < 0.5f ? 2.0f * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) / 2.0f;
    case EaseType::CubicIn:
        return t * t * t;
    case EaseType::CubicOut:
        return 1.0f - std::pow(1.0f - t, 3.0f);
    case EaseType::CubicInOut:
        return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
    case EaseType::SineIn:
        return 1.0f - std::cos((t * kPi) / 2.0f);
    case EaseType::SineOut:
        return std::sin((t * kPi) / 2.0f);
    case EaseType::SineInOut:
        return -(std::cos(kPi * t) - 1.0f) / 2.0f;
    case EaseType::ExpoIn:
        return t == 0.0f ? 0.0f : std::pow(2.0f, 10.0f * t - 10.0f);
    case EaseType::ExpoOut:
        return t == 1.0f ? 1.0f : 1.0f - std::pow(2.0f, -10.0f * t);
    case EaseType::ExpoInOut:
        if (t == 0.0f || t == 1.0f) {
            return t;
        }
        return t < 0.5f ? std::pow(2.0f, 20.0f * t - 10.0f) / 2.0f : (2.0f - std::pow(2.0f, -20.0f * t + 10.0f)) / 2.0f;
    case EaseType::BackIn:
        return kBackC3 * t * t * t - kBackC1 * t * t;
    case EaseType::BackOut:
        return 1.0f + kBackC3 * std::pow(t - 1.0f, 3.0f) + kBackC1 * std::pow(t - 1.0f, 2.0f);
    case EaseType::BackInOut:
        if (t < 0.5f) {
            return (std::pow(2.0f * t, 2.0f) * ((kBackC2 + 1.0f) * 2.0f * t - kBackC2)) / 2.0f;
        }
        return (std::pow(2.0f * t - 2.0f, 2.0f) * ((kBackC2 + 1.0f) * (t * 2.0f - 2.0f) + kBackC2) + 2.0f) / 2.0f;
    case EaseType::BounceOut:
        return bounceOut(t);
    }
    return t;
}

bool easeTypeFromString(std::string_view name, EaseType &outEase)
{
    const std::string key = normalizeEaseName(name);
    if (key == "linear") {
        outEase = EaseType::Linear;
        return true;
    }
    if (key == "quadin") {
        outEase = EaseType::QuadIn;
        return true;
    }
    if (key == "quadout") {
        outEase = EaseType::QuadOut;
        return true;
    }
    if (key == "quadinout") {
        outEase = EaseType::QuadInOut;
        return true;
    }
    if (key == "cubicin") {
        outEase = EaseType::CubicIn;
        return true;
    }
    if (key == "cubicout") {
        outEase = EaseType::CubicOut;
        return true;
    }
    if (key == "cubicinout") {
        outEase = EaseType::CubicInOut;
        return true;
    }
    if (key == "sinein") {
        outEase = EaseType::SineIn;
        return true;
    }
    if (key == "sineout") {
        outEase = EaseType::SineOut;
        return true;
    }
    if (key == "sineinout") {
        outEase = EaseType::SineInOut;
        return true;
    }
    if (key == "expoin") {
        outEase = EaseType::ExpoIn;
        return true;
    }
    if (key == "expoout") {
        outEase = EaseType::ExpoOut;
        return true;
    }
    if (key == "expoinout") {
        outEase = EaseType::ExpoInOut;
        return true;
    }
    if (key == "backin") {
        outEase = EaseType::BackIn;
        return true;
    }
    if (key == "backout") {
        outEase = EaseType::BackOut;
        return true;
    }
    if (key == "backinout") {
        outEase = EaseType::BackInOut;
        return true;
    }
    if (key == "bounceout") {
        outEase = EaseType::BounceOut;
        return true;
    }
    return false;
}

Tween::Tween(TweenId id)
    : m_id(id)
{
}

Tween &Tween::setEase(EaseType ease)
{
    m_defaultEase = ease;
    return *this;
}

Tween &Tween::parallel()
{
    m_parallelNext = true;
    return *this;
}

Tween &Tween::setLoops(int count)
{
    if (count < 0) {
        m_infiniteLoop = true;
        m_loopsRemaining = 0;
    } else {
        m_infiniteLoop = false;
        m_loopsRemaining = std::max(1, count);
    }
    return *this;
}

Tween &Tween::tweenFloat(float from, float to, double duration, EaseType ease, FloatSetter setter)
{
    Action action;
    action.duration = std::max(0.0, duration);
    action.ease = ease;
    action.onUpdate = [from, to, setter = std::move(setter)](float easedT) {
        if (setter) {
            setter(lerpFloat(from, to, easedT));
        }
    };
    addAction(std::move(action));
    return *this;
}

Tween &Tween::tweenFloat(float from, float to, double duration, FloatSetter setter)
{
    return tweenFloat(from, to, duration, m_defaultEase, std::move(setter));
}

Tween &Tween::tweenVec2(const shared::Vec2 &from, const shared::Vec2 &to, double duration, EaseType ease, Vec2Setter setter)
{
    Action action;
    action.duration = std::max(0.0, duration);
    action.ease = ease;
    action.onUpdate = [from, to, setter = std::move(setter)](float easedT) {
        if (setter) {
            setter(lerpVec2(from, to, easedT));
        }
    };
    addAction(std::move(action));
    return *this;
}

Tween &Tween::tweenVec2(const shared::Vec2 &from, const shared::Vec2 &to, double duration, Vec2Setter setter)
{
    return tweenVec2(from, to, duration, m_defaultEase, std::move(setter));
}

Tween &Tween::tweenVec4(const shared::Vec4 &from, const shared::Vec4 &to, double duration, EaseType ease, Vec4Setter setter)
{
    Action action;
    action.duration = std::max(0.0, duration);
    action.ease = ease;
    action.onUpdate = [from, to, setter = std::move(setter)](float easedT) {
        if (setter) {
            setter(lerpVec4(from, to, easedT));
        }
    };
    addAction(std::move(action));
    return *this;
}

Tween &Tween::tweenVec4(const shared::Vec4 &from, const shared::Vec4 &to, double duration, Vec4Setter setter)
{
    return tweenVec4(from, to, duration, m_defaultEase, std::move(setter));
}

Tween &Tween::tweenProperty(RuntimeScene &scene,
                            entt::entity entity,
                            std::string_view propertyPath,
                            const shared::OverrideValue &targetValue,
                            double duration,
                            EaseType ease,
                            ScriptEngine *scripts)
{
    auto startValue = std::make_shared<shared::OverrideValue>(targetValue);
    std::string path(propertyPath);

    Action action;
    action.duration = std::max(0.0, duration);
    action.ease = ease;
    // capture the starting value lazily so sequential tweens chain from the live state
    action.onStart = [&scene, entity, path, targetValue, startValue]() {
        shared::OverrideValue current;
        if (readPropertyValue(scene, entity, path, current)) {
            *startValue = std::move(current);
        } else {
            *startValue = targetValue;
        }
    };
    action.onUpdate = [&scene, entity, path, targetValue, startValue, scripts](float easedT) {
        const shared::OverrideValue value = interpolateOverrideValue(*startValue, targetValue, easedT);
        writePropertyValue(scene, entity, path, value, scripts);
    };
    addAction(std::move(action));
    return *this;
}

Tween &Tween::tweenProperty(RuntimeScene &scene,
                            entt::entity entity,
                            std::string_view propertyPath,
                            const shared::OverrideValue &targetValue,
                            double duration,
                            ScriptEngine *scripts)
{
    return tweenProperty(scene, entity, propertyPath, targetValue, duration, m_defaultEase, scripts);
}

Tween &Tween::tweenInterval(double duration)
{
    Action action;
    action.duration = std::max(0.0, duration);
    addAction(std::move(action));
    return *this;
}

Tween &Tween::tweenCallback(Callback callback)
{
    Action action;
    action.duration = 0.0;
    action.onStart = std::move(callback);
    addAction(std::move(action));
    return *this;
}

Tween &Tween::onComplete(Callback callback)
{
    if (callback) {
        m_completeCallbacks.push_back(std::move(callback));
    }
    return *this;
}

void Tween::pause()
{
    if (!m_finished && !m_killed) {
        m_paused = true;
    }
}

void Tween::resume()
{
    if (!m_finished && !m_killed) {
        m_paused = false;
    }
}

void Tween::kill()
{
    m_killed = true;
    m_paused = false;
}

void Tween::addAction(Action action)
{
    if (m_parallelNext && !m_steps.empty()) {
        m_steps.back().actions.push_back(std::move(action));
    } else {
        Step step;
        step.actions.push_back(std::move(action));
        m_steps.push_back(std::move(step));
    }
    m_parallelNext = false;
}

void Tween::resetSteps()
{
    m_currentStep = 0;
    for (auto &step : m_steps) {
        for (auto &action : step.actions) {
            action.elapsed = 0.0;
            action.started = false;
            action.finished = false;
        }
    }
}

void Tween::startStep(Step &step)
{
    for (auto &action : step.actions) {
        if (m_killed) {
            return;
        }
        if (!action.started) {
            action.started = true;
            if (action.onStart) {
                action.onStart();
            }
            if (m_killed) {
                return;
            }
            if (action.duration <= 0.0) {
                if (action.onUpdate) {
                    action.onUpdate(evaluateEase(action.ease, 1.0f));
                }
                action.finished = true;
            }
        }
    }
}

void Tween::finishNaturally()
{
    m_finished = true;
    auto callbacks = m_completeCallbacks;
    for (auto &cb : callbacks) {
        if (cb) {
            cb();
        }
    }
}

bool Tween::advance(double deltaTime)
{
    if (m_killed || m_finished) {
        return false;
    }
    if (m_paused) {
        return true;
    }
    if (m_steps.empty()) {
        finishNaturally();
        return false;
    }

    double remaining = std::max(0.0, deltaTime);
    // guard against zero-duration infinite loops hanging the frame
    int zeroDurationGuard = 0;

    while (!m_killed && !m_finished) {
        if (m_currentStep >= m_steps.size()) {
            if (m_infiniteLoop) {
                resetSteps();
                if (++zeroDurationGuard > 8) {
                    return true;
                }
                continue;
            }
            if (m_loopsRemaining > 1) {
                --m_loopsRemaining;
                resetSteps();
                continue;
            }
            finishNaturally();
            return false;
        }

        Step &step = m_steps[m_currentStep];
        startStep(step);
        if (m_killed) {
            return false;
        }

        bool allFinished = true;
        double maxLeftover = remaining;
        double stepRemainingBefore = 0.0;

        for (auto &action : step.actions) {
            if (action.finished) {
                continue;
            }
            const double needed = std::max(0.0, action.duration - action.elapsed);
            stepRemainingBefore = std::max(stepRemainingBefore, needed);
            const double consumed = std::min(remaining, needed);
            action.elapsed += consumed;

            const float normalized = action.duration > 0.0 ? static_cast<float>(action.elapsed / action.duration) : 1.0f;
            if (action.onUpdate) {
                action.onUpdate(evaluateEase(action.ease, normalized));
            }
            if (m_killed) {
                return false;
            }

            if (action.elapsed >= action.duration) {
                action.finished = true;
                const double leftover = remaining - consumed;
                maxLeftover = std::min(maxLeftover, leftover);
            } else {
                allFinished = false;
            }
        }

        if (!allFinished) {
            break;
        }

        remaining = (stepRemainingBefore > 0.0) ? maxLeftover : remaining;
        ++m_currentStep;
    }

    return !m_killed && !m_finished;
}

std::shared_ptr<Tween> TweenManager::createTween()
{
    const TweenId id = m_nextId++;
    auto tween = std::make_shared<Tween>(id);
    m_tweens.emplace(id, tween);
    return tween;
}

std::shared_ptr<Tween> TweenManager::findTween(TweenId id) const
{
    const auto it = m_tweens.find(id);
    if (it == m_tweens.end()) {
        return nullptr;
    }
    return it->second;
}

bool TweenManager::kill(TweenId id)
{
    const auto it = m_tweens.find(id);
    if (it == m_tweens.end()) {
        return false;
    }
    it->second->kill();
    m_tweens.erase(it);
    return true;
}

void TweenManager::update(double deltaTime)
{
    if (m_tweens.empty()) {
        return;
    }

    std::vector<TweenId> snapshot;
    snapshot.reserve(m_tweens.size());
    for (const auto &[id, tween] : m_tweens) {
        (void)tween;
        snapshot.push_back(id);
    }

    for (const TweenId id : snapshot) {
        const auto it = m_tweens.find(id);
        if (it == m_tweens.end()) {
            continue;
        }
        auto tween = it->second;
        if (!tween->advance(deltaTime)) {
            m_tweens.erase(id);
        }
    }
}

void TweenManager::clear()
{
    for (auto &[id, tween] : m_tweens) {
        (void)id;
        tween->kill();
    }
    m_tweens.clear();
}

} // namespace kaira::runtime
