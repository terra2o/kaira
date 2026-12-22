#include "kaira/runtime/engine.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

namespace kaira::runtime
{

bool Engine::init(const char *title, int width, int height)
{
    if (m_initialized) {
        return true;
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("failed to initialize SDL3: %s", SDL_GetError());
        return false;
    }

    m_window = SDL_CreateWindow(title, width, height, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!m_window) {
        SDL_Log("failed to create SDL3 Vulkan window: %s", SDL_GetError());
        SDL_Quit();
        return false;
    }

    m_initialized = true;
    return true;
}

bool Engine::pollEvents()
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
        }
    }
    return true;
}

void Engine::shutdown()
{
    if (m_window) {
        SDL_DestroyWindow(m_window);
        m_window = nullptr;
    }
    if (m_initialized) {
        SDL_Quit();
        m_initialized = false;
    }
}

} // namespace kaira::runtime
