// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/engine.hpp"
#include "kaira/shared/project_serializer.hpp"
#include "kaira/shared/scene.hpp"
#include "kaira/shared/scene_serializer.hpp"

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char *argv[])
{
    std::string windowTitle = "Kaira Runtime";
    kaira::shared::Scene scene;

    if (argc > 1) {
        const std::filesystem::path projectPath(argv[1]);
        kaira::shared::Project project;
        const auto projectResult = kaira::shared::loadProject(projectPath.string(), project);
        if (!projectResult.ok) {
            std::cerr << "failed to load project '" << projectPath.string() << "': " << projectResult.error << '\n';
            return 1;
        }

        if (!project.name.empty()) {
            windowTitle = project.name;
        }

        if (!project.entryScene.empty()) {
            std::filesystem::path scenePath(project.entryScene);
            if (scenePath.is_relative()) {
                scenePath = projectPath.parent_path() / scenePath;
            }
            const auto sceneResult = kaira::shared::loadScene(scenePath.string(), scene);
            if (!sceneResult.ok) {
                std::cerr << "failed to load scene '" << scenePath.string() << "': " << sceneResult.error << '\n';
                return 1;
            }
        }
    } else {
        auto &parent = scene.createEntity("Parent");
        parent.transform.position = {0.0f, 0.0f};
        parent.transform.rotation = 0.25f;

        auto &child = scene.createEntity("Child", parent.id);
        child.transform.position = {120.0f, 0.0f};
        child.transform.scale = {0.6f, 0.6f};
    }

    kaira::runtime::Engine engine;
    if (!engine.init(windowTitle.c_str(), 1280, 720)) {
        return 1;
    }

    engine.setScene(&scene);

    while (engine.pollEvents()) {
        engine.update();
        engine.renderFrame();
    }

    engine.shutdown();
    return 0;
}
