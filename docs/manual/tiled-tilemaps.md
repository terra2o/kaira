<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Tiled Tilemaps

Kaira loads 2D tilemaps authored in [Tiled](https://www.mapeditor.org/) using the vendored `tmxlite` parser. Maps are referenced by a `Tilemap` component inside a `.kscene` file rather than imported into a separate binary format.

## Supported Files and Features

Save maps as XML `.tmx` files and external tilesets as `.tsx` files inside your project directory. Kaira rejects tilemap paths located outside the project root when browsing from the editor.

Supported map features:
- Orthogonal map orientation (isometric, staggered, and hexagonal maps are rejected by the loader).
- Tile layers, object layers, and layer groups (groups are flattened recursively in document order with incrementing sort order).
- Image layers are ignored.
- External `.tsx` tilesets and embedded tilesets with `spacing`, `margin`, and atlas `columns`.
- Horizontal, vertical, and diagonal tile flip flags for both rendering and collision shapes.
- Layer `offset`, `opacity`, and `visible` flags.
- Per-tile collision shapes authored in Tiled's Tile Collision Editor.
- Custom properties of type boolean, int, float, string, file, colour, and object are parsed into `TilemapData`.

Current limitations:
- JSON formats (`.tmj`, `.tsj`) are not supported.
- Tile animation frames are parsed into `TilesetInfo::animations`, but the Vulkan renderer does not currently animate tiles.
- Non-collision object layers and parsed custom properties are not currently exposed to Lua scripts.

## Adding a Tilemap in the Editor

1. Place your `.tmx` map, any `.tsx` tilesets, and their atlas image files inside your project folder (for example, `maps/level1.tmx`).
2. Add a `Tilemap` entity from the Scene Hierarchy panel, or select an existing entity and click **Add Component** -> **Tilemap** in the Inspector.
3. In the Inspector's **Tilemap** section, set **Map Path** using the browse button (`.tmx`).
4. Click the edit button next to **Map Path** to open the map in your default system application (such as Tiled) via `KIO::OpenUrlJob`.

Inspector fields:
- Map Path: project-relative path to the `.tmx` file.
- Pixels / Unit: map pixels per world unit. `0` uses the map's `tileWidth` so one tile equals one world unit (falls back to `16` if `tileWidth` is `0`).
- Base Layer: starting draw order layer (`-1000` to `1000`). Each tile layer renders at `baseLayer + sortOrder`.
- Generate Collision: builds a static Box2D v3 body from collision layers and per-tile collision shapes when enabled (default on).
- Visible: toggles rendering without removing the component.
- Tint (RGBA): global color multiplier (`0.0` to `1.0` per channel) multiplied with each layer's opacity.
- Texture Filter: overrides sampling for the map's tileset textures (`Project Default`, `Linear`, or `Nearest`). Use `Nearest` for pixel-art tilesets if your project default is `Linear`.

### Live Reload

The editor viewport watches the project directory recursively with `KDirWatch`. Saving a `.tmx` file reloads that map in place; saving a `.tsx` file reloads all currently loaded tilemaps.

## Coordinates and Rendering

The map's top-left corner sits at the owning entity's local `(0, 0)`. Columns extend in the `+X` direction and rows extend downward in `-Y` (Kaira's Y-up world space). Layer pixel offsets are converted using `pixelsPerUnit` with the Y axis negated.

Each visible tile layer is submitted as a draw item at layer `baseLayer + tileLayer.sortOrder`.

## Collision Generation

When **Generate Collision** is enabled, `PhysicsWorld2D::createTilemapBody()` creates one static Box2D v3 body (`b2_staticBody`) at the entity's world transform, with default friction `0.6`, restitution `0.0`, and contact/sensor events enabled.

Collisions come from two sources:
- Object layers marked as collision. An object layer is treated as collision if it has a boolean custom property named `collision` (case-insensitive; the property value wins over the layer name). If no `collision` property is set, layers named `collision` or `collisions` (case-insensitive) are used.
- Per-tile collision shapes defined in Tiled's Tile Collision Editor on tiles referenced by tile layers. Shapes are included even if the tile layer is hidden, and tile flip flags are applied to the shapes.

Shape handling:
- Unrotated rectangles (from both object layers and tile collision shapes) are merged and converted into closed outer boundary chain loops to avoid internal tile seam snags. If no boundary loops can be extracted, individual boxes are attached as a fallback.
- Rotated rectangle objects are attached as individual rotated box shapes.
- Ellipses (objects and tile shapes) are attached as circles with radius `0.5 * min(width, height)`.
- Polygons and polylines are attached directly (`isPolyline` selects open vs closed).
- Point objects are skipped.

To inspect generated tilemap geometry, enable collision debug overlays from the **Debug** menu or **Settings** -> **Configure Kaira Editor...** -> **Debug**. You can customize the tilemap collision color there. When launching `kaira_runtime_runner` directly, pass `--collision-color-tilemap=#AARRGGBB`.

## Light Occluders

Object layers marked as occluders automatically cast 2D stencil shadows when scene 2D lighting is enabled:
- A layer is treated as an occluder layer if it has a boolean custom property named `occluder` (case-insensitive; the property value wins over the layer name).
- If no `occluder` property is set, layers named `occluders` or `occluder` (case-insensitive) are used.
- A single object layer can act as both collision and occluder (for example, by setting both `collision = true` and `occluder = true`).
- Hidden occluder layers (`visible = false` in Tiled) are skipped.

Shape handling:
- Rectangles (including rotated rectangles), ellipses (16-segment approximation), closed polygons (winding normalized to CCW), and open polylines (double-sided) are converted into world-space shadow edges using `pixelsPerUnit`.
- Point objects are skipped.

Selecting a `Tilemap` entity in the editor draws its active occluder edges in magenta, and saving the `.tmx` file reloads the shadows live.

## `.kscene` Serialization

The component is serialized as a single line inside an entity block:

```text
tilemap "maps/level1.tmx" 0 0 1 1 1 1 1 1 inherit
```

Field order is `mapPath`, `pixelsPerUnit`, `baseLayer`, `generateCollision` (`0`/`1`), `visible` (`0`/`1`), tint `r g b a`, and optional texture filter (`inherit`, `linear`, or `nearest`).
