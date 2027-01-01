# Runtime Architecture

## Component Boundary

```text
shared/  (MIT, pure C++20, GLM)
   ^
   |
runtime/ (MIT, pure C++20, SDL3, Vulkan, EnTT)
   ^
   |
editor/  (GPL-3.0-or-later, Qt6 Widgets + KF6)
```

`shared/` and `runtime/` never include Qt or KDE Frameworks headers. The editor is gated behind `KAIRA_BUILD_EDITOR` so games and the runtime can be built cleanly on systems without Qt or KF6.

## Engine Lifecycle

`kaira::runtime::Engine` (`runtime/include/kaira/runtime/engine.hpp`) supports two initialization modes:
- `init(title, width, height)`: opens a standalone SDL3 window with a Vulkan renderer.
- `initEmbedded(NativeWindowHandle)`: attaches the Vulkan renderer to an existing native window (used by the editor's `ViewportWindow`).

The editor passes platform handles (`Wayland`, `X11`, `Win32`, `Metal`) via `NativeWindowHandle`.

## Runtime Scene

- `kaira::shared::Scene` is the serialized authoring format used for `.kscene` I/O and editor editing.
- `kaira::runtime::RuntimeScene` (`runtime/include/kaira/runtime/runtime_scene.hpp`) is the EnTT-backed runtime scene used for both simulation and rendering.
- `RuntimeScene::instantiate()` creates entities in two passes so parent order in `.kscene` files never matters, drops missing or cyclic parent links, and computes initial `WorldTransformComponent` matrices.
- `RuntimeScene::instantiatePrefab()`, `instantiatePrefabFromFile()`, and `instantiatePrefabFromSource()` append resolved `.kscene` (or cooked `.ksceneb` when packed) prefabs into an active scene with freshly allocated `EntityId` values and remapped parent links, `SignalConnectionsComponent` targets, and `AnimationPlayerComponent` track targets.
- `RuntimeScene::createEntity()` allocates a fresh `EntityId`, attaches the core identity/name/transform/hierarchy components, validates `parentId`, and updates world transforms. `RuntimeScene::addComponent<T>()`, `removeComponent<T>()`, `hasComponent<T>()`, `getComponent<T>()`, and `addComponentFromData()` manage runtime components directly on an entity.
- `ScriptEngine::createEntity()`, `addComponent()`, `removeComponent()`, and `hasComponent()` (exposed to Lua as `scene.createEntity(name?, x?, y?, rotation?, parent?)`, `entity:addComponent(typeName, options?)`, `entity:removeComponent(typeName)`, and `entity:hasComponent(typeName)`) use strictly `snake_case` component type names matching `.kscene` directives and keep `PhysicsWorld2D` (including child `collider2d` shapes), sprite/property animations, `AudioEngine`, the added camera's state, and script instances synchronized. Adding a `"script"` component immediately loads the script (applying `properties` overrides before `onReady()`) and calls `onReady()`; removing it invokes `onDestroy()` and releases its Lua environment. The Lua options table supports `SpriteComponent.shaderParams`, `AnimatedSprite2DComponent.clips`, `AnimationPlayerComponent.clips` (including nested `tracks` and `keyframes`), `ScriptComponent.properties`, and `TilemapComponent.textureFilter` (`"inherit"`, `"linear"`, or `"nearest"`).
- `PhysicsWorld2D::syncEntitiesFromScene()` creates bodies and child collider shapes for a subset of entities without clearing existing bodies.
- `ScriptEngine::spawnPrefab()` resolves a prefab path, instantiates it, syncs physics, initializes sprite/property animations, loads scripts, binds authored signal connections, optionally starts `playOnStart` audio sources, and calls `onReady()`.
- `ScriptEngine::queueDestroy()` / `flushPendingDestroys()` defer subtree teardown until the end of `ScriptEngine::update()`, `ScriptEngine::fixedUpdate()`, `ScriptEngine::bindScene()`, and `Engine::update()`. Each entity in the subtree runs `onDestroy()`, disconnects signals, destroys its physics body, and is removed from `RuntimeScene`.
- `RuntimeScene::sourcePath()` tracks the `.kscene` file a scene was loaded from. `Engine::loadScene()` validates and resolves the target file via `RuntimeScene::loadResolvedFromFile()` before tearing down the running scene, and takes `SceneLoadOptions` (`stopMusic = true` by default). `ScriptEngine::setSceneChangeHandler()` connects Lua `scene.change(path, stopMusic?)` and `scene.reload(stopMusic?)` to deferred transitions flushed after `flushPendingDestroys()`, guarded by a recursion limit (`kMaxSceneChangeDepth = 8`).
- `Engine` owns a single `RuntimeScene` exposed via `loadScene()`, `instantiateScene()`, and `runtimeScene()`. `VulkanRenderer` reads `WorldTransformComponent` directly from that registry.

## Timing and Update Loop

- `FrameTimer` (`runtime/include/kaira/runtime/frame_timer.hpp`) tracks monotonic delta time, clamped delta time, elapsed time, and smoothed FPS.
- `FixedTimestep` accumulates frame delta time and computes how many fixed-interval simulation steps to run per frame (default `1/60s`, capped at `8` steps/frame to prevent catch-up spirals).
- `Engine::update()` ticks `FrameTimer`, advances `FixedTimestep`, and invokes the registered `FixedUpdateCallback` once per fixed step, independently from `Engine::renderFrame()`.
- Embedded editor viewports in edit mode can call `renderFrame()` without calling `update()`.

## Shaders and Buffers

- GLSL shaders live in `runtime/shaders/` (`sprite.vert`, `sprite.frag`, `rmlui.vert`, `rmlui.frag`).
- `runtime/cmake/EmbedSpirv.cmake` compiles shaders to SPIR-V and embeds them into the runtime build.
- Buffer management lives in `runtime/src/vulkan_buffer.hpp` and `runtime/src/vulkan_buffer.cpp`.
- 2D sprite/quad batching lives in `runtime/src/sprite_batch.hpp` and `runtime/src/sprite_batch.cpp`, merging consecutive quads that share a texture descriptor set into a single indexed draw call.
- `VulkanRenderer` owns the swapchain image views, render pass, framebuffers, and 2D alpha-blended graphics pipeline with dynamic viewport/scissor state and a 128-byte push constant layout (`SpritePushConstants` at offset 0 for vertex `viewProj`, `SpriteMaterialPushConstants` at offset 64 for fragment `time` and `params[3]`). Custom sprite fragment shaders share `sprite.vert`, batch by `(pipeline, textureSet, materialConstants)` in `SpriteBatch`, rebuild automatically when the swapchain format changes, and fall back to `sprite.frag` on load or pipeline errors.

## 2D Lighting

- Pure CPU geometry and attenuation helpers live in `runtime/include/kaira/runtime/lighting2d.hpp` and `runtime/src/lighting2d.cpp`: `computeEffectiveAmbient()` sums scene ambient color with enabled `DirectionalLight2DComponent` contributions, `extractOccluderEdges()` converts `Box`, `Circle` (16 segments), and `Polygon` occluders into world-space edges with normalized CCW winding for closed shapes, `extractTilemapOccluderEdgeGroups()` converts visible `ObjectLayer::isOccluder` shapes from `TilemapComponent` maps into per-object edge lists for AABB culling, and `buildShadowVolumeTriangles()` extrudes back-facing (or open double-sided) edges away from each light.
- When `RuntimeScene::lightingEnabled()` is true, `VulkanRenderer` allocates an offscreen lightmap color target and stencil attachment in `drawFrame()` (lazy init, recreated automatically on swapchain extent or `LightingQuality` change). `LightingQuality::Quality` uses full resolution with `VK_FORMAT_R16G16B16A16_SFLOAT` (`VK_FORMAT_R8G8B8A8_UNORM` fallback); `LightingQuality::Performance` uses half resolution with `VK_FORMAT_R8G8B8A8_UNORM`.
- The lightmap pass runs before the main swapchain render pass so the main pass stays unsplit. Each point light is scissor-clipped to its screen-space AABB in lightmap pixels; shadow-casting lights clear stencil inside the scissor rect, draw extruded shadow volumes with `colorWriteMask = 0` and stencil `REPLACE 1`, then draw the radial falloff quad additively where stencil equals `0`.
- Inside the main render pass, sprites, tilemaps, and non-additive particles flush before the multiplicative fullscreen-triangle composite (`DST_COLOR * ZERO`), while additive particles, overlays, and RmlUi draw after it so emissive effects and UI remain unlit. When `lightingEnabled` is false, the lightmap pass is skipped and all draw items stay in a single layer-sorted pass.

## In-Game UI (RmlUi)

- RmlUi 6.1 (MIT) is vendored in `third_party/rmlui/` and built statically with FreeType enabled and no samples, tests, or built-in backends.
- `UiContext` (`runtime/include/kaira/runtime/ui_context.hpp`) exposes a backend-agnostic Pimpl API using opaque `UiDocumentHandle` handles (no RmlUi or Vulkan headers leak to callers).
- Private backend code lives in `runtime/src/`: `RmlVulkanRenderInterface` (`rmlui_vulkan_backend.*`), `RmlSystemInterface` (`rmlui_system_interface.*`), `rmlui_input.*`, and `UiContextInternal` (`ui_context_internal.hpp`).
- `RmlVulkanRenderInterface` uses a dedicated premultiplied-alpha Vulkan pipeline (`rmlui.vert`, `rmlui.frag`), a freeable descriptor pool for font atlases and UI textures, pixel-to-Vulkan-NDC projection with clamped scissor clipping, and deferred GPU buffer/texture releases flushed after the frame fence signals.
- `Engine` owns a `UiContext` exposed via `ui()`, initializes it in both `init()` and `initEmbedded()`, updates it in `Engine::update()`, forwards standalone SDL and embedded input events, renders UI as the final pass inside the main render pass, and shuts it down before `VulkanRenderer::shutdown()`.
- `UiContext` exposes dynamic data models (`createDataModel()`, `setDataModelValue()`, `getDataModelValue()`, `bindDataModelEvent()`) backed by RmlUi `BindFunc` (supporting two-way bindings) and named event listeners (`subscribeEvent()`, `unsubscribeEvent()`, `emitEvent()`). Emitted UI events are forwarded to `SignalDispatcher` under `kUiSignalEmitterId` and exposed to Lua via the `ui` module (`ScriptEngine::setUiContext()`). `ScriptEngine::clearScene()` removes Lua `ui.on` subscriptions without closing C++-owned documents or data models.
- `UiContext::setResourceManager()` attaches the runtime `ResourceManager` (wired in `Engine::init()` and `Engine::initEmbedded()`), and `RmlSystemInterface::JoinPath()` resolves relative document, font, stylesheet, template, and UI texture paths against `project.kaira` while keeping literal filesystem absolute paths and virtual `?kaira/` URIs intact.
- Kaira embeds a default RCSS theme (`runtime/ui/kaira_default.rcss` via `runtime/cmake/EmbedText.cmake`) styled with pure vertex geometry (`vertical-gradient` / `horizontal-gradient`, asymmetric 1px bevel borders, `border-radius`, and flexbox layout/component classes including `.vbox`, `.hbox`, `.center`, `.spacer`, `.form-row`, `.form-label`, `.btn-row`, `.grid-2`, `.grid-3`, `.scroll-y`, spacing modifiers, `.card`, `.dialog`, `.dialog-body`, `.dialog-footer`, `.modal-backdrop`, `.badge`, `.divider`, `.stat-chip`, and `.toast`). It is enabled by default and merged underneath each document's own stylesheet so author rules always override it; callers can toggle it with `UiContext::setDefaultThemeEnabled()` (or Lua `ui.setDefaultTheme()`) or replace it via `UiContext::setBaseStyleSheet()`. Built-in `?kaira/check`, `?kaira/radio_dot`, and `?kaira/chevron_down` glyphs are generated procedurally in `runtime/src/rmlui_theme_icons.cpp` and uploaded in `RmlVulkanRenderInterface::LoadTexture()`.
- Embedded reusable RmlUi `<template>` files live in `runtime/ui/templates/*.rml`, are registered in `runtime/src/rmlui_builtin_templates.cpp`, and are served from memory under `?kaira/templates/...` by `RmlFileInterface` (`runtime/src/rmlui_file_interface.*`). When a `ResourceManager` is attached, a matching file under `kaira/templates/...` in the project root overrides the embedded copy, and `UiContext::setResourceManager()` clears RmlUi's template cache so overrides take effect cleanly.
- Kaira embeds a fallback font (`runtime/ui/fonts/Cantarell-Regular.otf`, SIL OFL-1.1, via `runtime/cmake/EmbedBinary.cmake`) and registers it automatically when RmlUi initializes under both `"Cantarell"` and `"sans-serif"` (with `fallbackFace = true` on `"sans-serif"`). `runtime/ui/kaira_default.rcss` sets `font-family: "sans-serif";` on `body` because RmlUi does not support comma-separated `font-family` fallback lists and only consults `fallback_face` entries for missing glyphs in an already matched face. `UiContext::hasFallbackFont()` reports registration status, and `UiContext::loadSystemFallbackFont()` exposes optional host system font discovery (`runtime/src/system_font.*`: `fc-match` plus OS fallback paths on Linux/FreeBSD, and standard font paths on Windows, macOS, and Android).

## Resource Management

- `ResourceHandle<Tag>` (`runtime/include/kaira/runtime/resource_handle.hpp`) provides typed 8-byte generational handles (`TextureHandle`, `FontHandle`, `AudioClipHandle`, `ShaderHandle`).
- `ResourceCache<T, Tag>` (`runtime/include/kaira/runtime/resource_cache.hpp`) is a slot-vector pool with free-list reuse, generation checks for stale handles, and path-based deduplication.
- `ResourceManager` (`runtime/include/kaira/runtime/resource_manager.hpp`) owns caches for textures, fonts, audio clips, and shaders with explicit `unload*()` and `clear()` lifetime management. `Engine` exposes it via `resources()`, binds its `TextureBackend` and `ShaderBackend` to `VulkanRenderer` on init, and clears it before `VulkanRenderer::shutdown()`.
- Fonts are loaded and validated with FreeType via a private `FontLoader` (`runtime/src/font_loader.hpp`) owned lazily by `ResourceManager`, populating `FontResource` metrics and retaining raw file bytes in memory for UI and asset-packing consumers. Shaders are loaded and validated as precompiled SPIR-V binaries via `shader_loader.hpp` (`parseSpirvBytes()` / `loadSpirvShader()`), populating `ShaderResource` header metadata and word buffers with `reloadShader()` support. Audio clips are loaded and validated with `miniaudio` via `audio_loader.hpp` (`loadAudioClipFromMemory()` / `loadAudioClipFromFile()`, implemented in `runtime/src/audio_engine.cpp`), populating `AudioClipResource` sample rate, channel count, frame count, duration, and raw encoded bytes for memory-backed playback and streaming.

## Asset Sources & Packing

- `AssetSource` (`runtime/include/kaira/runtime/asset_source.hpp`) provides a read-only abstraction (`exists()`, `readFile()`, `readTextFile()`, `listFiles()`, `isPacked()`) for project assets. `normalizeAssetPath()` converts separators to `/`, strips leading `./` and `/`, and rejects `..` parent traversal.
- `DirectoryAssetSource` (`runtime/include/kaira/runtime/directory_asset_source.hpp`) serves loose project directories during development and is installed automatically by `ResourceManager::setProjectRoot()`.
- `ZipAssetSource` (`runtime/include/kaira/runtime/zip_asset_source.hpp`) reads ZIP archives through vendored `miniz` 3.0.2 (`third_party/miniz/`, MIT). `runtime/CMakeLists.txt` compiles a single `kaira_miniz` static target shared by `kaira_tmxlite` and `kaira_runtime`.
- `ResourceManager` exposes `setAssetSource()`, `assetSource()`, `isPacked()`, `assetExists()`, `readAssetBytes()`, and `readAssetText()`. When a packed source is active, textures (`stbi_load_from_memory`), fonts (`FT_New_Memory_Face`), shaders (`parseSpirvBytes()`), audio clips (`ma_decoder_init_memory`), tilemaps (`loadTmxMapFromSource()`, which inlines external `.tsx` tilesets from the same `AssetSource` and rewrites their relative image paths before calling `tmxlite::Map::loadFromString()`), scenes/prefabs (`shared::loadSceneBinaryFromBytes()` for `.ksceneb` with fallback to `shared::loadSceneFromString()` for `.kscene`), Lua scripts (`luaL_loadbufferx`), and RmlUi files all read bytes through the archive.
- `RuntimeScene::loadResolvedFromSource()` and `RuntimeScene::instantiatePrefabFromSource()` check for the cooked binary `.ksceneb` path first when reading from a packed `AssetSource`. If absent, they fall back to plain-text `.kscene`; if present but corrupt or version-mismatched, they return the parse error directly. `ScriptEngine::spawnPrefab()` routes through `instantiatePrefabFromSource()` when `ResourceManager::isPacked()` is true.
- `kaira_runtime_runner` accepts `--pack <archive.zip>` (or a positional `.zip` argument), reads `project.kairab` via `shared::loadProjectBinaryFromBytes()` if present (falling back to `project.kaira` via `shared::loadProjectFromString()`), installs the `ZipAssetSource`, and launches `project.entryScene`. When invoked with no CLI arguments, `kaira_runtime_runner` checks for `game.zip` or `data.zip` next to the executable via `kaira::runner::findAdjacentPack()` (`runtime/runner/pack_discovery.hpp`) before falling back to the built-in demo scene. Explicit `--pack` and `project.kaira` arguments always take precedence. In Kaira Editor, `File -> Run Exported Pack...` launches `kaira_runtime_runner --pack <archive.zip>` with output piped to `OutputLogWidget`.
- `kaira_export --cook` sets `ExportOptions::cookAssets = true` in `editor/src/projectexporter.{h,cpp}`, compiling `project.kaira` to `project.kairab` and `.kscene` files to `.ksceneb` inside the archive (omitting the plain-text copies) while copying textures, audio, fonts, SPIR-V shaders, Lua scripts, tilemaps, and RmlUi files verbatim.
- `kaira_export --standalone` (backed by `exporter::exportStandaloneBundle()`) creates an output folder containing `game.zip` and the bundled executable (`--runner <path>`, or auto-detected `kaira_runtime_runner`). The binary is renamed with `exporter::sanitizeExecutableName()` (preserving `.exe` when the source runner ends with `.exe`) and keeps executable permissions on Unix. `File -> Export Game...` opens `ExportDialog`, persists per-project settings under KConfig group `ExportSettings/<projectHash>`, supports C++/hybrid executable selection, and optionally launches the exported game or `.zip` pack after completion.

## Audio

- `AudioEngine` (`runtime/include/kaira/runtime/audio_engine.hpp`) wraps `miniaudio` (`third_party/miniaudio/miniaudio.h`, MIT-0 / Public Domain) behind a Pimpl so `miniaudio.h` stays private to `runtime/src/audio_engine.cpp`.
- `Engine` owns an `AudioEngine` exposed via `audio()`, initializes it with soft-fail semantics in both `init()` and `initEmbedded()` (so headless/no-audio environments keep running), and shuts it down in `Engine::shutdown()`.
- Dynamic named audio buses are backed by `ma_sound_group` nodes with a default `"Master"` bus, cycle-checked send routing (`addBus()`, `removeBus()`, `setBusSend()`), decibel volume controls (`setBusVolumeDb()`, where `<= -80 dB` is silence), and per-bus `mute` / `solo` state.
- `playSound()` triggers one-shot sound effects on a target bus via `ma_engine_play_sound`, while `playMusic()` streams a single active track using `MA_SOUND_FLAG_STREAM` with `stopMusic()`, `pauseMusic()`, `resumeMusic()`, and `isMusicPlaying()`. Callers resolve relative asset paths via `ResourceManager::resolveAssetPath()`. Memory-backed equivalents (`playSoundFromMemory()`, `playSoundClip()`, `playSourceFromMemory()`, `playSourceClip()`, `playMusicFromMemory()`, `playMusicClip()`) decode and stream via `ma_decoder_init_memory()` and `ma_sound_init_from_data_source()` so packed `ZipAssetSource` builds play audio without disk paths; `Engine::loadScene()`, `Engine::instantiateScene()`, and `ScriptEngine` automatically route through them when `ResourceManager::isPacked()` is true.
- `AudioEngine::stopAllSources()` stops active playback when reloading or switching scenes so sources from the previous scene do not keep playing. `playMusic()` and `stopMusic()` only manage the active music stream and leave `playSource()` instances running.
- `ScriptEngine::setAudioEngine()` and `ScriptEngine::setResourceManager()` expose the Lua `audio` module (`playSound`, `playSource`, `stopAllSources`, `playMusic`, `stopMusic`, `pauseMusic`, `resumeMusic`, `isMusicPlaying`, bus creation/routing/volume/mute/solo controls, and `dbToLinear`/`linearToDb` helpers) with project-relative asset path resolution.

## Signals

- `SignalDispatcher` (`runtime/include/kaira/runtime/signal_dispatcher.hpp`) provides per-entity signal registration and emission shared by C++ runtime systems and Lua scripts.
- Connections snapshot active listener IDs during `emitSignal()` so callbacks can safely disconnect or modify listeners mid-dispatch, and enforce a recursion depth limit.
- Lua scripts interact through `entity:connect(signal, fn)`, `entity:disconnect(connectionId)`, `entity:emit(signal, ...)`, and `scene.findEntityByName(name)`. Entity reference arguments (`SignalEntityRef`) are automatically pushed to Lua as `Entity` userdata when valid.
- Authored `SignalConnectionsComponent` entries loaded from `.kscene` v8 `signal_conn` lines are bound automatically by `ScriptEngine::bindScene()` (before `onReady()` runs), including `oneShot` auto-disconnect support.

## Tweening

- `Tween` and `TweenManager` (`runtime/include/kaira/runtime/tween.hpp`) provide sequential and parallel steps, easing curves (`EaseType`: `Linear`, `Quad`, `Cubic`, `Sine`, `Expo`, `Back`, `BounceOut`), finite or infinite looping, pause/resume/kill control, and `onComplete` callbacks.
- `Tween::tweenProperty()` captures starting values lazily when each step begins so chained tweens smoothly continue from live entity state (`pos`, `rot`, `scale`, `sprite.color`, `script.<prop>`).
- `Engine` owns a `TweenManager` exposed via `tweens()`, updates it during `Engine::update()` when scripts are enabled, and clears active tweens on scene load/instantiation and shutdown.
- Lua scripts access tweens via `tween.create()` and the global `Ease` table (accepting either `Ease.*` constants or names like `"quad_out"`). Lua callback registry references are released automatically when a tween finishes, is killed, or when `ScriptEngine::clearScene()` runs.
- `scriptApiSymbols()` (`runtime/include/kaira/runtime/script_api.hpp`) exposes a static, Qt-free metadata list of Lua globals, module functions, enum constants, `Entity`/`Tween` methods, and lifecycle callbacks consumed by the editor's `LuaCompletionModel`.

## Runtime Components

- `SpriteComponent`: resolves and loads referenced textures through `ResourceManager` for textured rendering via `VulkanRenderer`.
- `Camera2DComponent`: selects the primary active camera for rendering, honors `ignoreRotation` when computing the view transform, and supports exponential smooth follow (with optional runtime `followTarget` and `followOffset`), world-space viewport bounds clamping, and trauma-based screen shake via `camera2d_helpers.hpp`. `initializeCameras()` runs on scene load/instantiation and `updateCameras()` advances smoothing and shake state each frame in `Engine::update()`.
- `Collider2DComponent`: attaches as a shape to its parent body (`Area2DComponent`, `CharacterBody2DComponent`, `StaticBody2DComponent`, `AnimatableBody2DComponent`, or `RigidBody2DComponent`); there is no standalone static body fallback for unparented colliders.
- `Area2DComponent`: sensor-only static body that forces attached colliders to `isSensor = true`. `Engine` resolves child `Collider2D` shapes to their owning area/body entity and emits `body_entered` / `body_exited` (or `area_entered` / `area_exited` when the visitor owns an `Area2DComponent`) through `SignalDispatcher`.
- `CharacterBody2DComponent`: kinematic query-backed body moved via `PhysicsWorld2D::moveAndSlide()` (and Lua `entity:moveAndSlide()`) with iterative sliding and floor/wall/ceiling classification.
- `StaticBody2DComponent`, `AnimatableBody2DComponent`, `RigidBody2DComponent`: Godot-style 2D body components mapped to Box2D static, kinematic, and dynamic bodies with `collisionLayer` / `collisionMask` filtering. `Area2DComponent`, `CharacterBody2DComponent`, and `AnimatableBody2DComponent` transforms are never overwritten by `syncToScene()`.

## Editor Layout

- `MainWindow`: KXmlGui shell managing project actions, recent projects, and dock panels.
- `ViewportWindow`: embeds `kaira::runtime::Engine`.
- `SceneHierarchyWidget`: displays and edits the active `.kscene` entity tree.
- `InspectorWidget`: edits the selected entity's name and 2D transform.
- `FilesystemWidget`: browses project files and performs file operations via KIO.
