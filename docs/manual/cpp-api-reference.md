<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# C++ API Reference

This page summarizes Kaira's public C++20 runtime and shared headers by subsystem. For complete parameter lists, overloads, default values, and struct fields, generate the Doxygen API docs directly from the headers:

```bash
cmake -S . -B build -DKAIRA_BUILD_DOCS=ON
cmake --build build --target docs
```

Doxygen writes HTML output to `build/docs/html/`.

## Engine

Header: `runtime/include/kaira/runtime/engine.hpp`

`kaira::runtime::Engine` owns the window, Vulkan renderer, scene, physics world, audio engine, script engine, signal dispatcher, tween manager, and UI context.

| Group | Key Methods and Types |
| --- | --- |
| Lifecycle | `init`, `initEmbedded`, `resize`, `shutdown`, `isInitialized` |
| Loop and callbacks | `pollEvents`, `update`, `renderFrame`, `setUpdateCallback`, `setFixedUpdateCallback`, `setRenderCallback` |
| Timing | `setFixedDeltaTime`, `fixedDeltaTime`, `setMaxFixedStepsPerFrame`, `maxFixedStepsPerFrame`, `interpolationAlpha`, `frameTimer`, `fixedTimestep` |
| Scene and camera | `loadScene`, `instantiateScene`, `runtimeScene`, `camera`, `setCamera`, `setUseSceneCamera`, `useSceneCamera` |
| Subsystems | `resources`, `audio`, `physics`, `scripts`, `signalDispatcher`, `tweens`, `ui`, `input` |
| Scripting toggle | `setScriptsEnabled`, `scriptsEnabled` |
| Embedded input | `forwardKeyEvent`, `forwardTextInput`, `forwardMouseButtonEvent`, `forwardMouseMotion`, `forwardMouseWheel`, `forwardFocusLost` |
| Debug overlays | `clearOverlays`, `addOverlayLine`, `addOverlayQuad`, `addOverlayCircleOutline`, `addOverlayFilledPolygon`, `addOverlayFilledCircle`, `setCollisionDebugOptions`, `collisionDebugOptions`, `setCollisionDebugEnabled`, `collisionDebugEnabled`, `drawCollisionDebugOverlays` |

`loadScene` accepts `SceneLoadOptions` (`stopMusic = true` by default).

## Runtime Scene and Components

Header: `runtime/include/kaira/runtime/runtime_scene.hpp`

`kaira::runtime::RuntimeScene` wraps an EnTT registry (`entt::registry`) and maintains a lookup map from `kaira::shared::EntityId` to `entt::entity`.

| Group | Key Methods and Types |
| --- | --- |
| Scene loading | `loadResolvedFromFile`, `instantiate`, `loadFromFile`, `sourcePath`, `name`, `empty`, `clear` |
| Entities and components | `allocateEntityId`, `createEntity`, `setParent`, `getParent`, `getChildren`, `findChild`, `findByPath`, `isDescendantOf`, `isEntityVisibleInHierarchy`, `isEntityEnabledInHierarchy`, `addComponent<T>`, `removeComponent<T>`, `hasComponent<T>`, `getComponent<T>`, `addComponentFromData`, `findEntity`, `collectSubtree`, `destroyEntities`, `destroyEntitySubtree`, `registry` |
| Prefabs | `instantiatePrefab`, `instantiatePrefabFromFile`, `SpawnResult` |
| Transforms and camera | `updateWorldTransforms`, `findPrimaryCamera`, `buildPrimaryCamera` |
| Scene lighting | `setLightingEnabled`, `lightingEnabled`, `setAmbientColor`, `ambientColor`, `setAmbientIntensity`, `ambientIntensity`, `setLightingQuality`, `lightingQuality` |

Runtime component structs live in `kaira::runtime`:

