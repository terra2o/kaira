<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# C++ Development

Kaira's runtime (`runtime/`) and shared library (`shared/`) use pure C++20 with no Qt or KDE Frameworks dependencies. You can build standalone game executables against `kaira::runtime` instead of writing gameplay in Lua, or mix C++ systems with Lua scripts in the same project.

## Licensing and Boundary

`shared/` and `runtime/` are licensed under MIT so games can link them statically or dynamically under any compatible license. `editor/` and `tools/` are licensed under GPL-3.0-or-later.

The editor uses Qt6 Widgets and KDE Frameworks 6. Exported C++ games link only `kaira::runtime` (which transitively links `kaira::shared`) and never pull in Qt or KDE Frameworks.

## C++ vs. Lua vs. Hybrid Mode

Choose Lua when you want fast iteration inside the editor's **Script** view (`Ctrl+2`), Inspector-exposed `exports { ... }` properties, and launching directly with **Play** (`F5`).

Choose C++ when you want compile-time type safety, direct access to the EnTT registry, custom data structures, or tighter integration with C++ libraries.

You can also run both together. Leave `Engine::setScriptsEnabled(true)` (the default) to let `.lua` scripts handle per-entity behavior while C++ manages core simulation, rendering overlays, or shared systems. Call `engine.setScriptsEnabled(false)` when your game runs entirely in C++.

```{note}
In the Kaira editor, select **C++20** or **Hybrid (C++20 + Lua)** when creating a project (or change **Scripting Mode** in **Project Settings...**). The editor generates starter `CMakeLists.txt` and `src/main.cpp` files, builds the project in the background with **Build Project** (`Ctrl+Shift+B`), streams compiler output into the **Output** panel, and rebuilds automatically when you press **Play** (`F5`).
```

## Project Layout and CMake Setup

Kaira does not currently export a `kairaConfig.cmake` package for `find_package`. Add Kaira as a subdirectory in your game's `CMakeLists.txt` with the editor, runner, and tests disabled. When the editor builds a C++ or hybrid project, it passes `-DKAIRA_SOURCE_DIR=<path>` from **Settings -> Paths -> Kaira source directory** (or the dev build's source directory when unset):

```cmake
cmake_minimum_required(VERSION 3.21)
project(my_kaira_game LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(KAIRA_BUILD_EDITOR OFF CACHE BOOL "" FORCE)
set(KAIRA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(KAIRA_BUILD_RUNTIME_RUNNER OFF CACHE BOOL "" FORCE)
set(KAIRA_BUILD_TESTS OFF CACHE BOOL "" FORCE)

set(KAIRA_SOURCE_DIR "" CACHE PATH "Path to the Kaira source directory")
if(KAIRA_SOURCE_DIR AND EXISTS "${KAIRA_SOURCE_DIR}/CMakeLists.txt")
    add_subdirectory("${KAIRA_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/kaira" EXCLUDE_FROM_ALL)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/kaira/CMakeLists.txt")
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/external/kaira" "${CMAKE_BINARY_DIR}/kaira" EXCLUDE_FROM_ALL)
else()
    message(FATAL_ERROR "Set -DKAIRA_SOURCE_DIR=/path/to/kaira or place Kaira at external/kaira")
endif()

add_executable(my_game src/main.cpp)
target_link_libraries(my_game PRIVATE kaira::runtime)
```

## Editor Build Workflow

1. Create a C++20 or hybrid project from **File -> New Project...**, or switch **Scripting Mode** in **Project Settings...** and run **Create Starter C++ Setup...** in the **FileSystem** panel (C++ actions stay hidden for Lua-only projects).
2. Configure **Scripting Mode**, **C++ Build Directory**, **C++ CMake Target**, and **C++ Executable Path** in **Project Settings...**.
3. Configure global build type (`Debug`, `Release`, or `RelWithDebInfo`), CMake executable, and optional C/C++ compiler overrides in **Settings -> Build**.
4. Open `.hpp`, `.cpp`, `.cmake`, and `CMakeLists.txt` files directly from **FileSystem** in the built-in **Script** editor (`KTextEditor`).
5. Trigger **Build Project** (`Ctrl+Shift+B`) from the menu or toolbar to configure and compile in the background while output streams to the **Output** panel (this button stays hidden for Lua-only projects, and **Debug -> Visible Collisions on Run** is disabled for C++20 and hybrid projects because custom executables control their own CLI flags).
6. Press **Play** (`F5`). If sources changed or no executable exists, the editor builds first and aborts the launch if compilation fails.

Linking `kaira::runtime` provides:

- Public include paths for `runtime/include/`, `shared/include/`, and vendored EnTT (`third_party/entt`).
- GLM compile definitions `GLM_FORCE_RADIANS` and `GLM_FORCE_DEPTH_ZERO_TO_ONE` via `kaira::shared`.
- Static linking of Kaira's runtime systems (SDL3 windowing and input, Vulkan renderer, Box2D v3 physics, miniaudio backend, RmlUi context, and tmxlite tilemaps).

