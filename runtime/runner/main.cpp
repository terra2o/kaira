// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/engine.hpp"
#include "kaira/shared/scene.hpp"

int main()
{
    kaira::runtime::Engine engine;
    if (!engine.init("Kaira Runtime", 1280, 720)) {
        return 1;
    }

    kaira::shared::Scene scene;
    auto &parent = scene.createEntity("Parent");
    parent.transform.position = {0.0f, 0.0f};
    parent.transform.rotation = 0.25f;

    auto &child = scene.createEntity("Child", parent.id);
    child.transform.position = {120.0f, 0.0f};
    child.transform.scale = {0.6f, 0.6f};

    engine.setScene(&scene);

    while (engine.pollEvents()) {
        engine.update();
        engine.renderFrame();
    }

    engine.shutdown();
    return 0;
}
