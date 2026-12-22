#pragma once

struct SDL_Window;

namespace kaira::runtime
{

class Engine
{
public:
    bool init(const char *title = "Kaira", int width = 1280, int height = 720);
    bool pollEvents();
    void shutdown();

    [[nodiscard]] bool isInitialized() const
    {
        return m_initialized;
    }

private:
    SDL_Window *m_window = nullptr;
    bool m_initialized = false;
};

} // namespace kaira::runtime
