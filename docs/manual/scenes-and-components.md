<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Scenes and Components

A Kaira scene is a hierarchy of entities stored in a `.kscene` file. Each entity has a unique ID, a name, entity-level `visible` and `enabled` flags, a local 2D transform, and zero or more optional components.

You can attach multiple components directly to the same entity using the **Add Component** button in the **Inspector** (for example, combining a `Sprite`, `Character Body 2D`, `Audio Source`, and `Script` on a single `Player` entity). Each entity can hold at most one component of a given type, and physics body types (`Area 2D`, `Character Body 2D`, `Static Body 2D`, `Animatable Body 2D`, and `Rigid Body 2D`) are mutually exclusive on the same entity. Use child entities whenever you need a separate local transform or multiple instances of the same component (such as multiple `Collider 2D` shapes).

## Entities and 2D Transforms

Every entity stores a local transform relative to its parent (`parent_id = 0` means a root entity):

- **Position** (`x`, `y`): offset in 2D space.
- **Rotation**: angle in radians (displayed/snapped conveniently in the editor).
- **Scale** (`x`, `y`): horizontal and vertical scale factors (default `1, 1`).

At runtime, `RuntimeScene` computes `WorldTransformComponent` matrices from the hierarchy in two passes, so entity order inside a `.kscene` file never matters. Missing or cyclic parent links are dropped safely.

## Scene Instancing and Overrides

Any entity can hold a **Scene Instance** component referencing another `.kscene` file. This lets you build reusable prefabs (such as a player, enemy, or weapon) and place them in multiple scenes.

- You can override properties, remove components, or add/replace components on entities inside an instance without modifying the source `.kscene` file.
- Overrides are stored on the instance entity and shown with revert buttons in the **Inspector**. Use the **Structural Overrides** controls in the **Scene Instance** section to pick a sub-entity and attach or remove components with undo/redo support.
- Nested instances are resolved bottom-up with ID remapping and cycle detection.
- Right-click an instance and choose **Apply Overrides to Source** to write its property overrides back into the source `.kscene` file and clear them from the instance.
- Right-click an instance and choose **Make Local** if you want to flatten it into ordinary local entities.
- Right-click any entity and choose **Save Branch as Scene...** to extract that entity and its descendants into a new `.kscene` file and replace the branch with a **Scene Instance**.

## Sprite

The **Sprite** component draws a textured or solid-colored 2D quad:

- **Texture Path**: project-relative image path (loaded via `stb_image` and cached by `ResourceManager`).
- **Color**: RGBA tint multiplied with the texture.
- **Size**: width and height in world units.
- **Layer**: draw order layer.
- **Atlas Sprite** and **Atlas Region (px)**: enable atlas mode to draw a pixel-space sub-rectangle (`X`, `Y`, `W`, `H`) from a sprite sheet or texture atlas. Use **Select Region...** in the Inspector to drag a rectangle directly on the texture, with optional grid snapping. When paired with an **Animated Sprite 2D** component, the animation grid subdivides the selected atlas region instead of the full texture.
- **Flip X / Flip Y**: mirror the sprite horizontally or vertically.
- **Visible**: toggle rendering without deleting the entity.

## Camera 2D

The **Camera 2D** component defines an orthographic view into the scene:

- **Zoom**: magnification factor.
- **Near / Far**: orthographic depth range.
- **Primary**: marks the active camera used when rendering.
- **Ignore Rotation**: keeps the camera upright even if the entity or its parent rotates.

## Physics Bodies and Collider 2D

2D physics uses **Box2D v3**. Configure the project's default world gravity (`gx`, `gy` in m/s^2, defaulting to `0, -9.81`) in **Project Settings** (`gravity` in `project.kaira`).

Kaira splits physics bodies into five mutually exclusive components on an entity:

- `Area 2D`: sensor and trigger region with `monitoring`, `monitorable`, and collision layer/mask settings.
- `Static Body 2D`: immovable geometry with `friction`, `restitution`, constant linear/angular velocity, and collision layer/mask settings.
- `Animatable Body 2D`: kinematic body driven by scripts or animation, with `friction`, `restitution`, `syncToPhysics`, and collision layer/mask settings.
- `Character Body 2D`: script-driven character body with grounded/floating mode, up vector, floor/slope settings, wall slide angle, safe margin, and collision layer/mask settings.
- `Rigid Body 2D`: dynamic rigid body with `gravityScale`, `mass`, `linearDamping`, `angularDamping`, `friction`, `restitution`, `fixedRotation`, `canSleep`, `continuousCollision`, `inertia`, and collision layer/mask settings.

`Collider 2D` stores a shape (`box` or `circle`), local offset (`ox`, `oy`), `width`/`height` or `radius`, and `isTrigger`.

A `Collider 2D` must be a child of a physics body entity (`Area 2D`, `Static Body 2D`, `Animatable Body 2D`, `Character Body 2D`, or `Rigid Body 2D`). There is no standalone static body fallback for unparented colliders, so the Inspector displays an orphan warning when a `Collider 2D` has no parent physics body. Use **Add Child Collider 2D** on a physics body entity to attach shapes.

## Tilemap

The **Tilemap** component references a project-relative Tiled `.tmx` map (with external `.tsx` tilesets) for rendering and static Box2D v3 collision generation. See [Tiled Tilemaps](tiled-tilemaps.md) for supported Tiled features, collision layer conventions, coordinate mapping, and live reload behavior.

## Audio Source

The **Audio Source** component plays sounds using `miniaudio`:

- **Audio Path**: project-relative audio file path.
- **Volume**: playback volume multiplier.
- **Pitch**: playback pitch multiplier.
- **Loop**: repeat playback when the clip ends.
- **Play On Start**: begin playing automatically when the scene starts.

At the runtime level, `AudioEngine` supports named audio buses (with a default `"Master"` bus), decibel volume controls, mute/solo state, one-shot sound effects, and streaming music tracks. Active sources are stopped automatically when switching or reloading scenes.
