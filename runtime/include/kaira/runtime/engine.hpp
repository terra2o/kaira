// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <memory>

namespace kaira::runtime
{

enum class NativeWindowSystem {
    None,
    Wayland,
    X11,
    Win32,
    Metal,
};

struct NativeWindowHandle {
    NativeWindowSystem system = NativeWindowSystem::None;
    void *display = nullptr;     // wl_display*, xcb_connection_t*, or HINSTANCE
    std::uintptr_t window = 0;   // xcb_window_t or HWND
    void *surface = nullptr;     // wl_surface* or CAMetalLayer*
    uint32_t width = 0;
    uint32_t height = 0;
};

class Engine
{
public:
    Engine();
    ~Engine();

    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    bool init(const char *title = "Kaira", int width = 1280, int height = 720);
    bool initEmbedded(const NativeWindowHandle &handle);
    void resize(uint32_t width, uint32_t height);
    bool pollEvents();
    void renderFrame();
    void shutdown();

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
