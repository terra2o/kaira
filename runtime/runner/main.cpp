// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "pack_discovery.hpp"
#ifdef KAIRA_RUNNER_HAS_DEFAULT_ICON
#include "kaira_runner_default_icon.hpp"
#endif

#include "kaira/runtime/engine.hpp"
#include "kaira/runtime/zip_asset_source.hpp"
#include "kaira/shared/project_binary_serializer.hpp"
#include "kaira/shared/project_serializer.hpp"
#include "kaira/shared/scene.hpp"
#include "kaira/shared/scene_serializer.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{

bool parseHexColor(std::string_view hex, kaira::shared::Vec4 &outColor)
{
    if (!hex.empty() && hex.front() == '#') {
        hex.remove_prefix(1);
    }
    if (hex.size() != 6 && hex.size() != 8) {
        return false;
    }

    auto parseByte = [](std::string_view part, unsigned int &value) {
        char *end = nullptr;
        const std::string text(part);
        const unsigned long parsed = std::strtoul(text.c_str(), &end, 16);
        if (end != text.c_str() + text.size() || parsed > 255) {
            return false;
        }
        value = static_cast<unsigned int>(parsed);
        return true;
    };

    unsigned int a = 255;
    unsigned int r = 0;
    unsigned int g = 0;
    unsigned int b = 0;
    std::size_t offset = 0;
    // matches Qt's QColor::HexArgb format (#AARRGGBB)
    if (hex.size() == 8) {
        if (!parseByte(hex.substr(0, 2), a)) {
            return false;
        }
        offset = 2;
    }
    if (!parseByte(hex.substr(offset, 2), r) || !parseByte(hex.substr(offset + 2, 2), g) || !parseByte(hex.substr(offset + 4, 2), b)) {
        return false;
    }

    outColor = {
        static_cast<float>(r) / 255.0f,
        static_cast<float>(g) / 255.0f,
        static_cast<float>(b) / 255.0f,
        static_cast<float>(a) / 255.0f,
    };
    return true;
}

void parseCollisionArg(std::string_view arg, kaira::runtime::CollisionDebugOptions &options)
{
    if (arg == "--debug-collisions") {
        options.enabled = true;
        return;
    }
    if (arg.starts_with("--collision-fill=")) {
        const std::string_view val = arg.substr(std::string_view("--collision-fill=").size());
        options.drawFill = (val != "0" && val != "false");
        return;
    }
    if (arg.starts_with("--collision-fill-alpha=")) {
        const std::string val(arg.substr(std::string_view("--collision-fill-alpha=").size()));
        char *end = nullptr;
        const float parsed = std::strtof(val.c_str(), &end);
        if (end == val.c_str() + val.size()) {
            options.fillAlpha = std::clamp(parsed, 0.0f, 1.0f);
        }
        return;
    }

    auto tryColor = [arg](std::string_view prefix, kaira::shared::Vec4 &target) {
        if (!arg.starts_with(prefix)) {
            return false;
        }
        parseHexColor(arg.substr(prefix.size()), target);
        return true;
    };

    if (tryColor("--collision-color-static=", options.staticBodyColor)) {
        return;
    }
    if (tryColor("--collision-color-dynamic=", options.dynamicBodyColor)) {
        return;
    }
    if (tryColor("--collision-color-kinematic=", options.kinematicBodyColor)) {
        return;
    }
    if (tryColor("--collision-color-trigger=", options.triggerColor)) {
        return;
    }
    tryColor("--collision-color-tilemap=", options.tilemapColor);
}

std::filesystem::path resolveExecutablePath(const char *argv0)
{
    std::error_code ec;
#if defined(__linux__)
    const std::filesystem::path selfExe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec && !selfExe.empty()) {
        return selfExe;
    }
    ec.clear();
#elif defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (len == 0) {
            break;
        }
        if (len < buffer.size()) {
            buffer.resize(len);
            return std::filesystem::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
#endif
    if (argv0 == nullptr || argv0[0] == '\0') {
        return {};
    }
    const std::filesystem::path absPath = std::filesystem::absolute(std::filesystem::path(argv0), ec);
    return ec ? std::filesystem::path(argv0) : absPath;
}

} // namespace

