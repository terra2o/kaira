// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/audio_engine.hpp"
#include "kaira/runtime/frame_timer.hpp"
#include "kaira/runtime/input.hpp"
#include "kaira/runtime/physics_world.hpp"
#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/script_engine.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira/runtime/tween.hpp"
#include "kaira/runtime/ui_context.hpp"
#include "kaira/shared/camera2d.hpp"
#include "kaira/shared/scene.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace kaira::runtime
{

/// native windowing backend used when embedding the runtime viewport
enum class NativeWindowSystem {
    None,
    Wayland,
    X11,
    Win32,
    Metal,
};

/// platform-specific window handle passed to `Engine::initEmbedded`
struct NativeWindowHandle {
    NativeWindowSystem system = NativeWindowSystem::None; ///< active windowing system
    void *display = nullptr; ///< `wl_display*`, `xcb_connection_t*`, or `HINSTANCE`
    std::uintptr_t window = 0; ///< `xcb_window_t` or `HWND`
    void *surface = nullptr; ///< `wl_surface*` or `CAMetalLayer*`
    uint32_t width = 0; ///< initial viewport width in pixels
    uint32_t height = 0; ///< initial viewport height in pixels
};

/// options controlling what persists when loading a new scene
struct SceneLoadOptions {
    bool stopMusic = true; ///< stop the active music stream before loading the new scene
};

/// main entry point for the Kaira 2D game runtime (pure C++20, no Qt/KF)
class Engine
{
public:
    Engine();
    ~Engine();

    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    /// initializes a standalone SDL3 window and Vulkan renderer
    bool init(const char *title = "Kaira", int width = 1280, int height = 720);
    /// decodes an image from memory (PNG, JPEG, BMP, TGA) and sets it as the standalone window icon
    bool setWindowIconFromMemory(std::span<const uint8_t> bytes, std::string *outError = nullptr);
    /// initializes the Vulkan renderer inside an existing native window
    bool initEmbedded(const NativeWindowHandle &handle);
    /// notifies the renderer that the viewport size changed
    void resize(uint32_t width, uint32_t height);
    /// returns the active 2D camera
    [[nodiscard]] shared::Camera2D &camera();
    /// returns the active 2D camera (const)
    [[nodiscard]] const shared::Camera2D &camera() const;
    /// replaces the active 2D camera
    void setCamera(const shared::Camera2D &camera);
    /// enables or disables rendering with the scene's primary `Camera2DComponent` (disable for design-time viewports)
    void setUseSceneCamera(bool enabled);
    /// returns true when the renderer uses the scene's primary `Camera2DComponent` if present
    [[nodiscard]] bool useSceneCamera() const;
    /// loads a `.kscene` file, instantiates it as the active runtime scene, and applies initial sprite animation frame UVs
    bool loadScene(const std::string &path, std::string *outError = nullptr, const SceneLoadOptions &options = {});
    /// instantiates an in-memory `kaira::shared::Scene` as the active runtime scene and applies initial sprite animation frame UVs
    bool instantiateScene(const shared::Scene &scene);
    /// returns the active runtime scene
    [[nodiscard]] RuntimeScene &runtimeScene();
    /// returns the active runtime scene (const)
    [[nodiscard]] const RuntimeScene &runtimeScene() const;
    /// returns the runtime resource manager
    [[nodiscard]] ResourceManager &resources();
    /// returns the runtime resource manager (const)
    [[nodiscard]] const ResourceManager &resources() const;
    /// returns the runtime audio backend
    [[nodiscard]] AudioEngine &audio();
    /// returns the runtime audio backend (const)
    [[nodiscard]] const AudioEngine &audio() const;
    /// returns the 2D physics world
    [[nodiscard]] PhysicsWorld2D &physics();
    /// returns the 2D physics world (const)
    [[nodiscard]] const PhysicsWorld2D &physics() const;
    /// returns the Lua scripting engine
    [[nodiscard]] ScriptEngine &scripts();
    /// returns the Lua scripting engine (const)
    [[nodiscard]] const ScriptEngine &scripts() const;
    /// returns the per-entity signal dispatcher shared by C++ systems and Lua scripts
    [[nodiscard]] SignalDispatcher &signalDispatcher();
    /// returns the per-entity signal dispatcher (const)
    [[nodiscard]] const SignalDispatcher &signalDispatcher() const;
    /// returns the tween manager updated during `Engine::update()`
    [[nodiscard]] TweenManager &tweens();
    /// returns the tween manager (const)
    [[nodiscard]] const TweenManager &tweens() const;
    /// returns the in-game UI context
    [[nodiscard]] UiContext &ui();
    /// returns the in-game UI context (const)
    [[nodiscard]] const UiContext &ui() const;
    /// enables or disables automatic Lua script binding and lifecycle callbacks (disable for design-time viewports)
    void setScriptsEnabled(bool enabled);
    /// returns true when automatic Lua script execution is enabled
    [[nodiscard]] bool scriptsEnabled() const;
    /// callback invoked once per frame with variable delta time in seconds (`double` for timer precision; cast to `float` for Box2D/GLM APIs)
    using UpdateCallback = std::function<void(double deltaTime)>;
    /// callback invoked once for each fixed-timestep simulation step (`double` for accumulator precision; cast to `float` for `PhysicsWorld2D::step`)
    using FixedUpdateCallback = std::function<void(double fixedDeltaTime)>;
    /// callback invoked each frame before drawing with the interpolation alpha in [0, 1)
    using RenderCallback = std::function<void(double interpolationAlpha)>;

    /// processes pending window, keyboard, mouse, scroll, gamepad, and focus events; returns false when the window should close
    bool pollEvents();
    /// ticks the frame timer, runs pending fixed-timestep steps, and invokes the variable update callback
    uint32_t update();
    /// invokes the render callback (if set), then records and submits a single frame
    void renderFrame();
    /// registers the callback invoked once per frame during `update()`
    void setUpdateCallback(UpdateCallback callback);
    /// registers the callback invoked on each fixed-timestep step during `update()`
    void setFixedUpdateCallback(FixedUpdateCallback callback);
    /// registers the callback invoked each frame during `renderFrame()`
    void setRenderCallback(RenderCallback callback);
    /// sets the fixed simulation step duration in seconds (ignored if <= 0)
    void setFixedDeltaTime(double seconds);
    /// returns the fixed simulation step duration in seconds
    [[nodiscard]] double fixedDeltaTime() const;
    /// sets the maximum number of fixed steps executed per frame (ignored if == 0)
    void setMaxFixedStepsPerFrame(uint32_t maxSteps);
    /// returns the maximum number of fixed steps executed per frame
    [[nodiscard]] uint32_t maxFixedStepsPerFrame() const;
    /// returns the interpolation factor in [0, 1) between the previous and next fixed step
    [[nodiscard]] double interpolationAlpha() const;
    /// returns the frame timer tracking delta time, elapsed time, and fps
    [[nodiscard]] const FrameTimer &frameTimer() const;
    /// returns the fixed-timestep accumulator helper
    [[nodiscard]] const FixedTimestep &fixedTimestep() const;
    /// returns the read-only input query view
    [[nodiscard]] const Input &input() const;
    /// forwards a keyboard press or release event when running embedded without SDL window events
    void forwardKeyEvent(KeyCode key, bool down, bool repeat = false);
    /// forwards UTF-8 text input when running embedded without SDL window events
    void forwardTextInput(std::string_view utf8Text);
    /// forwards a mouse button press or release event in viewport pixel coordinates
    void forwardMouseButtonEvent(MouseButton button, bool down, float x, float y);
    /// forwards a mouse motion event in viewport pixel coordinates
    void forwardMouseMotion(float x, float y, float deltaX, float deltaY);
    /// forwards a mouse wheel scroll delta
    void forwardMouseWheel(float deltaX, float deltaY);
    /// clears held input state when the embedded viewport loses focus
    void forwardFocusLost();
    /// removes all queued 2D overlay primitives
    void clearOverlays();
    /// queues a world-space 2D line segment drawn on top of the scene
    void addOverlayLine(shared::Vec2 start, shared::Vec2 end, float thickness, shared::Vec4 color);
    /// queues a filled world-space 2D quad drawn on top of the scene
    void addOverlayQuad(shared::Vec2 center, shared::Vec2 size, float rotation, shared::Vec4 color);
    /// queues a world-space 2D circle outline drawn with line segments on top of the scene
    void addOverlayCircleOutline(shared::Vec2 center, float radius, float thickness, shared::Vec4 color, int segments = 48);
    /// queues a filled convex world-space 2D polygon drawn on top of the scene
    void addOverlayFilledPolygon(std::span<const shared::Vec2> vertices, shared::Vec4 color);
    /// queues a filled world-space 2D circle drawn on top of the scene
    void addOverlayFilledCircle(shared::Vec2 center, float radius, shared::Vec4 color, int segments = 24);
    /// updates appearance and toggle options for physics collision debug overlays
    void setCollisionDebugOptions(const CollisionDebugOptions &options);
    /// returns current physics collision debug overlay options
    [[nodiscard]] const CollisionDebugOptions &collisionDebugOptions() const;
    /// enables or disables physics collision debug overlays
    void setCollisionDebugEnabled(bool enabled);
    /// returns true when physics collision debug overlays are enabled
    [[nodiscard]] bool collisionDebugEnabled() const;
    /// queues overlay primitives for all active physics shapes using current collision debug options
    void drawCollisionDebugOverlays();
    /// releases renderer and window resources
    void shutdown();

    /// returns true if `init` or `initEmbedded` succeeded and `shutdown` has not run
    [[nodiscard]] bool isInitialized() const
    {
        return m_initialized;
    }

private:
    void bindSensorSignals();
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_initialized = false;
};

} // namespace kaira::runtime
