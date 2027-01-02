// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/engine.hpp"
#include "input_state.hpp"
#include "kaira/runtime/camera2d_helpers.hpp"
#include "kaira/runtime/particle_system.hpp"
#include "kaira/runtime/property_animation.hpp"
#include "kaira/runtime/sprite_animation.hpp"
#include "rmlui_input.hpp"
#include "ui_context_internal.hpp"
#include "vulkan_renderer.hpp"

#include <SDL3/SDL.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <limits>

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
    UiContext ui;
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
        m_impl->resources.setShaderBackend({});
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
    const VkExtent2D extent = m_impl->renderer.swapchainExtent();
    if (!UiContextInternal::init(m_impl->ui, m_impl->renderer.uiContextInfo(), extent.width, extent.height)) {
        SDL_Log("failed to initialize UI context; continuing without in-game UI");
    }
    auto updateWindowUiScale = [this]() {
        if (!m_impl->window) {
            return;
        }
        int logicalW = 0;
        int logicalH = 0;
        int pixelW = 0;
        int pixelH = 0;
        SDL_GetWindowSize(m_impl->window, &logicalW, &logicalH);
        SDL_GetWindowSizeInPixels(m_impl->window, &pixelW, &pixelH);
        if (logicalW > 0 && pixelW > 0) {
            UiContextInternal::setDpRatio(m_impl->ui, static_cast<float>(pixelW) / static_cast<float>(logicalW));
        }
    };
    updateWindowUiScale();
    m_impl->renderer.setUiRenderCallbacks(
        [this](VkCommandBuffer cmd, VkExtent2D frameExtent) {
            UiContextInternal::render(m_impl->ui, cmd, frameExtent);
        },
        [this]() {
            UiContextInternal::flushDeferredReleases(m_impl->ui);
        },
        [this](VkRenderPass renderPass) {
            return UiContextInternal::recreatePipeline(m_impl->ui, renderPass);
        });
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
        .loadFromMemory =
            [this](const uint8_t *data,
                   size_t size,
                   const std::string &sourceName,
                   shared::TextureFilter filter,
                   TextureResource &outResource,
                   std::string *outError) {
                VulkanTexture *texture = m_impl->renderer.loadTextureFromMemory(data, size, sourceName, filter);
                if (!texture) {
                    if (outError) {
                        *outError = "failed to load texture from memory: " + sourceName;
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
    m_impl->resources.setShaderBackend({
        .create =
            [this](ShaderResource &resource, std::string *outError) {
                return m_impl->renderer.createCustomSpritePipeline(resource, outError);
            },
        .destroy =
            [this](ShaderResource &resource) {
                m_impl->renderer.destroyCustomSpritePipeline(resource);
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
    m_impl->scripts.setCameraProvider([this]() {
        return m_impl->renderer.resolveActiveCamera();
    });
    m_impl->scripts.setPhysics(&m_impl->physics);
    m_impl->scripts.setSignalDispatcher(&m_impl->signals);
    m_impl->scripts.setTweenManager(&m_impl->tweens);
    m_impl->ui.setSignalDispatcher(&m_impl->signals);
    m_impl->ui.setResourceManager(&m_impl->resources);
    m_impl->scripts.setUiContext(&m_impl->ui);
    m_impl->scripts.setAudioEngine(&m_impl->audio);
    m_impl->scripts.setResourceManager(&m_impl->resources);
    m_impl->scripts.setSceneChangeHandler([this](const std::string &resolvedPath, bool stopMusic, std::string *outError) {
        return loadScene(resolvedPath, outError, {.stopMusic = stopMusic});
    });
    bindSensorSignals();
    return true;
}

bool Engine::setWindowIconFromMemory(std::span<const uint8_t> bytes, std::string *outError)
{
    if (!m_impl->window) {
        if (outError) {
            *outError = "no standalone window is available for setting an icon";
        }
        return false;
    }
    if (bytes.empty() || bytes.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        if (outError) {
            *outError = "window icon buffer is empty or too large";
        }
        return false;
    }

    int iconW = 0;
    int iconH = 0;
    int channels = 0;
    stbi_uc *pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &iconW, &iconH, &channels, 4);
    if (!pixels || iconW <= 0 || iconH <= 0) {
        if (pixels) {
            stbi_image_free(pixels);
        }
        if (outError) {
            const char *reason = stbi_failure_reason();
            *outError = reason ? reason : "failed to decode window icon image";
        }
        return false;
    }

    SDL_Surface *surface = SDL_CreateSurfaceFrom(iconW, iconH, SDL_PIXELFORMAT_RGBA32, pixels, iconW * 4);
    if (!surface) {
        stbi_image_free(pixels);
        if (outError) {
            *outError = SDL_GetError();
        }
        return false;
    }

    const bool ok = SDL_SetWindowIcon(m_impl->window, surface);
    if (!ok && outError) {
        *outError = SDL_GetError();
    }
    SDL_DestroySurface(surface);
    stbi_image_free(pixels);
    return ok;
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
        m_impl->resources.setShaderBackend({});
        m_impl->renderer.shutdown();
        return false;
    }

    m_impl->ownsSdl = false;
    m_initialized = true;
    m_impl->renderer.setScene(&m_impl->runtimeScene);
    m_impl->renderer.setResourceManager(&m_impl->resources);
    const VkExtent2D extent = m_impl->renderer.swapchainExtent();
    if (!UiContextInternal::init(m_impl->ui, m_impl->renderer.uiContextInfo(), extent.width, extent.height)) {
        SDL_Log("failed to initialize UI context; continuing without in-game UI");
    }
    auto updateWindowUiScale = [this]() {
        if (!m_impl->window) {
            return;
        }
        int logicalW = 0;
        int logicalH = 0;
        int pixelW = 0;
        int pixelH = 0;
        SDL_GetWindowSize(m_impl->window, &logicalW, &logicalH);
        SDL_GetWindowSizeInPixels(m_impl->window, &pixelW, &pixelH);
        if (logicalW > 0 && pixelW > 0) {
            UiContextInternal::setDpRatio(m_impl->ui, static_cast<float>(pixelW) / static_cast<float>(logicalW));
        }
    };
    updateWindowUiScale();
    m_impl->renderer.setUiRenderCallbacks(
        [this](VkCommandBuffer cmd, VkExtent2D frameExtent) {
            UiContextInternal::render(m_impl->ui, cmd, frameExtent);
        },
        [this]() {
            UiContextInternal::flushDeferredReleases(m_impl->ui);
        },
        [this](VkRenderPass renderPass) {
            return UiContextInternal::recreatePipeline(m_impl->ui, renderPass);
        });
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
        .loadFromMemory =
            [this](const uint8_t *data,
                   size_t size,
                   const std::string &sourceName,
                   shared::TextureFilter filter,
                   TextureResource &outResource,
                   std::string *outError) {
                VulkanTexture *texture = m_impl->renderer.loadTextureFromMemory(data, size, sourceName, filter);
                if (!texture) {
                    if (outError) {
                        *outError = "failed to load texture from memory: " + sourceName;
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
    m_impl->resources.setShaderBackend({
        .create =
            [this](ShaderResource &resource, std::string *outError) {
                return m_impl->renderer.createCustomSpritePipeline(resource, outError);
            },
        .destroy =
            [this](ShaderResource &resource) {
                m_impl->renderer.destroyCustomSpritePipeline(resource);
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
    m_impl->scripts.setCameraProvider([this]() {
        return m_impl->renderer.resolveActiveCamera();
    });
    m_impl->scripts.setPhysics(&m_impl->physics);
    m_impl->scripts.setSignalDispatcher(&m_impl->signals);
    m_impl->scripts.setTweenManager(&m_impl->tweens);
    m_impl->ui.setSignalDispatcher(&m_impl->signals);
    m_impl->ui.setResourceManager(&m_impl->resources);
    m_impl->scripts.setUiContext(&m_impl->ui);
    m_impl->scripts.setAudioEngine(&m_impl->audio);
    m_impl->scripts.setResourceManager(&m_impl->resources);
    m_impl->scripts.setSceneChangeHandler([this](const std::string &resolvedPath, bool stopMusic, std::string *outError) {
        return loadScene(resolvedPath, outError, {.stopMusic = stopMusic});
    });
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
        UiContextInternal::resize(m_impl->ui, width, height);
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
void startSceneAudioSources(const RuntimeScene &scene, ResourceManager &resources, AudioEngine &audio)
{
    if (!audio.isInitialized()) {
        return;
    }
    const auto view = scene.registry().view<AudioSourceComponent>();
    for (const entt::entity entity : view) {
        if (!scene.isEntityEnabledInHierarchy(entity)) {
            continue;
        }
        const auto &source = view.get<AudioSourceComponent>(entity);
        if (!source.playOnStart || source.audioPath.empty()) {
            continue;
        }
        if (resources.isPacked()) {
            const AudioClipHandle handle = resources.loadAudioClip(source.audioPath);
            if (const AudioClipResource *clip = resources.getAudioClip(handle)) {
                audio.playSourceClip(*clip, source.volume, source.pitch, source.loop);
            }
        } else {
            const std::string resolvedPath = resources.resolveAssetPath(source.audioPath);
            audio.playSource(resolvedPath, source.volume, source.pitch, source.loop);
        }
    }
}
} // namespace

bool Engine::loadScene(const std::string &path, std::string *outError, const SceneLoadOptions &options)
{
    shared::Scene resolved;
    if (!RuntimeScene::loadResolvedFromSource(path, m_impl->resources, resolved, outError)) {
        return false;
    }

    m_impl->scripts.clearScene();
    m_impl->tweens.clear();
    m_impl->physics.clearBodies();
    m_impl->audio.stopAllSources();
    if (options.stopMusic) {
        m_impl->audio.stopMusic();
    }
    const bool ok = m_impl->runtimeScene.instantiate(resolved, path);
    if (ok) {
        initializeSpriteAnimations(m_impl->runtimeScene);
    }
    if (ok && m_impl->scriptsEnabled) {
        m_impl->physics.syncFromScene(m_impl->runtimeScene, &m_impl->resources);
        initializeParticleEmitters(m_impl->runtimeScene);
        initializeCameras(m_impl->runtimeScene);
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
    if (ok) {
        initializeSpriteAnimations(m_impl->runtimeScene);
    }
    if (ok && m_impl->scriptsEnabled) {
        m_impl->physics.syncFromScene(m_impl->runtimeScene, &m_impl->resources);
        initializeParticleEmitters(m_impl->runtimeScene);
        initializeCameras(m_impl->runtimeScene);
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

UiContext &Engine::ui()
{
    return m_impl->ui;
}

const UiContext &Engine::ui() const
{
    return m_impl->ui;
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

    auto windowToPixelScale = [this]() {
        shared::Vec2 scale{1.0f, 1.0f};
        if (!m_impl->window) {
            return scale;
        }
        int logicalW = 0;
        int logicalH = 0;
        int pixelW = 0;
        int pixelH = 0;
        SDL_GetWindowSize(m_impl->window, &logicalW, &logicalH);
        SDL_GetWindowSizeInPixels(m_impl->window, &pixelW, &pixelH);
        if (logicalW > 0 && pixelW > 0) {
            scale.x = static_cast<float>(pixelW) / static_cast<float>(logicalW);
        }
        if (logicalH > 0 && pixelH > 0) {
            scale.y = static_cast<float>(pixelH) / static_cast<float>(logicalH);
        }
        return scale;
    };

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
        }
        if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
            int pixelW = 0;
            int pixelH = 0;
            int logicalW = 0;
            int logicalH = 0;
            if (m_impl->window) {
                SDL_GetWindowSizeInPixels(m_impl->window, &pixelW, &pixelH);
                SDL_GetWindowSize(m_impl->window, &logicalW, &logicalH);
            }
            m_impl->renderer.onResize();
            if (pixelW > 0 && pixelH > 0) {
                UiContextInternal::resize(m_impl->ui, static_cast<uint32_t>(pixelW), static_cast<uint32_t>(pixelH));
            }
            if (logicalW > 0 && pixelW > 0) {
                UiContextInternal::setDpRatio(m_impl->ui, static_cast<float>(pixelW) / static_cast<float>(logicalW));
            }
            continue;
        }
        m_impl->inputState.handleEvent(event);
        const int mods = buildRmlKeyModifiers(m_impl->input);
        switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const bool down = (event.type == SDL_EVENT_KEY_DOWN);
            for (int i = 0; i < static_cast<int>(KeyCode::Count); ++i) {
                const auto candidate = static_cast<KeyCode>(i);
                if (toSdlScancode(candidate) == event.key.scancode) {
                    UiContextInternal::onKey(m_impl->ui, candidate, down, mods);
                    break;
                }
            }
            break;
        }
        case SDL_EVENT_TEXT_INPUT:
            if (event.text.text) {
                UiContextInternal::onTextInput(m_impl->ui, event.text.text);
            }
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            const shared::Vec2 scale = windowToPixelScale();
            UiContextInternal::onMouseMove(m_impl->ui, event.motion.x * scale.x, event.motion.y * scale.y, mods);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const bool down = (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            const shared::Vec2 scale = windowToPixelScale();
            for (int i = 0; i < static_cast<int>(MouseButton::Count); ++i) {
                const auto candidate = static_cast<MouseButton>(i);
                if (toSdlMouseButton(candidate) == static_cast<std::size_t>(event.button.button)) {
                    UiContextInternal::onMouseButton(m_impl->ui, candidate, down, event.button.x * scale.x, event.button.y * scale.y, mods);
                    break;
                }
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            float dx = event.wheel.x;
            float dy = event.wheel.y;
            if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
                dx = -dx;
                dy = -dy;
            }
            UiContextInternal::onMouseWheel(m_impl->ui, dx, dy, mods);
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            UiContextInternal::onFocusLost(m_impl->ui);
            break;
        default:
            break;
        }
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
        } else {
            m_impl->scripts.flushPendingDestroys();
        }
        if (m_impl->fixedUpdateCallback) {
            m_impl->fixedUpdateCallback(fixedDt);
        }
    }
    if (m_impl->scriptsEnabled) {
        m_impl->scripts.update(dt);
        updateSpriteAnimations(m_impl->runtimeScene, dt, &m_impl->signals);
        updatePropertyAnimations(m_impl->runtimeScene, dt, &m_impl->scripts, &m_impl->signals);
        updateParticleEmitters(m_impl->runtimeScene, dt, &m_impl->signals);
        m_impl->tweens.update(dt);
        m_impl->scripts.flushPendingDestroys();
    }
    if (m_impl->updateCallback) {
        m_impl->updateCallback(dt);
    }
    UiContextInternal::update(m_impl->ui);
    if (m_impl->scriptsEnabled) {
        m_impl->scripts.flushPendingDestroys();
        m_impl->scripts.flushPendingSceneChange();
    }
    m_impl->runtimeScene.updateWorldTransforms();
    updateCameras(m_impl->runtimeScene, dt);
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
        m_impl->renderer.setElapsedTime(static_cast<float>(m_impl->frameTimer.elapsedTime()));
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
    UiContextInternal::onKey(m_impl->ui, key, down, buildRmlKeyModifiers(m_impl->input));
}

void Engine::forwardTextInput(std::string_view utf8Text)
{
    if (!utf8Text.empty()) {
        m_impl->inputState.appendTextInput(utf8Text);
        UiContextInternal::onTextInput(m_impl->ui, utf8Text);
    }
}

void Engine::forwardMouseButtonEvent(MouseButton button, bool down, float x, float y)
{
    m_impl->inputState.setMouseButtonState(toSdlMouseButton(button), down, x, y);
    UiContextInternal::onMouseButton(m_impl->ui, button, down, x, y, buildRmlKeyModifiers(m_impl->input));
}

void Engine::forwardMouseMotion(float x, float y, float deltaX, float deltaY)
{
    m_impl->inputState.addMouseMotion(x, y, deltaX, deltaY);
    UiContextInternal::onMouseMove(m_impl->ui, x, y, buildRmlKeyModifiers(m_impl->input));
}

void Engine::forwardMouseWheel(float deltaX, float deltaY)
{
    m_impl->inputState.addScroll(deltaX, deltaY);
    UiContextInternal::onMouseWheel(m_impl->ui, deltaX, deltaY, buildRmlKeyModifiers(m_impl->input));
}

void Engine::forwardFocusLost()
{
    m_impl->inputState.clearHeld();
    UiContextInternal::onFocusLost(m_impl->ui);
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
    m_impl->renderer.setUiRenderCallbacks({}, {}, {});
    UiContextInternal::shutdown(m_impl->ui);
    m_impl->ui.setResourceManager(nullptr);
    m_impl->resources.clear();
    m_impl->resources.setTextureBackend({});
    m_impl->resources.setShaderBackend({});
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
