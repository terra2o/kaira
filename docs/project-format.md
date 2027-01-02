# Project and Scene Formats

Both formats live in `shared/` and use only the C++ standard library with the classic locale so numbers never vary by system locale.

## Project Manifest (`project.kaira`)

INI-style plain-text file defined in `shared/include/kaira/shared/project.hpp` and serialized by `shared/include/kaira/shared/project_serializer.hpp`.

Current format version: `1` (supported range: `kMinProjectFormatVersion` (`1`) through `kProjectFormatVersion` (`1`)).

Saves always write `kProjectFormatVersion`. When an older version is loaded, `loadProject()` runs sequential `v -> v + 1` migration steps and reports `loadedVersion` and `migrated` on `ProjectIoResult`.

```ini
[project]
format_version = 1
name = "My Game"
kaira_version = "0.90.0"
entry_scene = "scenes/main.kscene"
texture_filter = linear
gravity = 0 -9.81
```

Required keys in `[project]`:
- `format_version`: integer in `[kMinProjectFormatVersion, kProjectFormatVersion]` (`1..1`)
- `name`: non-empty quoted or raw string

Optional keys:
- `kaira_version`: version string
- `entry_scene`: project-relative path to the startup `.kscene` file
- `texture_filter`: default texture sampling mode (`linear` or `nearest`; defaults to `linear`)
- `gravity`: default 2D physics world gravity as two finite floats `<gx> <gy>` in m/s^2 (defaults to `0 -9.81`)
- `scripting_mode`: active scripting backend (`lua`, `cpp`, or `hybrid`; defaults to `lua`)
- `cpp_build_dir`: optional project-relative (or absolute) CMake build directory for C++/hybrid projects (defaults to `build/<build-type>` in the editor)
- `cpp_target`: optional CMake target name built for C++/hybrid projects (empty builds the default target)
- `cpp_executable`: optional executable path relative to the build directory or project root for C++/hybrid projects
- `icon`: optional project-relative path to a game icon image. PNG, JPEG, and BMP work in both the runtime and Windows `.exe` embedding. TGA works in the runtime window icon, and in Windows `.exe` embedding when the Qt TGA image format plugin (`qtimageformats`) is installed. `.ico` files are supported only as Windows export overrides via `--icon` or the Export Game dialog, not as `project.icon`. Leaving `icon` empty or unreadable falls back to the default Kaira logo in `kaira_runtime_runner` (controlled by `KAIRA_RUNNER_EMBED_DEFAULT_ICON`), and Windows standalone exports embed `icon` into the `.exe` resource unless overridden with `--icon` (resolved relative to CWD on the CLI) or disabled with `--no-embed-icon`.

Unknown sections are ignored for forward compatibility.

## Scene File (`.kscene`)

Line-oriented plain-text file defined in `shared/include/kaira/shared/scene.hpp` and serialized by `shared/include/kaira/shared/scene_serializer.hpp`.

Current format version: `16` (`kSceneFormatVersion`).

Saves always write `kSceneFormatVersion`.

```text
kaira_scene 16
name "Main Scene"
entity 1 0 "Player"
  pos 0 0
  rot 0
  scale 1 1
  sprite "" 1 1 1 1 1 1 0 0 0 1
  collider2d box 0 0 1 1 0.5 0
  rigidbody2d 1 1 0 0 0.3 0 0 1 0 0 1 1
  audio_source "audio/jump.wav" 1 1 0 0
  script "scripts/player.lua"
  script_prop "moveSpeed" float 280
entity 2 0 "Main Camera"
  pos 0 0
  rot 0
  scale 1 1
  camera2d 1 -1 1 1
entity 3 0 "Weapon"
  pos 0 0
  rot 0
  scale 1 1
  scene_instance "scenes/weapon.kscene"
  override 2/5 "pos" vec2 4 -1.5
  override 2/5 "sprite.visible" bool 0
```

