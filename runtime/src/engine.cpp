// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/engine.hpp"
#include "input_state.hpp"
#include "kaira/runtime/property_animation.hpp"
#include "kaira/runtime/sprite_animation.hpp"
#include "vulkan_renderer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace kaira::runtime
{

struct Engine::Impl {
    SDL_Window *window = nullptr;
    bool ownsSdl = false;
    RuntimeScene runtimeScene;
    VulkanRenderer renderer;
    ResourceManager resources;
    AudioEngine audio;
    PhysicsWorld2D physics;
    CollisionDebugOptions collisionDebugOptions;
    SignalDispatcher signals;
    TweenManager tweens;
    ScriptEngine scripts;
    bool scriptsEnabled = true;
    FrameTimer frameTimer;
    FixedTimestep fixedTimestep;
    InputState inputState;
    Input input{&inputState};
    UpdateCallback updateCallback;
    FixedUpdateCallback fixedUpdateCallback;
    RenderCallback renderCallback;
    bool tickedThisFrame = false;
};

Engine::Engine()
    : m_impl(std::make_unique<Impl>())
{
}

Engine::~Engine()
{
    shutdown();
}

bool Engine::init(const char *title, int width, int height)
{
    if (m_initialized) {
        return true;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        SDL_Log("failed to initialize SDL3: %s", SDL_GetError());
        return false;
    }

    m_impl->window = SDL_CreateWindow(title, width, height, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!m_impl->window) {
        SDL_Log("failed to create SDL3 Vulkan window: %s", SDL_GetError());
        SDL_Quit();
        return false;
    }

    if (!m_impl->renderer.init(m_impl->window)) {
        m_impl->physics.shutdown();
        m_impl->audio.shutdown();
        m_impl->resources.clear();
        m_impl->resources.setTextureBackend({});
        m_impl->renderer.shutdown();
        SDL_DestroyWindow(m_impl->window);
        m_impl->window = nullptr;
        SDL_Quit();
        return false;
    }

    m_impl->ownsSdl = true;
    m_initialized = true;
    m_impl->renderer.setScene(&m_impl->runtimeScene);
    m_impl->renderer.setResourceManager(&m_impl->resources);
    m_impl->resources.setTextureBackend({
        .load =
            [this](const std::string &path, shared::TextureFilter filter, TextureResource &outResource, std::string *outError) {
                VulkanTexture *texture = m_impl->renderer.loadTexture(path, filter);
                if (!texture) {
                    if (outError) {
                        *outError = "failed to load texture: " + path;
                    }
                    return false;
                }
                outResource.width = texture->width;
                outResource.height = texture->height;
                outResource.backend = texture;
                return true;
            },
        .destroy =
            [this](TextureResource &resource) {
                m_impl->renderer.destroyLoadedTexture(static_cast<VulkanTexture *>(resource.backend));
            },
    });
    m_impl->frameTimer.reset();
    m_impl->fixedTimestep.reset();
    m_impl->inputState.reset();
    m_impl->inputState.openExistingGamepads();
    SDL_StartTextInput(m_impl->window);
    m_impl->tickedThisFrame = false;
    // soft-fail audio init so headless or no-audio environments still run
    if (!m_impl->audio.init()) {
        SDL_Log("audio backend unavailable; continuing without audio");
    }
    m_impl->physics.init();
    m_impl->scripts.init();
    m_impl->scripts.setInput(&m_impl->input);
    m_impl->scripts.setPhysics(&m_impl->physics);
    m_impl->scripts.setSignalDispatcher(&m_impl->signals);
    m_impl->scripts.setTweenManager(&m_impl->tweens);
    bindSensorSignals();
    return true;
}

bool Engine::initEmbedded(const NativeWindowHandle &handle)
{
    if (m_initialized) {
        return true;
    }

    if (handle.system == NativeWindowSystem::None) {
        return false;
    }

    if (!m_impl->renderer.init(handle)) {
        m_impl->physics.shutdown();
        m_impl->audio.shutdown();
        m_impl->resources.clear();
        m_impl->resources.setTextureBackend({});
        m_impl->renderer.shutdown();
        return false;
    }

    m_impl->ownsSdl = false;
    m_initialized = true;
    m_impl->renderer.setScene(&m_impl->runtimeScene);
    m_impl->renderer.setResourceManager(&m_impl->resources);
    m_impl->resources.setTextureBackend({
        .load =
            [this](const std::string &path, shared::TextureFilter filter, TextureResource &outResource, std::string *outError) {
                VulkanTexture *texture = m_impl->renderer.loadTexture(path, filter);
                if (!texture) {
                    if (outError) {
                        *outError = "failed to load texture: " + path;
                    }
                    return false;
                }
                outResource.width = texture->width;
                outResource.height = texture->height;
                outResource.backend = texture;
                return true;
            },
        .destroy =
            [this](TextureResource &resource) {
                m_impl->renderer.destroyLoadedTexture(static_cast<VulkanTexture *>(resource.backend));
            },
    });
    m_impl->frameTimer.reset();
    m_impl->fixedTimestep.reset();
    m_impl->inputState.reset();
    m_impl->tickedThisFrame = false;
    if (!m_impl->audio.init()) {
        SDL_Log("audio backend unavailable; continuing without audio");
    }
    m_impl->physics.init();
    m_impl->scripts.init();
    m_impl->scripts.setInput(&m_impl->input);
    m_impl->scripts.setPhysics(&m_impl->physics);
    m_impl->scripts.setSignalDispatcher(&m_impl->signals);
    m_impl->scripts.setTweenManager(&m_impl->tweens);
    bindSensorSignals();
    return true;
}

namespace
{

entt::entity resolvePhysicsOwner(RuntimeScene &scene, entt::entity entity)
{
    auto &registry = scene.registry();
    entt::entity current = entity;
    for (int depth = 0; depth < 32 && current != entt::null && registry.valid(current); ++depth) {
        if (registry.any_of<Area2DComponent, CharacterBody2DComponent, RigidBody2DComponent, StaticBody2DComponent, AnimatableBody2DComponent>(current)) {
            return current;
        }
        const auto *hierarchy = registry.try_get<HierarchyComponent>(current);
        if (!hierarchy || hierarchy->parent == shared::kInvalidEntityId) {
            break;
        }
        current = scene.findEntity(hierarchy->parent);
    }
    return entity;
}

void emitSensorSignal(RuntimeScene &scene, SignalDispatcher &signals, const CollisionEvent2D &ev, bool isBegin)
{
    const entt::entity rawArea = scene.findEntity(ev.entityA);
    const entt::entity rawVisitor = scene.findEntity(ev.entityB);
    if (rawArea == entt::null || rawVisitor == entt::null) {
        return;
    }

    const entt::entity areaOwner = resolvePhysicsOwner(scene, rawArea);
    const entt::entity visitorOwner = resolvePhysicsOwner(scene, rawVisitor);

    const auto *areaId = scene.registry().try_get<IdComponent>(areaOwner);
    const auto *visitorId = scene.registry().try_get<IdComponent>(visitorOwner);
    if (!areaId || !visitorId) {
        return;
    }

    const bool visitorIsArea = scene.registry().all_of<Area2DComponent>(visitorOwner);
    const char *signalName = visitorIsArea ? (isBegin ? "area_entered" : "area_exited") : (isBegin ? "body_entered" : "body_exited");
    const SignalArg arg = SignalEntityRef{visitorId->id};
    signals.emitSignal(areaId->id, signalName, std::span<const SignalArg>(&arg, 1));
}

} // namespace

void Engine::bindSensorSignals()
{
    m_impl->physics.setSensorBeginCallback([this](const CollisionEvent2D &ev) {
        if (m_impl->scriptsEnabled && ev.isSensor) {
            emitSensorSignal(m_impl->runtimeScene, m_impl->signals, ev, true);
        }
    });
    m_impl->physics.setSensorEndCallback([this](const CollisionEvent2D &ev) {
        if (m_impl->scriptsEnabled && ev.isSensor) {
            emitSensorSignal(m_impl->runtimeScene, m_impl->signals, ev, false);
        }
    });
}

void Engine::resize(uint32_t width, uint32_t height)
{
    if (m_initialized) {
        m_impl->renderer.setSize(width, height);
    }
}

shared::Camera2D &Engine::camera()
{
    return m_impl->renderer.camera();
}

const shared::Camera2D &Engine::camera() const
{
    return m_impl->renderer.camera();
}

void Engine::setCamera(const shared::Camera2D &camera)
{
    m_impl->renderer.setCamera(camera);
}

void Engine::setUseSceneCamera(bool enabled)
{
    m_impl->renderer.setUseSceneCamera(enabled);
}

bool Engine::useSceneCamera() const
{
    return m_impl->renderer.useSceneCamera();
}

namespace
{
void startSceneAudioSources(const RuntimeScene &scene, const ResourceManager &resources, AudioEngine &audio)
{
    if (!audio.isInitialized()) {
        return;
    }
    const auto view = scene.registry().view<AudioSourceComponent>();
    for (const entt::entity entity : view) {
        const auto &source = view.get<AudioSourceComponent>(entity);
        if (source.playOnStart && !source.audioPath.empty()) {
            const std::string resolvedPath = resources.resolveAssetPath(source.audioPath);
            audio.playSource(resolvedPath, source.volume, source.pitch, source.loop);
        }
    }
}
} // namespace

bool Engine::loadScene(const std::string &path, std::string *outError)
{
    m_impl->scripts.clearScene();
    m_impl->tweens.clear();
    m_impl->physics.clearBodies();
    m_impl->audio.stopAllSources();
    m_impl->audio.stopMusic();
    const bool ok = m_impl->runtimeScene.loadFromFile(path, outError);
    if (ok && m_impl->scriptsEnabled) {
        m_impl->physics.syncFromScene(m_impl->runtimeScene, &m_impl->resources);
        initializeSpriteAnimations(m_impl->runtimeScene);
        m_impl->scripts.bindScene(m_impl->runtimeScene);
        initializePropertyAnimations(m_impl->runtimeScene, &m_impl->scripts);
        startSceneAudioSources(m_impl->runtimeScene, m_impl->resources, m_impl->audio);
    }
    return ok;
}

bool Engine::instantiateScene(const shared::Scene &scene)
{
    m_impl->scripts.clearScene();
    m_impl->tweens.clear();
    m_impl->physics.clearBodies();
    m_impl->audio.stopAllSources();
    m_impl->audio.stopMusic();
    const bool ok = m_impl->runtimeScene.instantiate(scene);
    if (ok && m_impl->scriptsEnabled) {
        m_impl->physics.syncFromScene(m_impl->runtimeScene, &m_impl->resources);
        initializeSpriteAnimations(m_impl->runtimeScene);
        m_impl->scripts.bindScene(m_impl->runtimeScene);
        initializePropertyAnimations(m_impl->runtimeScene, &m_impl->scripts);
        startSceneAudioSources(m_impl->runtimeScene, m_impl->resources, m_impl->audio);
    }
    return ok;
}

RuntimeScene &Engine::runtimeScene()
{
    return m_impl->runtimeScene;
}

const RuntimeScene &Engine::runtimeScene() const
{
    return m_impl->runtimeScene;
}

ResourceManager &Engine::resources()
{
    return m_impl->resources;
}

const ResourceManager &Engine::resources() const
{
    return m_impl->resources;
}

AudioEngine &Engine::audio()
{
    return m_impl->audio;
}

const AudioEngine &Engine::audio() const
{
    return m_impl->audio;
}

PhysicsWorld2D &Engine::physics()
{
    return m_impl->physics;
}

const PhysicsWorld2D &Engine::physics() const
{
    return m_impl->physics;
}

ScriptEngine &Engine::scripts()
{
    return m_impl->scripts;
}

const ScriptEngine &Engine::scripts() const
{
    return m_impl->scripts;
}

SignalDispatcher &Engine::signalDispatcher()
{
    return m_impl->signals;
}

const SignalDispatcher &Engine::signalDispatcher() const
{
    return m_impl->signals;
}

TweenManager &Engine::tweens()
{
    return m_impl->tweens;
}

const TweenManager &Engine::tweens() const
{
    return m_impl->tweens;
}

void Engine::setScriptsEnabled(bool enabled)
{
    if (m_impl->scriptsEnabled == enabled) {
        return;
    }
    m_impl->scriptsEnabled = enabled;
    if (!enabled) {
        m_impl->scripts.clearScene();
    }
}

bool Engine::scriptsEnabled() const
{
    return m_impl->scriptsEnabled;
}

bool Engine::pollEvents()
{
    m_impl->inputState.beginFrame();

    if (!m_impl->ownsSdl) {
        return true;
    }

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
        }
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            m_impl->renderer.onResize();
            continue;
        }
        m_impl->inputState.handleEvent(event);
    }
    return true;
}

