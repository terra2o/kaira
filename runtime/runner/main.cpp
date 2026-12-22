// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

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
