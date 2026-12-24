// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/frame_timer.hpp"
#include "kaira/shared/camera2d.hpp"
#include "kaira/shared/scene.hpp"

#include <cstdint>
#include <memory>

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
    void *display = nullptr;                              ///< `wl_display*`, `xcb_connection_t*`, or `HINSTANCE`
    std::uintptr_t window = 0;                            ///< `xcb_window_t` or `HWND`
    void *surface = nullptr;                              ///< `wl_surface*` or `CAMetalLayer*`
    uint32_t width = 0;                                   ///< initial viewport width in pixels
    uint32_t height = 0;                                  ///< initial viewport height in pixels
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
    /// sets a non-owning pointer to the scene rendered each frame (may be nullptr)
    void setScene(const shared::Scene *scene);
    /// processes pending window/input events; returns false when the window should close
    bool pollEvents();
    /// records and submits a single frame
    void renderFrame();
    /// returns the frame timer tracking delta time, elapsed time, and fps
    [[nodiscard]] const FrameTimer &frameTimer() const;
    /// releases renderer and window resources
    void shutdown();

    /// returns true if `init` or `initEmbedded` succeeded and `shutdown` has not run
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
