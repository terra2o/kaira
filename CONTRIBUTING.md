# Contributing to Kaira

## Scope and Boundaries

- Kaira currently targets **2D only**. Avoid adding 3D-specific abstractions or dependencies unless requested.
- **No Qt or KDE Frameworks in `runtime/` or `shared/`**. Those directories must stay pure C++20 with lightweight, game-friendly libraries.
- **Qt Widgets + KF6 in `editor/`**: do not use Kirigami or QML for the editor UI. Prefer existing KF6 modules (`KIO`, `KXmlGui`, `KConfig`, etc.) before writing custom editor utilities.

## Licensing (REUSE)

- `editor/`, `tools/`, and root files: `GPL-3.0-or-later`
- `runtime/` and `shared/`: `MIT`
- Every new source file must include `SPDX-FileCopyrightText` and `SPDX-License-Identifier` headers matching its component license.

## Formatting and Versioning

- Follow KDE coding style using `KDEClangFormat` (configured automatically when ECM is found).
- Bump the version in `CMakeLists.txt` using semantic versioning as features or fixes land.

## Documentation

Keep documentation in sync with every diff:
- Public API changes in `shared/include/` or `runtime/include/`: update Doxygen comments.
- Build options, file formats, or architecture changes: update the relevant page in `docs/`.
- User-visible editor changes: update `doc/index.docbook`.
