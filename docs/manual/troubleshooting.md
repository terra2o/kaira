<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Troubleshooting

## `kaira_runtime_runner` not found when clicking Play

Open **Settings -> Configure Kaira Editor... -> Paths** and set the path to your built `kaira_runtime_runner` binary (usually `build/runtime/kaira_runtime_runner`).

## Orphan `Collider 2D` warning in the Inspector

A `Collider 2D` component attaches to a parent physics body entity (`Area 2D`, `Static Body 2D`, `Animatable Body 2D`, `Character Body 2D`, or `Rigid Body 2D`). There is no standalone static body fallback. Select the physics body entity and use **Add Child Collider 2D**, or drag the existing collider under a physics body entity in the **Scene Hierarchy**.

## Older `.kscene` file prompt

When opening a scene saved in an older format version, the editor offers to migrate it to the current format (`kaira_scene 16`). Save the scene after migrating so the prompt does not reappear.

## Script export inspection errors

- **`'exports' must be a table`**: pass a table to `exports { ... }`.
- **`missing default value for export '...'`**: every descriptor table must include a `default` field.
- **`default value does not match declared type`**: check that `vec2` has 2 numbers, `vec4`/`color` have 4 numbers, and scalar values match `type`.
- **`script export inspection exceeded instruction limit`**: avoid loops or heavy computation at the top level of a script; move logic into `onReady()`, `onUpdate(dt)`, or `onFixedUpdate(fixedDt)`.

## Dark or invisible editor icons on Windows dark mode

On Windows, the editor keeps the native Windows widget style, activates the bundled `breeze` icon theme, and initializes `KColorSchemeManager` so `BreezeLight.colors` and `BreezeDark.colors` track the system light/dark mode (or your selection under **Settings -> Color Scheme**). If icons still render dark against a dark background, confirm your packaged build contains `KIconEnginePlugin.dll` under `plugins/` (for example, `plugins/kiconthemes6/iconengines/KIconEnginePlugin.dll`), Breeze icon assets (`bin/KF6BreezeIcons.dll`, or `icontheme.rcc`, `breeze*.rcc`, or `breeze` and `breeze-dark` directories under `bin/data/` or `bin/data/icons/`), and `BreezeLight.colors` / `BreezeDark.colors` under `bin/data/color-schemes/`.

## `Unable to create KIO worker` on Windows

Update checks, update downloads, runner template downloads, and filesystem actions launch `kioworker.exe` out-of-process. If Kaira reports that it cannot find `kioworker`, confirm your packaged build includes `bin/kioworker.exe` and KIO worker plugins under `plugins/kf6/kio/`. For HTTPS requests such as GitHub update checks, also confirm `plugins/tls/` contains a Qt TLS backend plugin (for example, `qschannelbackend.dll`).