uint32_t Engine::update()
{
    if (!m_initialized) {
        return 0;
    }

    const double dt = m_impl->frameTimer.tick();
    m_impl->tickedThisFrame = true;

    const uint32_t steps = m_impl->fixedTimestep.advance(dt);
    const double fixedDt = m_impl->fixedTimestep.fixedDeltaTime();
    for (uint32_t i = 0; i < steps; ++i) {
        m_impl->runtimeScene.updateWorldTransforms();
        m_impl->physics.syncAnimatableBodies(m_impl->runtimeScene);
        m_impl->physics.step(static_cast<float>(fixedDt));
        m_impl->physics.syncToScene(m_impl->runtimeScene);
        if (m_impl->scriptsEnabled) {
            m_impl->scripts.fixedUpdate(fixedDt);
        }
        if (m_impl->fixedUpdateCallback) {
            m_impl->fixedUpdateCallback(fixedDt);
        }
    }
    if (m_impl->scriptsEnabled) {
        m_impl->scripts.update(dt);
        updateSpriteAnimations(m_impl->runtimeScene, dt, &m_impl->signals);
        updatePropertyAnimations(m_impl->runtimeScene, dt, &m_impl->scripts, &m_impl->signals);
        m_impl->tweens.update(dt);
    }
    if (m_impl->updateCallback) {
        m_impl->updateCallback(dt);
    }
    m_impl->runtimeScene.updateWorldTransforms();
    m_impl->physics.syncAnimatableBodies(m_impl->runtimeScene);
    return steps;
}

