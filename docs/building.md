# Building Kaira

## Prerequisites

All builds:
- CMake >= 3.21
- C++20 compiler
- SDL3
- Vulkan SDK / headers and loader
- GLM
- FreeType (`Freetype::Freetype`, FTL license)

Editor builds (`KAIRA_BUILD_EDITOR=ON`):
- Extra CMake Modules (ECM)
- Qt6 (`Widgets`, `GuiPrivate`)
- KF6 (`CoreAddons`, `I18n`, `XmlGui`, `Config`, `ConfigWidgets`, `WidgetsAddons`, `KIO`, `Crash`, `Notifications`)

Optional:
- `doxygen` (for `-DKAIRA_BUILD_DOCS=ON`)
- `KF6::DocTools` (for building the DocBook handbook in `doc/`)

## CMake Options

| Option | Default | Description |
| --- | --- | --- |
| `KAIRA_BUILD_EDITOR` | `ON` | Build the Qt6 Widgets + KF6 editor (`kaira_editor`) |
| `KAIRA_BUILD_TOOLS` | `OFF` | Build CLI tools under `tools/` |
| `KAIRA_BUILD_RUNTIME_RUNNER` | `ON` | Build the standalone runtime runner |
| `KAIRA_BUILD_DOCS` | `OFF` | Enable the Doxygen `docs` target |

## Common Commands

Full build (runtime + editor):

```bash
cmake -S . -B build
cmake --build build -j
```

Runtime and shared only (no Qt or KF6 required):

```bash
cmake -S . -B build -DKAIRA_BUILD_EDITOR=OFF
cmake --build build -j
```

Generate Doxygen API docs:

```bash
cmake -S . -B build -DKAIRA_BUILD_DOCS=ON
cmake --build build --target docs
```

HTML output is written to `build/docs/html/`.