Install these host dependencies before configuring:

- CMake 3.21 or newer
- A C++20 compiler
- SDL3
- Vulkan SDK headers and loader
- GLM
- Box2D v3
- FreeType
- `glslc` (shaderc) or `glslangValidator` (glslang)

Qt6 and KDE Frameworks are not required when `KAIRA_BUILD_EDITOR=OFF`.

## Engine Lifecycle

A standalone C++ executable follows the same startup sequence as `runtime/runner/main.cpp`:

1. Load `project.kaira` with `kaira::shared::loadProject`.
2. Initialize `kaira::runtime::Engine` with `engine.init(title, width, height)`.
3. Configure `engine.resources()`, `engine.physics()`, and script execution (`engine.setScriptsEnabled(false)` for C++-only games, or `engine.scripts().setBasePath(...)` when using Lua).
4. Load the entry `.kscene` file with `engine.loadScene(path, &error)`, or build a `kaira::shared::Scene` in memory and call `engine.instantiateScene(scene)`.
5. Register `setUpdateCallback`, `setFixedUpdateCallback`, and optionally `setRenderCallback`.
6. Loop `while (engine.pollEvents()) { engine.update(); engine.renderFrame(); }`.
7. Call `engine.shutdown()`.

## Update Loop and Callbacks

`Engine::update()` ticks `FrameTimer`, runs zero or more fixed-timestep steps (default `1/60s`, capped at `8` steps per frame), and runs the variable update callback once per frame.

- `setUpdateCallback(std::function<void(double deltaTime)>)` runs once per rendered frame. Read edge-triggered inputs (`isKeyPressed`, `isMouseButtonPressed`, `isMouseButtonReleased`) here, update UI, and drive frame-tied visual effects.
- `setFixedUpdateCallback(std::function<void(double fixedDeltaTime)>)` runs on the fixed simulation accumulator alongside Box2D physics. On high-refresh displays it can run zero times on a given frame; after a slow frame it can run multiple times with the same `fixedDeltaTime`. Apply physics velocity, forces, impulses, and `moveAndSlide` calls here.
- `setRenderCallback(std::function<void(double interpolationAlpha)>)` runs before drawing each frame. Use it to queue debug overlays with `addOverlayLine`, `addOverlayQuad`, `addOverlayCircleOutline`, `addOverlayFilledPolygon`, or `addOverlayFilledCircle`.

Because fixed updates can be skipped on fast frames, capture one-shot presses in `setUpdateCallback` into a boolean flag and consume that flag in `setFixedUpdateCallback`. Held-state queries (`isKeyDown`, `isMouseButtonDown`) remain safe in `setFixedUpdateCallback`.

Adjust timing with `setFixedDeltaTime(seconds)` and `setMaxFixedStepsPerFrame(maxSteps)`.

## Scene and ECS Access

`Engine::runtimeScene()` returns the active `kaira::runtime::RuntimeScene`, backed by an `entt::registry`.

Use `RuntimeScene` helpers for entity creation, lookup, and teardown:

- `createEntity(name, transform, parentId)` allocates a fresh `EntityId` and attaches `IdComponent`, `NameComponent`, `TransformComponent`, `HierarchyComponent`, and `WorldTransformComponent`.
- `addComponent<T>(entity, args...)`, `getComponent<T>(entity)`, `hasComponent<T>(entity)`, and `removeComponent<T>(entity)` manage runtime components on an entity.
- `findEntity(entityId)` maps a serialized `kaira::shared::EntityId` to an `entt::entity` handle, or `entt::null` if missing.
- `instantiatePrefabFromFile(path, rootTransform, applyRootTransform, parentId, &outError)` appends a `.kscene` prefab with remapped IDs, parents, signal targets, and animation track targets.
- `destroyEntitySubtree(root)` removes an entity and its descendants from the registry and lookup map.
- `registry()` exposes the underlying `entt::registry` directly for views and queries.

`TransformComponent` stores an entity's local position, rotation, and scale. `WorldTransformComponent` stores the cached world-space 3x3 matrix computed by `updateWorldTransforms()`.

When you attach physics components (`RigidBody2DComponent`, `StaticBody2DComponent`, `AnimatableBody2DComponent`, `CharacterBody2DComponent`, `Area2DComponent`, or `Collider2DComponent`) from C++ after scene load, register them with the physics world using `engine.physics().syncEntitiesFromScene(scene, entityIds, &engine.resources())` or one of the `PhysicsWorld2D::createBodyForEntity` overloads.

## Worked Examples

### Minimal C++ Game Entry Point

This executable loads a `project.kaira` manifest, disables Lua scripting, opens the project's entry scene, and runs the frame loop:

```cpp
#include "kaira/runtime/engine.hpp"
#include "kaira/shared/project_serializer.hpp"

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char *argv[])
{
    if (argc < 2) {
        std::cerr << "usage: my_game <path/to/project.kaira>\n";
        return 1;
    }

    const std::filesystem::path projectPath(argv[1]);
    const std::filesystem::path projectDir = std::filesystem::absolute(projectPath).parent_path();

    kaira::shared::Project project;
    const auto loadResult = kaira::shared::loadProject(projectPath.string(), project);
    if (!loadResult.ok) {
        std::cerr << "failed to load project: " << loadResult.error << '\n';
        return 1;
    }

    kaira::runtime::Engine engine;
    if (!engine.init(project.name.c_str(), 1280, 720)) {
        return 1;
    }

    engine.setScriptsEnabled(false);
    engine.resources().setProjectRoot(projectDir);
    engine.resources().setDefaultTextureFilter(project.textureFilter);
    engine.physics().setGravity(project.gravity);

    std::filesystem::path scenePath(project.entryScene);
    if (scenePath.is_relative()) {
        scenePath = projectDir / scenePath;
    }

    std::string sceneError;
    if (!engine.loadScene(scenePath.string(), &sceneError)) {
        std::cerr << "failed to load scene: " << sceneError << '\n';
        engine.shutdown();
        return 1;
    }

    while (engine.pollEvents()) {
        engine.update();
        engine.renderFrame();
    }

    engine.shutdown();
    return 0;
}
```

### Moving an Entity with Keyboard Input

Query `engine.input()` inside `setUpdateCallback` and mutate the entity's `TransformComponent`:

```cpp
#include "kaira/runtime/engine.hpp"

void bindPlayerMovement(kaira::runtime::Engine &engine, entt::entity player, float speed)
{
    engine.setUpdateCallback([&engine, player, speed](double dt) {
        auto *transform = engine.runtimeScene().getComponent<kaira::runtime::TransformComponent>(player);
        if (transform == nullptr) {
            return;
        }

        const auto &input = engine.input();
        const float step = speed * static_cast<float>(dt);

        if (input.isKeyDown(kaira::runtime::KeyCode::D) || input.isKeyDown(kaira::runtime::KeyCode::Right)) {
            transform->local.position.x += step;
        }
        if (input.isKeyDown(kaira::runtime::KeyCode::A) || input.isKeyDown(kaira::runtime::KeyCode::Left)) {
            transform->local.position.x -= step;
        }
        if (input.isKeyDown(kaira::runtime::KeyCode::W) || input.isKeyDown(kaira::runtime::KeyCode::Up)) {
            transform->local.position.y += step;
        }
        if (input.isKeyDown(kaira::runtime::KeyCode::S) || input.isKeyDown(kaira::runtime::KeyCode::Down)) {
            transform->local.position.y -= step;
        }
    });
}
```

### Jumping with a Dynamic Rigid Body 2D

Capture the jump press in `setUpdateCallback` and apply the velocity change in `setFixedUpdateCallback`:

```cpp
#include "kaira/runtime/engine.hpp"

struct JumpState {
    bool pendingJump = false;
};

void bindPlayerJump(kaira::runtime::Engine &engine, kaira::shared::EntityId playerId, JumpState &state, float jumpSpeed)
{
    engine.setUpdateCallback([&engine, &state](double) {
        if (engine.input().isKeyPressed(kaira::runtime::KeyCode::Space)) {
            state.pendingJump = true;
        }
    });

    engine.setFixedUpdateCallback([&engine, playerId, &state, jumpSpeed](double) {
        if (!state.pendingJump) {
            return;
        }
        state.pendingJump = false;

        if (!engine.physics().isGrounded(playerId)) {
            return;
        }

        kaira::shared::Vec2 velocity = engine.physics().linearVelocity(playerId);
        velocity.y = jumpSpeed;
        engine.physics().setLinearVelocity(playerId, velocity);
    });
}
```

### Connecting and Emitting Signals

`SignalDispatcher` is shared across C++ systems and Lua scripts. Use `std::visit` to inspect `SignalArg` payloads:

```cpp
#include "kaira/runtime/engine.hpp"

#include <iostream>
#include <span>
#include <variant>

void bindAreaTrigger(kaira::runtime::Engine &engine, kaira::shared::EntityId areaId, kaira::shared::EntityId listenerId)
{
    engine.signalDispatcher().connect(
        areaId,
        "body_entered",
        [](std::span<const kaira::runtime::SignalArg> args) {
            if (args.empty()) {
                return;
            }
            std::visit(
                [](const auto &value) {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<T, kaira::runtime::SignalEntityRef>) {
                        std::cout << "entity entered: " << value.id << '\n';
                    }
                },
                args[0]);
        },
        listenerId);
}
```

## Current Constraints

- No `find_package(Kaira)` install config exists yet; integrate Kaira with `add_subdirectory` or `-DKAIRA_SOURCE_DIR`.
- C++ projects compile into standalone executables; dynamic plugin hot-reload and running user C++ inside the editor's embedded 2D viewport are not supported.
- Kaira targets 2D games only; 3D APIs are not part of the runtime.
- `kaira::runtime` does not expose Box2D or Vulkan headers in its public `include/` directory.