void Engine::renderFrame()
{
    if (m_initialized) {
        // tick here only when the caller drives rendering without update()
        if (!m_impl->tickedThisFrame) {
            m_impl->frameTimer.tick();
        }
        m_impl->tickedThisFrame = false;
        if (m_impl->renderCallback) {
            m_impl->renderCallback(m_impl->fixedTimestep.interpolationAlpha());
        }
        if (m_impl->scriptsEnabled && m_impl->collisionDebugOptions.enabled) {
            clearOverlays();
            drawCollisionDebugOverlays();
        }
        m_impl->renderer.drawFrame();
    }
}

void Engine::setUpdateCallback(UpdateCallback callback)
{
    m_impl->updateCallback = std::move(callback);
}

void Engine::setFixedUpdateCallback(FixedUpdateCallback callback)
{
    m_impl->fixedUpdateCallback = std::move(callback);
}

void Engine::setRenderCallback(RenderCallback callback)
{
    m_impl->renderCallback = std::move(callback);
}

void Engine::setFixedDeltaTime(double seconds)
{
    m_impl->fixedTimestep.setFixedDeltaTime(seconds);
}

double Engine::fixedDeltaTime() const
{
    return m_impl->fixedTimestep.fixedDeltaTime();
}

void Engine::setMaxFixedStepsPerFrame(uint32_t maxSteps)
{
    m_impl->fixedTimestep.setMaxStepsPerFrame(maxSteps);
}

