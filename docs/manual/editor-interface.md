<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Editor Interface

Kaira's editor is built with Qt6 Widgets and KDE Frameworks 6 so it follows your active `QStyle` and integrates cleanly with Plasma. The window is organized around a central area (**2D Viewport**, **Script Editor**, or **UI Preview**) surrounded by dockable panels you can toggle from the **View** menu.

## 2D Viewport and Transform Tools

The **2D** view (`Ctrl+1`) embeds the Vulkan game runtime directly inside the editor window.

Above the viewport toolbar, a scene tab bar keeps multiple `.kscene` files open at once, each with its own undo stack and dirty indicator. Drag tabs to reorder them, click the `+` button to create a new scene tab, or click a tab's close button to close it. Opening a scene that is already open switches to its existing tab.

Above the viewport, a compact toolbar provides transform tools:

- Select (`Q`): select one or more entities without showing a transform gizmo.
- Move (`W`): translate the selected entities along X, Y, or both axes.
- Rotate (`E`): rotate the selected entities around their origin or shared centroid.
- Scale (`R`): scale the selected entities along X, Y, or both axes (scaling offsets around the shared centroid when multiple entities are selected).

Selection controls inside the 2D viewport:

- Click an entity to select it alone, or click empty space to deselect.
- Hold `Ctrl` and click an entity to toggle it in the selection.
- Hold `Shift` and click an entity to add it to the selection.
- Left-click and drag past a 4 px threshold to draw a marquee selection box. Combine with `Ctrl` to toggle matching entities or `Shift` to add them. Press `Esc` or right-click to cancel a marquee drag.

Useful modifiers while dragging a gizmo handle:

- Hold `Shift` to snap position (snaps the shared delta for multi-entity moves to preserve spacing), rotation (15 degree steps), or scale (0.1 steps).
- Hold `Ctrl` while dragging a single scale axis to scale both X and Y uniformly.
- Press `Esc` or right-click during a drag to cancel and restore the previous transforms.

## Script Editor

The **Script** view (`Ctrl+2`) switches the central area to a built-in tabbed script editor powered by `KTextEditor`. You get syntax highlighting, indentation, code folding, color themes, and standard editing shortcuts matching Kate/KWrite.

Open scripts, `.rml` UI documents, and `.rcss` stylesheets from the **Filesystem** panel or directly from an entity's **Script** section in the **Inspector**.

## UI Preview

The **UI** view (`Ctrl+3`) embeds a separate RmlUi preview renderer initialized on first open. Use it to preview `.rml` documents and `.ttf`/`.otf`/`.ttc` fonts directly against your active `project.kaira`.

- Toolbar controls toggle Kaira's default RCSS theme (`kaira_default.rcss`), switch resolution presets (`Fit Window`, `1280x720`, `1920x1080`, `960x540`, `640x360`), reload manually or via **Auto-reload** (`KDirWatch`), and jump to source editing in **Script** (`Ctrl+2`).
- **Fonts** tab lists project fonts loaded from `fonts/`, allows adding or removing preview font faces, sets specimen sample text, and displays FreeType metrics (`family`, `style`, `faces`, `glyphs`, `units/em`, `ascender`, `descender`, `line height`).
- **Data Model** tab creates named models and edits `bool`, `int`, `double`, and `string` values pushed into `UiContext` for live `{{binding}}` previewing.
- **Events** tab logs emitted UI events and lets you fire named events manually.

In **Filesystem**, the **Create New...** menu includes **New UI Document...** (blank or starter templates using `?kaira/templates/...`), **New UI Stylesheet...**, and **New Template Override...** (copies a built-in template into `kaira/templates/`). Double-clicking a font file opens it directly in font specimen preview mode; right-clicking an `.rml` file offers **Preview UI Document**.

## Scene Hierarchy

The Scene Hierarchy dock lists the entity tree for the active `.kscene` file. From here you can:

- Select multiple entities with `Ctrl+Click` or `Shift+Click` (scene roots and read-only instanced children never mix with entity multi-selections).
- Add typed entities and child entities.
- Drag and drop one or more selected entities to reparent them in one undoable step. Use the Keep World toolbar toggle (on by default) to preserve world transforms on reparent, or hold `Shift` while dropping to invert the toggle for that single drop.
- Attach or detach a Lua script across all selected entities, or delete multiple entities together from the context menu.
- Drag `.kscene` files from the Filesystem panel into the hierarchy to create nested Scene Instances.
- Inspect instanced children (shown read-only inside the instance).
- Use Make Local to flatten a scene instance into editable local entities.
- Use Apply Overrides to Source to write matching overrides back into the referenced `.kscene` file; any unapplied overrides remain on the instance and are reported in a dialog.

