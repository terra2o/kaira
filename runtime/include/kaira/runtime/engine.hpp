// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>

namespace kaira::runtime
{

class Engine
{
public:
    Engine();
    ~Engine();

    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    bool init(const char *title = "Kaira", int width = 1280, int height = 720);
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