uint32_t Engine::maxFixedStepsPerFrame() const
{
    return m_impl->fixedTimestep.maxStepsPerFrame();
}

double Engine::interpolationAlpha() const
{
    return m_impl->fixedTimestep.interpolationAlpha();
}

const FrameTimer &Engine::frameTimer() const
{
    return m_impl->frameTimer;
}

const FixedTimestep &Engine::fixedTimestep() const
{
    return m_impl->fixedTimestep;
}

const Input &Engine::input() const
{
    return m_impl->input;
}

void Engine::forwardKeyEvent(KeyCode key, bool down, bool repeat)
{
    const SDL_Scancode scancode = toSdlScancode(key);
    if (scancode != SDL_SCANCODE_UNKNOWN) {
        m_impl->inputState.setKeyState(scancode, down, repeat);
    }
}

void Engine::forwardTextInput(std::string_view utf8Text)
{
    if (!utf8Text.empty()) {
        m_impl->inputState.appendTextInput(utf8Text);
    }
}

void Engine::forwardMouseButtonEvent(MouseButton button, bool down, float x, float y)
{
    m_impl->inputState.setMouseButtonState(toSdlMouseButton(button), down, x, y);
}

void Engine::forwardMouseMotion(float x, float y, float deltaX, float deltaY)
{
    m_impl->inputState.addMouseMotion(x, y, deltaX, deltaY);
}

void Engine::forwardMouseWheel(float deltaX, float deltaY)
{
    m_impl->inputState.addScroll(deltaX, deltaY);
}

void Engine::forwardFocusLost()
{
    m_impl->inputState.clearHeld();
}

void Engine::clearOverlays()
{
    m_impl->renderer.clearOverlays();
}

