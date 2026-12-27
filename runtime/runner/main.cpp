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
    std::filesystem::path projectDir;
    std::filesystem::path scenePath;
    kaira::shared::TextureFilter defaultTextureFilter = kaira::shared::TextureFilter::Linear;
    kaira::shared::Scene fallbackScene;

    if (argc > 1) {
        const std::filesystem::path projectPath(argv[1]);
        projectDir = projectPath.parent_path();
        kaira::shared::Project project;
        const auto projectResult = kaira::shared::loadProject(projectPath.string(), project);
        if (!projectResult.ok) {
            std::cerr << "failed to load project '" << projectPath.string() << "': " << projectResult.error << '\n';
            return 1;
        }

        if (!project.name.empty()) {
            windowTitle = project.name;
        }
        defaultTextureFilter = project.textureFilter;

        if (!project.entryScene.empty()) {
            scenePath = project.entryScene;
            if (scenePath.is_relative()) {
                scenePath = projectPath.parent_path() / scenePath;
            }
        }
    } else {
        auto &parent = fallbackScene.createEntity("Parent");
        parent.transform.position = {0.0f, 0.0f};
        parent.transform.rotation = 0.25f;

        auto &child = fallbackScene.createEntity("Child", parent.id);
        child.transform.position = {120.0f, 0.0f};
        child.transform.scale = {0.6f, 0.6f};
    }

    kaira::runtime::Engine engine;
    if (!engine.init(windowTitle.c_str(), 1280, 720)) {
        return 1;
    }

    engine.scripts().setLogCallback([](kaira::runtime::ScriptLogLevel level, const std::string &message) {
        if (level == kaira::runtime::ScriptLogLevel::Error) {
            std::cerr << message << '\n';
        } else {
            // flush immediately so piped output shows up in the editor while the game runs
            std::cout << message << std::endl;
        }
    });
    if (!projectDir.empty()) {
        engine.resources().setProjectRoot(projectDir);
        engine.resources().setDefaultTextureFilter(defaultTextureFilter);
        engine.scripts().setBasePath(projectDir.string());
    }

    if (!scenePath.empty()) {
        std::string error;
        if (!engine.loadScene(scenePath.string(), &error)) {
            std::cerr << "failed to load scene '" << scenePath.string() << "': " << error << '\n';
            engine.shutdown();
            return 1;
        }
    } else {
        engine.instantiateScene(fallbackScene);
    }

    while (engine.pollEvents()) {
        engine.update();
        engine.renderFrame();
    }

    engine.shutdown();
    return 0;
}
