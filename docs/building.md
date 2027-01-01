# Building Kaira

## Prerequisites

All builds:
- CMake >= 3.21
- C++20 compiler
- SDL3
- Vulkan SDK / headers and loader
- GLSL-to-SPIR-V compiler (`glslc` or `glslangValidator`)
- GLM
- Box2D 3.1.x (`box2d::box2d`; 3.2+ has breaking API changes not yet supported)
- FreeType (`Freetype::Freetype`, FTL license)

Editor builds (`KAIRA_BUILD_EDITOR=ON`):
- Extra CMake Modules (ECM)
- Qt6 (`Widgets`, `GuiPrivate`)
- KF6 (`CoreAddons`, `I18n`, `XmlGui`, `Config`, `ConfigWidgets`, `WidgetsAddons`, `KIO`, `Crash`, `Notifications`)

Optional:
- `doxygen` (for `-DKAIRA_BUILD_DOCS=ON`)
- `KF6::DocTools` (for building the DocBook handbook in `doc/`)
- Mesa Lavapipe (`mesa-vulkan-drivers`), `vulkan-validation-layers`, and `xvfb-run` (for `-DKAIRA_BUILD_GPU_TESTS=ON`)

## CMake Options

| Option | Default | Description |
| --- | --- | --- |
| `KAIRA_BUILD_EDITOR` | `ON` | Build the Qt6 Widgets + KF6 editor (`kaira_editor`) |
| `KAIRA_BUILD_TOOLS` | `ON` | Build CLI tools under `tools/` |
| `KAIRA_BUILD_RUNTIME_RUNNER` | `ON` | Build the standalone runtime runner |
| `KAIRA_WINDOWS_GUI_SUBSYSTEM` | `OFF` | Build `kaira_runtime_runner` and `kaira_editor` with the Windows GUI subsystem (no console window) |
| `KAIRA_MINGW_STATIC_STDLIB` | `ON` | Statically link `libgcc`, `libstdc++`, and `winpthread` on MinGW builds |
| `KAIRA_BUILD_TESTS` | `ON` | Build unit tests |
| `KAIRA_BUILD_GPU_TESTS` | `OFF` | Build Vulkan GPU tests (`runtime.vulkan_renderer`, CTest label `gpu`) |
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

Run GPU tests against Mesa Lavapipe with Vulkan validation enabled (Debug builds enable `VK_LAYER_KHRONOS_validation` automatically; Release builds opt in via `KAIRA_VK_VALIDATION=1`):

```bash
cmake -S . -B build-gpu -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DKAIRA_BUILD_EDITOR=OFF \
  -DKAIRA_BUILD_TOOLS=OFF \
  -DKAIRA_BUILD_TESTS=ON \
  -DKAIRA_BUILD_GPU_TESTS=ON
cmake --build build-gpu -j
xvfb-run -a env VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
  ctest --test-dir build-gpu -L gpu --output-on-failure
```

## Cross-Compiling for Windows (MinGW-w64)

Cross-compile `kaira_runtime_runner.exe` from Linux to export standalone Windows game bundles without Qt or KF6:

```bash
cmake -S . -B build-win64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw64.cmake \
  -DKAIRA_BUILD_EDITOR=OFF \
  -DKAIRA_BUILD_TOOLS=OFF \
  -DKAIRA_BUILD_TESTS=OFF \
  -DKAIRA_WINDOWS_GUI_SUBSYSTEM=ON
cmake --build build-win64 -j
```

`cmake/toolchains/mingw64.cmake` keeps host tools (`glslc`, `glslangValidator`, CMake) resolvable while scoping libraries, headers, and CMake packages to the MinGW sysroot. `KAIRA_MINGW_STATIC_STDLIB` defaults to `ON` so `kaira_runtime_runner.exe` does not depend on separate `libgcc`, `libstdc++`, or `winpthread` DLLs.

Export a standalone Windows folder from Linux using the cross-compiled runner. In `Export Game...`, click `Download from GitHub` in the warning banner to fetch `kaira_runtime_runner-win64.exe` from GitHub Releases (`.github/workflows/release.yml`) into `~/.local/share/kaira/templates/win64/`, or pass `--runner` explicitly:

```bash
kaira_export --standalone \
  --target windows \
  --project /path/to/project \
  --output /path/to/export/win64 \
  --runner build-win64/runtime/kaira_runtime_runner.exe \
  --cook
```

## CI Coverage

GitHub Actions (`.github/workflows/ci.yml`) runs:
- Fedora Linux: runtime-only (Release), full build with editor and tools (Release), GPU Vulkan test suite on Lavapipe with `Xvfb` and validation layers (Debug), MinGW-w64 Linux-to-Windows runtime cross-compile (Release, uploading `kaira_runtime_runner.exe`), and `KDEClangFormat` check.
- Ubuntu Linux (`ubuntu:rolling`), Windows (MSVC + vcpkg), and macOS (Clang + Homebrew): runtime-only builds and non-GPU unit tests.
- Release workflow (`.github/workflows/release.yml`, triggered on `v*` tags or manual `workflow_dispatch`, defaulting to `v<version>-dev`): publishes the Fedora RPM (`kaira-<version>-1.<dist>.x86_64.rpm`, built from `packaging/rpm/kaira.spec`), the Linux x86_64 engine archive (`kaira-linux-x86_64.tar.gz`, extracted from the RPM payload), the Ubuntu `ubuntu:rolling` amd64 DEB (`kaira_<version>-1_amd64.deb`, built with `packaging/deb/build-deb.sh` and static Box2D 3.1.1), the Windows x86_64 portable archive (`kaira-windows-x86_64.zip`), the per-user Windows Inno Setup installer (`kaira-setup-x86_64.exe`, built from `packaging/windows/kaira.iss`), runners for Linux (`kaira_runtime_runner-linux-x86_64`), Windows (`kaira_runtime_runner-win64.exe`), and macOS (`kaira_runtime_runner-macos-arm64`), and `SHA256SUMS.txt` to GitHub Releases. Tags matching `v0.*` or containing `-` (such as `-dev`) are marked as pre-releases.

On macOS, `VulkanRenderer` does not yet enable `VK_KHR_portability_enumeration` / `VK_KHR_portability_subset`, so GPU tests are currently Linux-only.

Generate Doxygen API docs:

```bash
cmake -S . -B build -DKAIRA_BUILD_DOCS=ON
cmake --build build --target docs
```

HTML output is written to `build/docs/html/`.
