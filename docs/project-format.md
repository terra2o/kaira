# Project and Scene Formats

Both formats live in `shared/` and use only the C++ standard library with the classic locale so numbers never vary by system locale.

## Project Manifest (`project.kaira`)

INI-style plain-text file defined in `shared/include/kaira/shared/project.hpp` and serialized by `shared/include/kaira/shared/project_serializer.hpp`.

Current format version: `1`.

```ini
[project]
format_version = 1
name = "My Game"
kaira_version = "0.10.0"
entry_scene = "scenes/main.kscene"
```

Required keys in `[project]`:
- `format_version`: integer matching `kProjectFormatVersion` (`1`)
- `name`: non-empty quoted or raw string

Optional keys:
- `kaira_version`: version string
- `entry_scene`: project-relative path to the startup `.kscene` file

Unknown sections are ignored for forward compatibility.

## Scene File (`.kscene`)

Line-oriented plain-text file defined in `shared/include/kaira/shared/scene.hpp` and serialized by `shared/include/kaira/shared/scene_serializer.hpp`.

Current format version: `2` (version `1` files remain readable).

```text
kaira_scene 2
name "Main Scene"
entity 1 0 "Player"
  pos 0 0
  rot 0
  scale 1 1
  sprite "" 1 1 1 1 1 1 0 0 0 1
  collider2d box 0 0 1 1 0.5 0
entity 2 0 "Main Camera"
  pos 0 0
  rot 0
  scale 1 1
  camera2d 1 -1 1 1
```

Lines:
- `kaira_scene <version>`: required header; versions `1` through `kSceneFormatVersion` (`2`) are accepted on load, and saves always write `2`
- `name "<scene name>"`: display name
- `entity <id> <parent_id> "<name>"`: starts an entity block (`parent_id` of `0` means root)
- `pos <x> <y>`, `rot <radians>`, `scale <x> <y>`: local 2D transform for the current entity
- `sprite "<texture_path>" <r> <g> <b> <a> <w> <h> <layer> <flipX> <flipY> <visible>`: optional 2D sprite component (booleans stored as `0`/`1`)
- `camera2d <zoom> <near> <far> <primary>`: optional 2D orthographic camera component
- `collider2d <box|circle> <ox> <oy> <w> <h> <radius> <isTrigger>`: optional 2D collider component
