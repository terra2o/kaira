// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/engine.hpp"
#include "vulkan_renderer.hpp"

#include <SDL3/SDL.h>

namespace kaira::runtime
{

struct Engine::Impl {
    SDL_Window *window = nullptr;
    bool ownsSdl = false;
    VulkanRenderer renderer;
    FrameTimer frameTimer;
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

    if (!SDL_Init(SDL_INIT_VIDEO)) {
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
        m_impl->renderer.shutdown();
        SDL_DestroyWindow(m_impl->window);
        m_impl->window = nullptr;
        SDL_Quit();
        return false;
    }

    m_impl->ownsSdl = true;
    m_initialized = true;
    m_impl->frameTimer.reset();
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
        m_impl->renderer.shutdown();
        return false;
    }

    m_impl->ownsSdl = false;
    m_initialized = true;
    m_impl->frameTimer.reset();
    return true;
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

void Engine::setScene(const shared::Scene *scene)
{
    m_impl->renderer.setScene(scene);
}

bool Engine::pollEvents()
{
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
        }
    }
    return true;
}

void Engine::renderFrame()
{
    if (m_initialized) {
        m_impl->frameTimer.tick();
        m_impl->renderer.drawFrame();
    }
}

const FrameTimer &Engine::frameTimer() const
{
    return m_impl->frameTimer;
}

void Engine::shutdown()
{
    if (!m_impl) {
        return;
    }

    m_impl->renderer.shutdown();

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
