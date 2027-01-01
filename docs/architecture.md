# Kaira Architecture

## Scope
Kaira is currently 2D only. Rendering, physics, scene/ECS, and editor tooling target 2D workflows; 3D architecture is deferred until later.

## Qt and KDE Frameworks Boundary
Games built with Kaira cannot depend on Qt or KDE Frameworks at all, including non-GUI libraries like `QtCore` or `KArchive`.

- `runtime/` and `shared/` have no Qt or KF dependencies. They use C++20 and standalone game-oriented libraries.
- `editor/` and `tools/` use Qt6 Widgets and KF6.

The editor uses Qt Widgets instead of Kirigami or QML so it follows the user's active `QStyle` (Breeze, Oxygen, Fusion, etc.) and suits a dense, dock-based desktop interface.

## Directory Layout
- `shared/`: common types, math config, and serialization shared between the runtime and editor (no Qt or KF).
- `runtime/`: game loop, scene/ECS, rendering, audio, physics, input, and in-game UI (no Qt or KF).
- `editor/`: Qt6 Widgets + KF6 desktop application that embeds the runtime viewport.
- `tools/`: CLI asset pipeline, packager, and export tooling.

## Runtime and Editor Integration
The runtime builds standalone on systems without Qt or KF installed; editor and tooling targets are gated behind `KAIRA_BUILD_EDITOR` in CMake.

The editor embeds the runtime viewport through `NativeWindowHandle` and `Engine::initEmbedded`.

## KDE Frameworks (Editor and Tools)
Candidate KF6 modules used or planned for `editor/` and `tools/`:

- UI and shell: `KXmlGui`, `KWidgetsAddons`, `KIconThemes`, `KColorScheme`, `KConfig` / `KConfigXT`
- Files and archives: `KIO`, `KArchive`, `KFileMetaData`, `KCoreAddons`
- Code and text editing: `KSyntaxHighlighting`, `KTextEditor`
- Integration and diagnostics: `KI18n`, `KNotifications`, `KCrash`, `ThreadWeaver`, `Solid`

## Technical Stack
- C++20
- Windowing and input: SDL3
- Graphics API: Vulkan only
- Math: GLM, configured via `shared/` with `GLM_FORCE_RADIANS` and `GLM_FORCE_DEPTH_ZERO_TO_ONE`
- ECS: EnTT v3.14.0 (MIT, single-header vendored in `third_party/entt/`), used as storage underneath a Godot-style entity hierarchy layer (`HierarchyComponent` and Lua entity API)
- Project manifest: `project.kaira`, a plain-text INI-style file defined and serialized in `shared/` using only the C++ standard library
- In-game UI: RmlUi (MIT) with FreeType for fonts, bridged via DataModel and named events
- Asset packing: loose directory in development, ZIP archive via vendored `miniz` (MIT) in exports, both behind an asset-source interface
- Serialization: dual format with human-readable `project.kaira` and `.kscene` files for editing and development, and an optional binary cooked format inside the ZIP pack for exported games
- Scripting: Lua (MIT) with a runtime `ui` bridge module (an optional RmlUi Lua plugin can be added later if direct DOM access is needed)
- Export targets: Linux, FreeBSD, Windows, macOS, Android, iOS