| Category | Components |
| --- | --- |
| Core | `IdComponent`, `NameComponent`, `TransformComponent`, `HierarchyComponent`, `WorldTransformComponent` |
| Rendering and animation | `SpriteComponent`, `AnimatedSprite2DComponent`, `AnimationPlayerComponent`, `Camera2DComponent`, `TilemapComponent`, `ParticleEmitter2DComponent` |
| 2D lighting | `PointLight2DComponent`, `DirectionalLight2DComponent`, `LightOccluder2DComponent` |
| Physics | `Collider2DComponent`, `Area2DComponent`, `CharacterBody2DComponent`, `StaticBody2DComponent`, `AnimatableBody2DComponent`, `RigidBody2DComponent` |
| Audio, scripting, signals | `AudioSourceComponent`, `ScriptComponent`, `SignalConnectionsComponent` |

## Input

Header: `runtime/include/kaira/runtime/input.hpp`

`kaira::runtime::Input` provides read-only queries for the current frame. Retrieve it with `engine.input()`.

| Group | Key Methods and Types |
| --- | --- |
| Enums | `KeyCode`, `MouseButton`, `GamepadButton`, `GamepadAxis` |
| Keyboard and text | `isKeyDown`, `isKeyPressed`, `isKeyReleased`, `textInput`, `isCharPressed` |
| Mouse | `isMouseButtonDown`, `isMouseButtonPressed`, `isMouseButtonReleased`, `mousePosition`, `mouseDelta`, `scrollDelta` |
| Gamepad | `gamepadCount`, `isGamepadConnected`, `isGamepadButtonDown`, `isGamepadButtonPressed`, `isGamepadButtonReleased`, `gamepadAxis` |

## Physics (2D)

Header: `runtime/include/kaira/runtime/physics_world.hpp`

`kaira::runtime::PhysicsWorld2D` wraps Box2D v3 without exposing Box2D headers. Retrieve it with `engine.physics()`.

| Group | Key Methods and Types |
| --- | --- |
| World lifecycle | `init`, `shutdown`, `isInitialized`, `setGravity`, `gravity`, `step` |
| Bodies and sync | `createBodyForEntity`, `createTilemapBody`, `destroyBodyForEntity`, `hasBody`, `clearBodies`, `syncFromScene`, `syncEntitiesFromScene`, `syncAnimatableBodies`, `syncToScene`, `setBodyTransform` |
| Motion and forces | `setLinearVelocity`, `linearVelocity`, `setAngularVelocity`, `angularVelocity`, `applyForce`, `applyImpulse`, `applyTorque`, `moveAndSlide` |
| Queries | `raycastClosest`, `isGrounded`, `overlapAabb` |
| Events | `setContactBeginCallback`, `setContactEndCallback`, `setSensorBeginCallback`, `setSensorEndCallback`, `CollisionEvent2D` |
| Debug draw | `debugDraw`, `CollisionDebugOptions`, `CollisionDebugDrawSink` |

## Audio

Header: `runtime/include/kaira/runtime/audio_engine.hpp`

`kaira::runtime::AudioEngine` manages sound effects, streaming music, and mixing buses. Retrieve it with `engine.audio()`.

| Group | Key Methods |
| --- | --- |
| Lifecycle | `init`, `shutdown`, `isInitialized` |
| Buses | `addBus`, `removeBus`, `hasBus`, `busNames`, `setBusSend`, `busSend`, `setBusVolumeDb`, `busVolumeDb`, `setBusMuted`, `isBusMuted`, `setBusSolo`, `isBusSolo` |
| Playback | `playSound`, `playSource`, `stopAllSources`, `playMusic`, `stopMusic`, `pauseMusic`, `resumeMusic`, `isMusicPlaying` |
| Conversion | `dbToLinear`, `linearToDb` |

## Signals

Header: `runtime/include/kaira/runtime/signal_dispatcher.hpp`

`kaira::runtime::SignalDispatcher` delivers per-entity signals shared between C++ systems and Lua scripts. Retrieve it with `engine.signalDispatcher()`.