int main(int argc, char *argv[])
{
    std::string windowTitle = "Kaira Runtime";
    std::string iconPath;
    std::filesystem::path projectDir;
    std::filesystem::path scenePath;
    std::filesystem::path sceneArgPath;
    std::filesystem::path projectArgPath;
    std::filesystem::path packArgPath;
    kaira::shared::TextureFilter defaultTextureFilter = kaira::shared::TextureFilter::Linear;
    kaira::shared::Vec2 defaultGravity = kaira::shared::kDefaultGravity;
    kaira::shared::Scene fallbackScene;
    kaira::runtime::CollisionDebugOptions collisionDebugOptions;
    std::shared_ptr<kaira::runtime::ZipAssetSource> packSource;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--pack" && i + 1 < argc) {
            packArgPath = std::filesystem::path(argv[++i]);
            continue;
        }
        if (arg.starts_with("--pack=")) {
            packArgPath = std::filesystem::path(arg.substr(std::string_view("--pack=").size()));
            continue;
        }
        if (arg == "--scene" && i + 1 < argc) {
            sceneArgPath = std::filesystem::path(argv[++i]);
            continue;
        }
        if (arg.starts_with("--scene=")) {
            sceneArgPath = std::filesystem::path(arg.substr(std::string_view("--scene=").size()));
            continue;
        }
        if (arg.starts_with("--")) {
            parseCollisionArg(arg, collisionDebugOptions);
            continue;
        }
        const std::filesystem::path candidate(argv[i]);
        if (packArgPath.empty() && projectArgPath.empty()) {
            const std::string ext = candidate.extension().string();
            if (ext == ".zip" || ext == ".ZIP") {
                packArgPath = candidate;
            } else {
                projectArgPath = candidate;
            }
        }
    }

    // explicit CLI arguments always take precedence over an adjacent pack
    if (packArgPath.empty() && projectArgPath.empty()) {
        const std::filesystem::path exePath = resolveExecutablePath(argc > 0 ? argv[0] : nullptr);
        packArgPath = kaira::runner::findAdjacentPack(exePath);
    }

    if (!packArgPath.empty()) {
        packSource = std::make_shared<kaira::runtime::ZipAssetSource>();
        std::string openError;
        if (!packSource->open(packArgPath, &openError)) {
            std::cerr << "failed to open pack '" << packArgPath.string() << "': " << openError << '\n';
            return 1;
        }

        kaira::shared::Project project;
        if (packSource->exists(kaira::shared::kBinaryProjectManifestFilename)) {
            std::vector<std::uint8_t> projectBytes;
            if (!packSource->readFile(kaira::shared::kBinaryProjectManifestFilename, projectBytes, &openError)) {
                std::cerr << "failed to read " << kaira::shared::kBinaryProjectManifestFilename << " from pack '" << packArgPath.string() << "': " << openError
                          << '\n';
                return 1;
            }
            const auto projectResult = kaira::shared::loadProjectBinaryFromBytes(projectBytes, project);
            if (!projectResult.ok) {
                std::cerr << "failed to parse " << kaira::shared::kBinaryProjectManifestFilename << " in pack '" << packArgPath.string()
                          << "': " << projectResult.error << '\n';
                return 1;
            }
        } else {
            std::string projectText;
            if (!packSource->readTextFile("project.kaira", projectText, &openError)) {
                std::cerr << "failed to read project.kaira from pack '" << packArgPath.string() << "': " << openError << '\n';
                return 1;
            }

            const auto projectResult = kaira::shared::loadProjectFromString(projectText, project);
            if (!projectResult.ok) {
                std::cerr << "failed to parse project.kaira in pack '" << packArgPath.string() << "': " << projectResult.error << '\n';
                return 1;
            }
        }

        if (!project.name.empty()) {
            windowTitle = project.name;
        }
        iconPath = project.icon;
        defaultTextureFilter = project.textureFilter;
        defaultGravity = project.gravity;
        if (!project.entryScene.empty()) {
            scenePath = project.entryScene;
        }
        if (!sceneArgPath.empty()) {
            scenePath = sceneArgPath;
        }
    } else if (!projectArgPath.empty()) {
        std::error_code ec;
        const std::filesystem::path absProjectPath = std::filesystem::absolute(projectArgPath, ec);
        projectDir = ec ? projectArgPath.parent_path() : absProjectPath.parent_path();
        kaira::shared::Project project;
        const auto projectResult = kaira::shared::loadProject(projectArgPath.string(), project);
        if (!projectResult.ok) {
            std::cerr << "failed to load project '" << projectArgPath.string() << "': " << projectResult.error << '\n';
            return 1;
        }

        if (!project.name.empty()) {
            windowTitle = project.name;
        }
        iconPath = project.icon;
        defaultTextureFilter = project.textureFilter;
        defaultGravity = project.gravity;

        if (!sceneArgPath.empty()) {
            scenePath = sceneArgPath;
            if (scenePath.is_relative()) {
                scenePath = projectDir / scenePath;
            }
        } else if (!project.entryScene.empty()) {
            scenePath = project.entryScene;
            if (scenePath.is_relative()) {
                scenePath = projectArgPath.parent_path() / scenePath;
            }
        }
    } else if (!sceneArgPath.empty()) {
        scenePath = sceneArgPath;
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
#ifdef KAIRA_RUNNER_HAS_DEFAULT_ICON
    engine.setWindowIconFromMemory(kaira::runtime::ui_theme::kKairaDefaultWindowIconBytes);
#endif
    engine.setCollisionDebugOptions(collisionDebugOptions);

    engine.scripts().setLogCallback([](kaira::runtime::ScriptLogLevel level, const std::string &message) {
        if (level == kaira::runtime::ScriptLogLevel::Error) {
            std::cerr << message << '\n';
        } else {
            // flush immediately so piped output shows up in the editor while the game runs
            std::cout << message << std::endl;
        }
    });
    if (packSource) {
        engine.resources().setAssetSource(packSource);
        engine.resources().setDefaultTextureFilter(defaultTextureFilter);
        engine.physics().setGravity(defaultGravity);
    } else if (!projectDir.empty()) {
        engine.resources().setProjectRoot(projectDir);
        engine.resources().setDefaultTextureFilter(defaultTextureFilter);
        engine.physics().setGravity(defaultGravity);
        engine.scripts().setBasePath(projectDir.string());
    }

    if (!iconPath.empty()) {
        std::vector<std::uint8_t> iconBytes;
        std::string iconError;
        if (!engine.resources().readAssetBytes(iconPath, iconBytes, &iconError)) {
            std::cerr << "warning: failed to read project icon '" << iconPath << "': " << iconError << '\n';
        } else if (!engine.setWindowIconFromMemory(iconBytes, &iconError)) {
            std::cerr << "warning: failed to apply project icon '" << iconPath << "': " << iconError << '\n';
        }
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
