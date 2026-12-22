#include "kaira/runtime/engine.hpp"

int main()
{
    kaira::runtime::Engine engine;
    if (!engine.init("Kaira Runtime", 1280, 720)) {
        return 1;
    }

    while (engine.pollEvents()) {
        engine.renderFrame();
    }

    engine.shutdown();
    return 0;
}