| Item | Description |
| --- | --- |
| `SignalEntityRef` | Wrapper holding a `kaira::shared::EntityId` inside a signal argument. |
| `SignalArg` | `std::variant` supporting `std::monostate`, `bool`, `std::int64_t`, `double`, `shared::Vec2`, `shared::Vec4`, `std::string`, and `SignalEntityRef`. |
| `connect` | Registers a callback for `(emitter, signal)`, optionally owned by `listener` with a cleanup hook. Returns `SignalConnectionId`. |
| `disconnect` / `disconnectAllForEntity` / `clear` | Removes one connection, all connections involving an entity, or every connection. |
| `emitSignal` | Invokes callbacks connected to `(emitter, signal)` with `std::span<const SignalArg>`. |
| `setErrorCallback` | Receives runtime diagnostics such as recursion limit errors (`kMaxEmitDepth = 32`). |

## Tweens

Header: `runtime/include/kaira/runtime/tween.hpp`

`kaira::runtime::TweenManager` owns active `Tween` instances ticked inside `Engine::update()`. Retrieve it with `engine.tweens()`.

| Group | Key Methods and Types |
| --- | --- |
| Manager | `createTween`, `findTween`, `kill`, `update`, `clear`, `activeCount` |
| Easing | `EaseType`, `evaluateEase`, `easeTypeFromString` |
| Tween builders | `setEase`, `parallel`, `setLoops`, `tweenFloat`, `tweenVec2`, `tweenVec4`, `tweenProperty`, `tweenInterval`, `tweenCallback`, `onComplete` |
| Playback | `pause`, `resume`, `kill`, `isRunning`, `isPaused`, `isFinished`, `isKilled`, `advance` |

## In-Game UI

Header: `runtime/include/kaira/runtime/ui_context.hpp`

`kaira::runtime::UiContext` wraps RmlUi documents, fonts, data models, and named UI events. Retrieve it with `engine.ui()`.

| Group | Key Methods and Types |
| --- | --- |
| Documents | `loadDocumentFromFile`, `loadDocumentFromMemory`, `unloadDocument`, `setDocumentVisible`, `clearDocuments`, `UiDocumentHandle` |
| Theme and assets | `setResourceManager`, `setDefaultThemeEnabled`, `defaultThemeEnabled`, `setBaseStyleSheet`, `builtinUiTemplates` |
| Fonts | `loadFontFaceFromMemory`, `loadFontFaceFromFile`, `loadSystemFallbackFont`, `hasFallbackFont` |
| Data models | `createDataModel`, `removeDataModel`, `hasDataModel`, `setDataModelValue`, `getDataModelValue`, `bindDataModelEvent`, `clearDataModels`, `UiValue` |
| Events | `setSignalDispatcher`, `subscribeEvent`, `unsubscribeEvent`, `clearEventListeners`, `emitEvent` |

## Project and Scene Serialization (`kaira::shared`)

Headers: `shared/include/kaira/shared/project.hpp`, `shared/include/kaira/shared/project_serializer.hpp`, `shared/include/kaira/shared/scene_serializer.hpp`

| Symbol | Purpose |
| --- | --- |
| `kaira::shared::Project` | Metadata struct matching `project.kaira` (`name`, `entryScene`, `textureFilter`, `gravity`, `scriptingMode`, `cppBuildDir`, `cppTarget`, `cppExecutable`, `formatVersion`, `kairaVersion`). |
| `kaira::shared::ScriptingMode` | `Lua`, `Cpp`, or `Hybrid` project execution mode. |
| `kaira::shared::loadProject` / `saveProject` | Reads or writes `project.kaira` and returns `ProjectIoResult`. |
| `kaira::shared::loadScene` / `saveScene` | Reads or writes a `.kscene` file into a `kaira::shared::Scene` and returns `SceneIoResult`. |
| `kaira::shared::TextureFilter` | `Linear` or `Nearest` default sampling filter. |