void Engine::addOverlayLine(shared::Vec2 start, shared::Vec2 end, float thickness, shared::Vec4 color)
{
    m_impl->renderer.addOverlayLine(start, end, thickness, color);
}

void Engine::addOverlayQuad(shared::Vec2 center, shared::Vec2 size, float rotation, shared::Vec4 color)
{
    m_impl->renderer.addOverlayQuad(center, size, rotation, color);
}

void Engine::addOverlayCircleOutline(shared::Vec2 center, float radius, float thickness, shared::Vec4 color, int segments)
{
    const int safeSegments = std::max(8, segments);
    constexpr float kTwoPi = 6.28318530717958647692f;
    for (int i = 0; i < safeSegments; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(safeSegments)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(safeSegments)) * kTwoPi;
        const shared::Vec2 p0{center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius};
        const shared::Vec2 p1{center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius};
        m_impl->renderer.addOverlayLine(p0, p1, thickness, color);
    }
}

void Engine::addOverlayFilledPolygon(std::span<const shared::Vec2> vertices, shared::Vec4 color)
{
    if (vertices.size() < 3) {
        return;
    }
    const shared::Vec2 origin = vertices[0];
    for (std::size_t i = 1; i + 1 < vertices.size(); ++i) {
        m_impl->renderer.addOverlayTriangle(origin, vertices[i], vertices[i + 1], color);
    }
}

void Engine::addOverlayFilledCircle(shared::Vec2 center, float radius, shared::Vec4 color, int segments)
{
    if (radius <= 0.0f) {
        return;
    }
    const int safeSegments = std::max(8, segments);
    constexpr float kTwoPi = 6.28318530717958647692f;
    for (int i = 0; i < safeSegments; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(safeSegments)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(safeSegments)) * kTwoPi;
        const shared::Vec2 p0{center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius};
        const shared::Vec2 p1{center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius};
        m_impl->renderer.addOverlayTriangle(center, p0, p1, color);
    }
}

void Engine::setCollisionDebugOptions(const CollisionDebugOptions &options)
{
    m_impl->collisionDebugOptions = options;
}

const CollisionDebugOptions &Engine::collisionDebugOptions() const
{
    return m_impl->collisionDebugOptions;
}

void Engine::setCollisionDebugEnabled(bool enabled)
{
    m_impl->collisionDebugOptions.enabled = enabled;
}

bool Engine::collisionDebugEnabled() const
{
    return m_impl->collisionDebugOptions.enabled;
}

void Engine::drawCollisionDebugOverlays()
{
    if (!m_impl->collisionDebugOptions.enabled) {
        return;
    }
    const shared::Camera2D activeCam = m_impl->renderer.resolveActiveCamera();
    const float safeZoom = std::max(activeCam.zoom, 0.0001f);
    const float thickness = std::max(0.5f, m_impl->collisionDebugOptions.lineThicknessPx) / safeZoom;

    const CollisionDebugDrawSink sink{
        .drawLine =
            [this, thickness](shared::Vec2 start, shared::Vec2 end, shared::Vec4 color) {
                addOverlayLine(start, end, thickness, color);
            },
        .drawFilledPolygon =
            [this](std::span<const shared::Vec2> vertices, shared::Vec4 color) {
                addOverlayFilledPolygon(vertices, color);
            },
        .drawCircleOutline =
            [this, thickness](shared::Vec2 center, float radius, shared::Vec4 color) {
                addOverlayCircleOutline(center, radius, thickness, color, 24);
            },
        .drawFilledCircle =
            [this](shared::Vec2 center, float radius, shared::Vec4 color) {
                addOverlayFilledCircle(center, radius, color, 24);
            },
    };
    m_impl->physics.debugDraw(sink, m_impl->collisionDebugOptions);
}

void Engine::shutdown()
{
    if (!m_impl) {
        return;
    }

    m_impl->scripts.shutdown();
    m_impl->tweens.clear();
    m_impl->physics.shutdown();
    m_impl->audio.shutdown();
    m_impl->resources.clear();
    m_impl->resources.setTextureBackend({});
    m_impl->renderer.shutdown();
    m_impl->inputState.reset();

    if (m_impl->window) {
        SDL_DestroyWindow(m_impl->window);
        m_impl->window = nullptr;
    }
    if (m_impl->ownsSdl) {
        SDL_Quit();
        m_impl->ownsSdl = false;
    }
    m_initialized = false;
}

} // namespace kaira::runtime