## Inspector

The Inspector dock displays and edits properties for the selected entity or entities. Four-component inputs stack one box per row, forms wrap labels above fields on narrow docks, and toolbar actions on Animated Sprite 2D preview, Scene Instance overrides, and Light Occluder 2D use icon-only buttons with tooltips to reduce horizontal width. Scrollbars stay available whenever the dock narrows past the content minimum width.

When multiple entities are selected, the Inspector hides Name and ID, shows the count of selected entities, and lists only components shared by every selected entity. Editing any field applies only that field to all selected entities in one undoable step without overwriting untouched properties. Checkboxes display a partially checked state when values differ, text and combo fields display `Mixed`, and numeric inputs show the primary entity's value in italic with a tooltip. Use `Add Component` to attach a component to every selected entity that lacks it, or click a component's remove button to remove it from all selected entities. Per-entity list and preview sub-editors (shader parameters, animation clips and previews, occluder polygon vertices, scene instance overrides, signals, and particle live preview) hide while multiple entities are selected, while `Script Properties` remain editable when all selected entities share the same script path.

- Name and local 2D **Transform** (`position`, `rotation`, `scale`).
- Type-specific component editors: **Sprite**, **Animated Sprite 2D**, **Animation Player**, **Camera 2D**, **Collider 2D**, **Area 2D**, **Static Body 2D**, **Animatable Body 2D**, **Character Body 2D**, **Rigid Body 2D**, **Audio Source**, **Script**, **Scene Instance**, **Tilemap**, **Particle Emitter 2D**, **Point Light 2D**, **Directional Light 2D**, and **Light Occluder 2D**.
- **Tilemap** picks a project-relative `.tmx` file, opens it in the default application (such as Tiled), overrides texture filtering, and auto-reloads when `.tmx` or `.tsx` files change.
- **Scene Instance** lets you browse to or open the referenced `.kscene` file, and lists per-instance property overrides with individual revert buttons.
- **Camera 2D** includes an **Ignore Rotation** toggle.
- Physics body components (**Area 2D**, **Static Body 2D**, **Animatable Body 2D**, **Character Body 2D**, and **Rigid Body 2D**) include an **Add Child Collider 2D** button; unparented **Collider 2D** entities display an orphan warning.
- **Script** displays editable widgets for every property declared in the script's `exports` table, stored as per-entity overrides in the scene file.

## Filesystem

The **Filesystem** dock browses your project directory. It uses `KIO` for file operations, generates thumbnails, and shows asset metadata via `KFileMetaData` for the selected file.

## Output

The **Output** dock shows runtime stdout, stderr, exit status from `kaira_runtime_runner`, Lua `log()`/`print()` output, Lua errors, and background export progress.

## Preferences

Open **Settings -> Configure Kaira Editor...** to customize the editor:

- **General**: enable or disable automatic saving and set the auto-save interval.
- **Paths**: override the path to `kaira_runtime_runner` if it is not in the default build location or `PATH`.
- **Viewport**: adjust the mouse wheel zoom step multiplier. The viewport defaults to `50x` zoom and supports zooming between `0.05x` and `100x`.
- **Updates**: show the current version and detected install type, toggle startup update checks, select the release channel (`Dev` or `Stable`), and trigger a manual check with **Check Now**.
- **Script Editor**: configure `KTextEditor` appearance, fonts, color themes, editing, indentation, and open/save behavior.

## Keyboard Shortcuts

| Shortcut | Action |
| --- | --- |
| `Ctrl+1` | Switch to 2D Viewport |
| `Ctrl+2` | Switch to Script Editor |
| `Ctrl+3` | Switch to UI Preview |
| `Q` | Select tool |
| `W` | Move tool |
| `E` | Rotate tool |
| `R` | Scale tool |
| `Shift` (drag) | Snap move, rotate (15 deg), or scale (0.1) |
| `Ctrl` (scale drag) | Uniform X/Y scaling on a single axis handle |
| `Esc` / Right-click (drag) | Cancel active gizmo drag |
| `Ctrl+S` | Save active scene tab (2D view) or active file (Script view) |
| `Ctrl+Shift+S` | Save all modified scripts, open scenes, and project settings |
| `F5` | Save pending changes and Play entry scene |
| `F6` | Save pending changes and Play current scene (`kaira_runtime_runner --scene`) |
