#pragma once

namespace kaira::runtime
{

class Engine
{
public:
    bool init();
    void shutdown();

private:
    bool m_initialized = false;
};

} // namespace kaira::runtime
