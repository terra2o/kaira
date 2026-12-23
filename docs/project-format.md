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

Current format version: `1`.

```text
kaira_scene 1
name "Main Scene"
entity 1 0 "Player"
  pos 0 0
  rot 0
  scale 1 1
```

Lines:
- `kaira_scene <version>`: required header; version must match `kSceneFormatVersion` (`1`)
- `name "<scene name>"`: display name
- `entity <id> <parent_id> "<name>"`: starts an entity block (`parent_id` of `0` means root)
- `pos <x> <y>`, `rot <radians>`, `scale <x> <y>`: local 2D transform for the current entity
