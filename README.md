# kaira

A game engine built around KDE technologies.

The editor uses Qt Widgets and KDE Frameworks so it feels native on Plasma. The runtime and shared code stay pure C++ with no Qt or KF dependencies, so exported games don't drag those in.

Very early days, mostly just scaffolding right now.

## Layout

- `shared/` - common types and math 
- `runtime/` - game runtime
- `editor/` - Qt6 Widgets + KF6 editor
- `tools/` - CLI tooling

## Building

```bash
cmake -B build
cmake --build build
```

You can pass `-DKAIRA_BUILD_EDITOR=OFF` if you just want to build `shared/` and `runtime/` without Qt or KDE Frameworks installed.

## License

See [LICENSE](LICENSE).
