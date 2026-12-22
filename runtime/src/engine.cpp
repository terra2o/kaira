#include "kaira/runtime/engine.hpp"

namespace kaira::runtime
{

bool Engine::init()
{
    m_initialized = true;
    return m_initialized;
}

void Engine::shutdown()
{
    m_initialized = false;
}

} // namespace kaira::runtime
