<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Getting Started

This chapter walks through how you install Kaira, how a project is structured, and how you open, edit, run, or export your game.

## Installing and Updating

Download a prebuilt release from GitHub Releases for your platform:

- Fedora (`x86_64`): install `kaira-<version>-1.<dist>.x86_64.rpm` with `sudo dnf install ./kaira-*.rpm`.
- Ubuntu (`amd64`, built on `ubuntu:rolling`): install `kaira_<version>-1_amd64.deb` with `sudo apt install ./kaira_*.deb`.
- Windows (`x86_64`): run `kaira-setup-x86_64.exe` to install Kaira per-user under `%LOCALAPPDATA%\Programs\Kaira`, or extract `kaira-windows-x86_64.zip` for a portable copy.

Kaira checks GitHub Releases for newer versions on startup (once every 24 hours) and when you click **Help -> Check for Updates...**. Configure the check toggle and release channel (`Dev` or `Stable`) in **Settings -> Configure Kaira Editor... -> Updates**.

When you accept an update, Kaira downloads the matching asset and `SHA256SUMS.txt`, verifies the SHA-256 digest, and prompts you to save unsaved changes before applying the upgrade:

- On Windows installer builds, Kaira runs `kaira-setup-x86_64.exe` silently with `/relaunch=1` and restarts after files update.
- On Fedora RPM and Ubuntu/Debian DEB installs, Kaira installs the verified package through `pkexec dnf install -y` or `pkexec apt-get install -y` (falling back to your desktop software installer if `pkexec` is unavailable) and offers to restart Kaira.
- On portable Windows extracts, Flatpak installs, and source builds, Kaira displays a banner with a download link or update hint instead of modifying files in place.

## Projects and Scenes

Every Kaira project lives in a folder described by a plain-text `project.kaira` manifest:

```ini
[project]
format_version = 1
name = "My Game"
kaira_version = "0.101.0"
entry_scene = "scenes/main.kscene"
texture_filter = linear
gravity = 0 -9.81
```

Configure the project name, entry scene, application icon, default texture filter, and default physics world gravity in **Project Settings** (`project.kaira`). The `icon` field accepts a project-relative PNG, JPEG, or BMP image for both the runtime window icon and Windows `.exe` embedding (TGA works at runtime, and during Windows export when the Qt TGA plugin is installed; `.ico` files work as export-time overrides in **Export Game**). The `gravity` setting initializes the 2D physics world in m/s^2 at startup (`0 -9.81` by default). Use `physics.setGravity(gx, gy)` from Lua if you need to override it at runtime.

Scenes are stored as plain-text `.kscene` files containing a tree of 2D entities with transforms and optional components. A typical project layout looks like:

```text
my-game/
  project.kaira
  scenes/
    main.kscene
  scripts/
    player.lua
  assets/
    player.png
    jump.wav
```

You can create or open a project from the **File** menu, and create or open individual scenes from the **Scene** menu or the **FileSystem** panel. Each open scene lives in its own tab above the 2D viewport toolbar with an independent undo stack; opening a scene that is already open switches to its existing tab instead of reloading it. **Save** (`Ctrl+S`) saves the active tab (the active scene in **2D** view, or the active file in **Script** view), while **Save All** (`Ctrl+Shift+S`) writes all modified scripts, dirty scene tabs, and pending `project.kaira` edits. The tab label and window title display a modified indicator when there are unsaved changes. Closing a modified tab, project, or window prompts you to save or discard changes for each dirty scene tab and project manifest.

When opening a `.kscene` file saved in an older format version, the editor offers a convert-on-open prompt to migrate it to the current format.

## Running Your Game

Click **Play** (`F5`) on the main toolbar to save pending changes and launch the active project's entry scene in `kaira_runtime_runner`.

Click **Play Current Scene** (`F6`) on the main toolbar (or choose **Scene -> Play Current Scene**) to save pending changes and launch the currently open `.kscene` file in `kaira_runtime_runner` via `--scene` without modifying `entry_scene`. This action stays disabled for C++20 and hybrid projects because custom executables control scene loading directly.

- Standard output, errors, Lua logs, and the exit code appear in the **Output** panel.
- Click **Stop** to terminate the running game instance.

If you write gameplay in C++20 instead of Lua, link your own executable against `kaira::runtime` and run it directly. See [C++ Development](cpp-development.md).

## Exporting a Game

Open **File -> Export Game...** to package the active project as a `.zip` asset pack or a standalone folder containing the executable and `game.zip`. Enable cooking to convert `project.kaira` and `.kscene` files into binary `project.kairab` and `.ksceneb` files inside the archive.

Export runs in the background so the editor stays responsive. The **Output** panel and desktop notifications report progress and completion. Use **File -> Run Exported Pack...** to launch an exported `.zip` archive in `kaira_runtime_runner`.