Lines:
- `kaira_scene <version>`: required header with no trailing tokens; saves always write `16` (v5 through v15 scenes remain loadable and migrate in memory; v5/v6 map old `rigidbody2d` `static`/`kinematic`/`dynamic` to `StaticBody2DComponent`, `AnimatableBody2DComponent`, and `RigidBody2DComponent`)
- `name "<scene name>"`: display name
- `lighting <enabled> <r> <g> <b> <a> <intensity> [quality|performance]`: optional scene-level 2D lighting settings (booleans stored as `0`/`1`; omitted trailing quality token defaults to `quality`)
- `entity <id> <parent_id> "<name>"`: starts an entity block (`parent_id` of `0` means root)
- `visible <0|1>`, `enabled <0|1>`: optional entity-level visibility and active flags (both default to `1`; saved only when `0`)
- `pos <x> <y>`, `rot <radians>`, `scale <x> <y>`: local 2D transform for the current entity
- `sprite "<texture_path>" <r> <g> <b> <a> <w> <h> <layer> <flipX> <flipY> <visible>`: optional 2D sprite component (booleans stored as `0`/`1`)
- `sprite_atlas <x> <y> <width> <height>`: optional pixel-space sub-rectangle belonging to the preceding `sprite` (enables atlas mode when present)
- `sprite_shader "<shader_path>"`: optional project-relative SPIR-V fragment shader path belonging to the preceding `sprite`
- `sprite_param "<name>" <float|vec2|vec4> <value...>`: optional named fragment push-constant parameter belonging to the preceding `sprite`
- `camera2d <zoom> <near> <far> <primary> [ignoreRotation [smoothingEnabled smoothingSpeed offsetX offsetY [limitsEnabled left right bottom top [shakeMaxOffset shakeMaxRotation shakeDecay [followTarget]]]]]`: optional 2D orthographic camera component (trailing gameplay helper groups are optional when reading older scenes; `followTarget` is `0` for none)
- `collider2d <box|circle> <ox> <oy> <w> <h> <radius> <isTrigger>`: optional 2D collider component
- `area2d <monitoring> <monitorable> [collisionLayer collisionMask]`: optional 2D sensor/trigger area component
- `characterbody2d <grounded|floating> <upX> <upY> <floorMaxAngle> <floorSnapLength> <floorStopOnSlope> <slideOnCeiling> <wallMinSlideAngle> <safeMargin> [collisionLayer collisionMask]`: optional 2D script-driven character body component
- `staticbody2d <friction> <restitution> <constLinX> <constLinY> <constAng> [collisionLayer collisionMask]`: optional 2D static body component for immovable geometry
- `animatablebody2d <friction> <restitution> <syncToPhysics> [collisionLayer collisionMask]`: optional 2D kinematic body component driven by scripts or animation
- `rigidbody2d <gravityScale> <mass> <linearDamping> <angularDamping> <friction> <restitution> <fixedRotation> <canSleep> <continuousCollision> <inertia> [collisionLayer collisionMask]`: optional 2D dynamic rigid body component
- `audio_source "<audio_path>" <volume> <pitch> <loop> <playOnStart>`: optional audio source component
- `script "<script_path>"`: optional Lua script component referencing a project-relative `.lua` file
- `script_prop "<name>" <bool|int|float|vec2|vec4|string> <value...>`: optional per-entity override for an exported property declared in the script's `exports` table
- `scene_instance "<scene_path>"`: optional reference to another `.kscene` file to instantiate under this entity
- `override <id[/id...]> "<property>" <bool|int|float|vec2|vec4|string> <value...>`: property override applied to a target entity inside the preceding `scene_instance`
- `override_remove_component <id[/id...]> <component_type>`: structural override removing a component (snake_case type name) from a target entity inside the preceding `scene_instance`
- `override_add_component <id[/id...]>` ... `end_override_component`: structural override block attaching or replacing a component inside the preceding `scene_instance` (excludes `scene_instance`)
- `signal_conn "<signal>" <target_id> "<method>" <oneShot>`: persistent outgoing signal connection invoking `<method>` on the target entity's Lua script (`oneShot` stored as `0`/`1`)
- `animated_sprite2d <columns> <rows> <autoplay> "<defaultClip>"`: sprite sheet flipbook animation configuration driving the entity's sibling `sprite` (`autoplay` stored as `0`/`1`)
- `anim_clip "<name>" <startFrame> <endFrame> <fps> <loop>`: named 0-based row-major frame range clip belonging to the preceding `animated_sprite2d` (`loop` stored as `0`/`1`)
- `animation_player <autoplay> "<defaultClip>"`: property animation player component (`autoplay` stored as `0`/`1`)
- `prop_anim_clip "<name>" <duration> <loop> <speed>`: named property animation clip belonging to the preceding `animation_player` (`loop` stored as `0`/`1`)
- `prop_anim_track <target_id> "<propertyPath>" <step|linear>`: property track belonging to the preceding `prop_anim_clip` (`target_id` of `0` targets the owning entity; non-zero ids target another entity in the scene and are remapped during sub-scene expansion)
- `prop_anim_key <time> <bool|int|float|vec2|vec4|string> <value...>`: timestamped keyframe belonging to the preceding `prop_anim_track`
- `tilemap "<map_path>" <pixelsPerUnit> <baseLayer> <generateCollision> <visible> <r> <g> <b> <a> [inherit|linear|nearest]`: optional 2D Tiled map (`.tmx`) component (`pixelsPerUnit` of `0` uses the map's `tileWidth`; trailing texture filter defaults to `inherit`)
- `particle_emitter2d <emitting> <oneShot> <localSpace> <maxParticles> <emissionRate> <burstCount> <lifetimeMin> <lifetimeMax> <layer> <additive> "<texturePath>"`: optional 2D CPU particle emitter component (booleans stored as `0`/`1`)
- `particle_motion <offsetX> <offsetY> <areaX> <areaY> <directionAngle> <spreadAngle> <speedMin> <speedMax> <gravityX> <gravityY> <damping> <rotMin> <rotMax> <angVelMin> <angVelMax>`: spawn area, velocity, gravity, damping, and rotation ranges belonging to the preceding `particle_emitter2d`
- `particle_visual <sizeStart> <sizeEnd> <r0> <g0> <b0> <a0> <r1> <g1> <b1> <a1>`: start/end size and RGBA color interpolation values belonging to the preceding `particle_emitter2d`
- `point_light2d <enabled> <castShadows> <r> <g> <b> <a> <intensity> <radius> <falloff>`: optional 2D radial point light component (booleans stored as `0`/`1`)
- `directional_light2d <enabled> <r> <g> <b> <a> <intensity>`: optional 2D uniform directional light component
- `light_occluder2d <box|circle|polygon> <enabled> <closed> <ox> <oy> <w> <h> <radius>`: optional 2D shadow occluder shape used by shadow-casting point lights
- `occluder_vertex <x> <y>`: local-space vertex belonging to the preceding `light_occluder2d` (for `polygon` shapes)

Nested `scene_instance` entries are expanded into a flat scene with ID remapping, cycle detection, and bottom-up override layering by `shared/include/kaira/shared/scene_resolver.hpp`.

Supported `override` property keys cover entity fields (`name`, `visible`, `enabled`, `pos`, `rot`, `scale`) and component prefixes `sprite.`, `animated_sprite2d.`, `animation_player.`, `camera2d.`, `collider2d.`, `area2d.`, `characterbody2d.`, `staticbody2d.`, `animatablebody2d.`, `rigidbody2d.`, `audio_source.`, `script.`, `tilemap.`, `particle_emitter2d.`, `point_light2d.`, `directional_light2d.`, and `light_occluder2d.`. Physics `collisionLayer`/`collisionMask` overrides accept non-negative `int` values; `camera2d.followTarget` and structured vector fields (`shaderParams`, animation `clips`, occluder `polygon`) are excluded.

## Cooked Binary Formats (`project.kairab` and `.ksceneb`)

Exported archives built with `kaira_export --cook` serialize `project.kaira` and `.kscene` files into little-endian, versioned binary files defined in `shared/` (pure C++20, zero Qt/KF dependencies):

- `shared/include/kaira/shared/binary_io.hpp`: little-endian stream/span reader and writer primitives with IEEE-754 float serialization (`std::bit_cast`), 64 MiB string limits, and 1,000,000-element container caps.
- `shared/include/kaira/shared/project_binary_serializer.hpp`: `project.kairab` (magic `"KPRB"`, format version `2`, reserved `u32` flags, schema version, all `Project` fields; v2 adds the optional `icon` path string, and v1 files remain loadable). Rejects bad magic, unsupported versions, truncated buffers, invalid enum tags, and trailing bytes.
- `shared/include/kaira/shared/scene_binary_serializer.hpp`: `.ksceneb` (magic `"KSCB"`, format version `3`, reserved `u32` flags, scene metadata and lighting settings, entity list, transforms, signal connections, and all 18 `ComponentData` types keyed by explicit stable `u8` tags; v2 adds `removedComponents` and `addedComponents` lists to `SceneInstanceComponent` overrides, and v3 adds entity-level `visible` and `enabled` booleans. Older v1 and v2 files remain loadable).

`kaira_export --cook` replaces `project.kaira` with `project.kairab` and each `.kscene` with its `.ksceneb` counterpart (mapped via `binaryScenePathFor()`), while copying textures, audio, fonts, precompiled SPIR-V shaders, tilemaps, Lua scripts, and RmlUi files verbatim into the archive.

When reading from a packed `AssetSource`, `kaira_runtime_runner` and `RuntimeScene::loadResolvedFromSource()` / `instantiatePrefabFromSource()` check for `project.kairab` and `.ksceneb` first and fall back to plain-text `project.kaira` and `.kscene` when absent. A cooked file that exists but fails validation returns an error instead of falling back silently.

## Standalone Export Layout

`kaira_export --standalone --project <dir> --output <outDir> [--runner <exe>] [--exe-name <name>] [--icon <file> | --no-embed-icon] [--cook] [--validate]` produces a runnable folder containing:

```text
<outDir>/
  <sanitized_project_name>[.exe]   # kaira_runtime_runner or the project's C++ executable
  game.zip                         # cooked (with --cook) or plain-text asset pack
```

When launched without CLI arguments, `kaira_runtime_runner` checks its own directory for `game.zip` first and then `data.zip`. On Unix, `exportStandaloneBundle()` preserves executable permissions on the copied binary. When the source runner path ends with `.exe`, the copied binary keeps the `.exe` suffix even when exported from a non-Windows host.
