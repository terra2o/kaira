<p align="center">
  <img src="editor/icons/sc-apps-io.github.terra2o.kaira.svg" alt="Kaira logo" width="128" height="128">
</p>

# Kaira

A 2D game engine built around KDE technologies.

The editor uses Qt6 Widgets and KDE Frameworks so it follows the user's active `QStyle` and integrates cleanly with Plasma. The runtime and shared libraries stay pure C++20 with zero Qt or KDE Frameworks dependencies, so exported games never pull them in.

## Layout

- `shared/`: common 2D math types, project manifest (`project.kaira`), and scene data model (`.kscene`)
- `runtime/`: SDL3 + Vulkan 2D runtime and standalone runner
- `editor/`: Qt6 Widgets + KF6 desktop editor embedding the runtime viewport
- `tools/`: CLI tooling (disabled by default)
- `docs/`: developer and architecture documentation (Markdown)
- `doc/`: user-facing handbook skeleton (KDE DocBook / `KDocTools`)

## Installing

Prebuilt releases are published to GitHub Releases:
- Fedora (x86_64): download `kaira-<version>-1.<dist>.x86_64.rpm` and install with `sudo dnf install ./kaira-*.rpm`
- Ubuntu / Debian (amd64, built on `ubuntu:rolling`): download `kaira_<version>-1_amd64.deb` and install with `sudo apt install ./kaira_*.deb`
- Windows (x86_64): run `kaira-setup-x86_64.exe` (per-user installer, no admin prompt required), or extract the portable `kaira-windows-x86_64.zip`

Kaira checks GitHub Releases for updates (`Help -> Check for Updates...` and `Settings -> Updates`) and verifies downloaded installers and packages against `SHA256SUMS.txt`.

## Building

```bash
cmake -S . -B build
cmake --build build -j
```

See [docs/building.md](docs/building.md) for prerequisites and CMake options (`KAIRA_BUILD_EDITOR`, `KAIRA_BUILD_TOOLS`, `KAIRA_BUILD_RUNTIME_RUNNER`, `KAIRA_BUILD_DOCS`).

## Documentation

- [Building Kaira](docs/building.md)
- [Project and Scene Formats](docs/project-format.md)
- [Runtime Architecture](docs/runtime-architecture.md)
- [Contributing](CONTRIBUTING.md)
- API docs: configure with `-DKAIRA_BUILD_DOCS=ON` and run `cmake --build build --target docs`

## License

- `editor/`, `tools/`, and project root files: `GPL-3.0-or-later` (see [LICENSES/GPL-3.0-or-later.txt](LICENSES/GPL-3.0-or-later.txt) and [LICENSE](LICENSE))
- `runtime/` and `shared/`: `MIT` (see [LICENSES/MIT.txt](LICENSES/MIT.txt))
- Kaira name and logo (`editor/icons/sc-apps-io.github.terra2o.kaira.svg`, designed by Yiğit "Kvaz", Discord: `kvtwo`): trademarks excluded from the open-source licenses above; all rights reserved (see [LICENSES/LicenseRef-Kaira-Trademark.txt](LICENSES/LicenseRef-Kaira-Trademark.txt))

Each source file carries REUSE-compliant `SPDX-FileCopyrightText` and `SPDX-License-Identifier` headers.
