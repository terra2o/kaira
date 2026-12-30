<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# UI Theme, Files, and Lua Integration

Kaira's runtime UI uses **RmlUi 6.1** with an embedded dark-slate default theme (`runtime/ui/kaira_default.rcss`) and built-in `<template>` components served from memory under `?kaira/templates/...`.

You can use Kaira's defaults for quick, consistent UIs with almost no CSS, or turn the default theme off and ship a fully custom design.

## Project Structure

All relative UI paths (documents, fonts, stylesheets, templates, images) resolve relative to `project.kaira`.

### Using the Default Theme

When the default theme is enabled (the default), you do not need to create a base stylesheet or copy built-in template files into your project. Add `kaira/templates/<file>` only when you want to override one of Kaira's built-in templates.

```text
my-game/
├── project.kaira
├── main.kscene
├── fonts/
│   └── NotoSans-Regular.ttf
├── scripts/
│   └── ui_controller.lua
├── ui/
│   ├── hud.rml                  # uses .hbox, .stat-chip, .badge, ?kaira/templates/...
│   ├── confirm_quit.rml         # uses ?kaira/templates/confirm_modal.rml
│   └── hud.rcss                 # optional: only positioning / game-specific tweaks
└── kaira/
    └── templates/
        └── toast.rml            # optional: overrides ?kaira/templates/toast.rml
```

### Without the Default Theme (Custom Styling)

When you call `ui.setDefaultTheme(false)` (Lua) or `UiContext::setDefaultThemeEnabled(false)` (C++) before loading documents, Kaira does not merge `kaira_default.rcss` underneath your documents. Your project owns all base styles and layout rules.

```text
my-game/
├── project.kaira
├── main.kscene
├── fonts/
│   └── MyFont-Regular.ttf
├── scripts/
│   └── ui_controller.lua
└── ui/
    ├── theme.rcss               # base reset, body font/color, buttons, inputs
    ├── hud.rml
    ├── hud.rcss                 # HUD layout and positioning
    ├── menu.rml
    ├── menu.rcss                # menu layout and positioning
    └── templates/
        └── frame.rml            # your own custom <template> files
```

You can also replace the base stylesheet globally from C++ with `UiContext::setBaseStyleSheet(rcss)` instead of disabling it completely.

## Creating UI Files

### 1. Creating an `.rml` Document

An RML document needs `<rml>`, `<head>`, and `<body>`. Link optional `.rcss` stylesheets and `<template>` files inside `<head>`.

Using Kaira's default theme and built-in templates (`ui/hud.rml`):

```xml
<rml>
<head>
    <link type="text/rcss" href="hud.rcss" />
    <link type="text/template" href="?kaira/templates/stat_chip.rml" />
    <link type="text/template" href="?kaira/templates/toast.rml" />
</head>
<body>
    <div data-model="hud">
        <div id="topbar" class="hbox">
            <template src="kaira-stat-chip">
                <span class="stat-label">Score</span>
                <span class="stat-value">{{score}}</span>
            </template>
            <template src="kaira-stat-chip">
                <span class="stat-label">Lives</span>
                <span class="stat-value">{{lives}}</span>
            </template>
            <span class="spacer"></span>
            <span class="badge ok">{{status}}</span>
            <button data-event-click="open_quit()">Quit</button>
        </div>

        <div id="notice">
            <template src="kaira-toast">{{message}}</template>
        </div>
    </div>
</body>
</rml>
```

A confirmation modal using `?kaira/templates/confirm_modal.rml` (`ui/confirm_quit.rml`):

```xml
<rml>
<head>
    <link type="text/template" href="?kaira/templates/confirm_modal.rml" />
</head>
<body>
    <div data-model="hud">
        <template src="kaira-confirm-modal">
            <h2>Quit to Menu?</h2>
            <p class="muted">Unsaved progress for {{player_name}} will be lost.</p>
            <div class="divider"></div>
            <div class="btn-row">
                <button data-event-click="cancel_quit()">Cancel</button>
                <button class="primary" data-event-click="confirm_quit()">Quit</button>
            </div>
        </template>
    </div>
</body>
</rml>
```

### 2. Creating an `.rcss` Stylesheet

With the default theme enabled, your `.rcss` file only needs screen positioning or overrides (`ui/hud.rcss`):

```css
body {
    width: 100%;
    height: 100%;
    font-family: "Noto Sans";
}

#topbar {
    position: absolute;
    top: 12px;
    left: 16px;
    right: 16px;
}

#notice {
    position: absolute;
    right: 16px;
    bottom: 16px;
    width: 300px;
}
```

Author `<style>` rules and linked `.rcss` files are merged *after* the default theme, so they always win on conflicting properties.

Without the default theme, define your own base styles in `ui/theme.rcss` and link it before screen-specific sheets:

```xml
<head>
    <link type="text/rcss" href="theme.rcss" />
    <link type="text/rcss" href="hud.rcss" />
</head>
```

```css
/* ui/theme.rcss */
body {
    width: 100%;
    height: 100%;
    font-family: MyFont;
    font-size: 14px;
    color: #eef2f7;
}

button {
    display: inline-block;
    padding: 6px 14px;
    background-color: #2f3b4f;
    border: 1px #526480;
    border-radius: 4px;
    color: #ffffff;
}
```

### 3. Creating a Custom `<template>` File

RmlUi 6.1 templates require both `<head>...</head>` and `<body>...</body>`, plus a `<template name="..." content="...">` root element. The `content` attribute names the element id where child markup is injected.

Always quote attributes on `<template>` with double quotes.

```xml
<!-- ui/templates/frame.rml -->
<template name="game-frame" content="frame_content">
<head>
</head>
<body>
    <div class="card pad-wide">
        <div id="frame_content" class="vbox"></div>
    </div>
</body>
</template>
```

Link it with a path relative to the document (or `kaira/templates/<name>.rml` to override a built-in template), then inject it using `<template src="...">` or `<body template="...">`:

```xml
<head>
    <link type="text/template" href="templates/frame.rml" />
</head>
<body>
    <template src="game-frame">
        <h3>Inventory</h3>
        <p class="muted">No items yet.</p>
    </template>
</body>
```

RmlUi 6.1 does **not** expand `template="..."` attributes on plain `<div>` elements; use `<template src="...">` or `<body template="...">`.

Two RmlUi 6.1 layout quirks to keep in mind:
- When placing the same `<template src="...">` more than once under the same parent element, wrap each instance in its own `<div>`. RmlUi's `GetElementById` searches breadth-first from the parent element, so un-wrapped siblings inject all children into the first instance.
- Wrap bare text inside flex containers (such as `.center`, `.hbox`, or `.vbox`) in an element like `<span>` so RmlUi measures and centers it accurately.
- Wrap `<input type="radio">` groups sharing the same `name` inside a `<form>` element; RmlUi 6.1 only unchecks sibling radio buttons within an ancestor `<form>`.

### 4. Loading Fonts

RmlUi does not draw text until at least one font face is loaded, and it does not perform OS font discovery automatically. Relative paths resolve against `project.kaira`, and absolute filesystem paths stay intact.

For **quick prototyping**, you can load a system-installed font directly by absolute path (such as Noto Sans on KDE Linux):

```lua
local candidates = {
    "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
}
for _, path in ipairs(candidates) do
    if ui.loadFont(path, true) then
        break
    end
end
```

For **exported games**, bundle a font file inside `fonts/` so text renders consistently on Windows, macOS, and Linux distributions where the same system font may not exist or may live at a different path (Noto Sans is SIL OFL licensed and safe to bundle):

```lua
-- relative to project.kaira; second argument marks it as a fallback face
ui.loadFont("fonts/NotoSans-Regular.ttf", true)
```

## Integrating UI with Lua

Lua scripts attached to scene entities control the UI through the global `ui` module (`runtime/src/script_engine.cpp`).

### Quick API Lifecycle

1. Optionally disable the default theme with `ui.setDefaultTheme(false)` **before** loading documents.
2. Load at least one font with `ui.loadFont(path, fallback)`.
3. Create a data model with `ui.createModel(name)` and populate keys using `ui.set(model, key, value)` (`nil`, `boolean`, `integer`, `number`, or `string`).
4. Bind data-model events with `ui.bindEvent(model, eventName)` so RML `data-event-*` triggers notify listeners.
5. Subscribe to events with `ui.on(eventName, fn)` (returns a subscription id you can pass to `ui.off(id)`).
6. Load documents with `ui.load(path)` or `ui.loadMemory(rml, sourceUrl)` and toggle them with `ui.show(handle)`, `ui.hide(handle)`, `ui.unload(handle)`, or `ui.clear()`.

### Complete Example (Default Theme)

```lua
-- scripts/ui_controller.lua
local hudDoc = 0
local quitModalDoc = 0

function onReady()
    ui.loadFont("fonts/NotoSans-Regular.ttf", true)

    ui.createModel("hud")
    ui.set("hud", "score", 0)
    ui.set("hud", "lives", 3)
    ui.set("hud", "status", "READY")
    ui.set("hud", "player_name", "Player")
    ui.set("hud", "message", "Welcome!")

    ui.bindEvent("hud", "open_quit")
    ui.bindEvent("hud", "cancel_quit")
    ui.bindEvent("hud", "confirm_quit")

    ui.on("open_quit", function()
        ui.show(quitModalDoc)
    end)

    ui.on("cancel_quit", function()
        ui.hide(quitModalDoc)
    end)

    ui.on("confirm_quit", function()
        ui.hide(quitModalDoc)
        ui.set("hud", "status", "MENU")
        ui.set("hud", "message", "Returned to menu.")
    end)

    hudDoc = ui.load("ui/hud.rml")
    quitModalDoc = ui.load("ui/confirm_quit.rml")
    ui.hide(quitModalDoc)
end

function onAddScore(points)
    local current = ui.get("hud", "score") or 0
    ui.set("hud", "score", current + points)
    ui.set("hud", "message", "+" .. tostring(points) .. " points")
end
```

### Disabling the Default Theme in Lua

Call `ui.setDefaultTheme(false)` before `ui.load()` / `ui.loadMemory()`:

```lua
function onReady()
    ui.setDefaultTheme(false)
    ui.loadFont("fonts/MyFont-Regular.ttf", true)

    ui.createModel("hud")
    ui.set("hud", "score", 0)

    local hudDoc = ui.load("ui/hud.rml")
end
```

`ui.setDefaultTheme()` only affects documents loaded after the call. Documents that are already loaded keep the stylesheet they were loaded with until unloaded and reloaded.

### Two-Way Bindings and Event Arguments

Data models created with `ui.createModel()` support two-way input bindings with `data-value`:

```xml
<input class="text" type="text" data-value="player_name" />
<button data-event-click="grant_bonus(50)">+50</button>
```

```lua
ui.bindEvent("hud", "grant_bonus")
ui.on("grant_bonus", function(amount)
    local score = ui.get("hud", "score") or 0
    ui.set("hud", "score", score + amount)
end)
```

You can also emit UI events directly from Lua with `ui.emit("my_event", arg1, arg2)`. Emitted events notify all `ui.on` listeners and are forwarded to `SignalDispatcher` under `kUiSignalEmitterId`.

When a scene is cleared (`ScriptEngine::clearScene()`), Kaira automatically removes Lua `ui.on` subscriptions and releases their callbacks without closing C++-owned documents or data models.

### Loading Inline RML from Lua

`ui.loadMemory(rml, [sourceUrl])` accepts a `sourceUrl` (default `"memory.rml"`) resolved relative to `project.kaira`, so linked `.rcss` files and templates still resolve cleanly:

```lua
local rml = [[
<rml>
<head>
    <link type="text/template" href="?kaira/templates/toast.rml" />
</head>
<body>
    <template src="kaira-toast">Saved!</template>
</body>
</rml>
]]

local banner = ui.loadMemory(rml, "ui/banner.rml")
```

## Rendering Constraints

Kaira's RmlUi Vulkan backend renders pure vertex geometry:

- Use `vertical-gradient`, `horizontal-gradient`, asymmetric `1px` bevel borders, `border-radius`, RGBA backgrounds, and flexbox.
- Do not rely on `linear-gradient()`, `radial-gradient()`, `conic-gradient()`, `box-shadow`, `::before` / `::after`, CSS Grid (`display: grid`), or `calc()`.

## Reference: Layout Primitives

| Class | Behavior |
| --- | --- |
| `.vbox` | Vertical flex container (`gap: 8px`). |
| `.hbox` | Horizontal flex container (`align-items: center`, `gap: 8px`). |
| `.center` | Flex container centering children on both axes. |
| `.spacer` | Flexible empty item (`flex: 1 1 0`) that pushes siblings apart. |
| `.wrap` | Enables `flex-wrap: wrap` on a flex container. |
| `.form-row` | Horizontal row (`gap: 10px`). Direct `input.text`, `input.password`, `textarea`, `select`, `progress`, and `input.range` children stretch to fill remaining space. |
| `.form-label` | Fixed `140px` label column inside `.form-row`. |
| `.btn-row` | Right-aligned horizontal action button row (`gap: 8px`). |
| `.grid-2` / `.grid-3` | Two- or three-column flex-wrap grids (`row-gap: 8px`, percentage widths with `2%` horizontal gutter). |
| `.scroll-y` | Vertical scrolling container (`overflow-y: auto; overflow-x: hidden`). |

### Spacing Modifiers

| Class | Effect |
| --- | --- |
| `.gap-none` / `.gap-tight` / `.gap-wide` | Sets `gap` to `0`, `4px`, or `16px`. |
| `.pad-none` / `.pad-tight` / `.pad-wide` | Sets `padding` to `0`, `6px 8px`, or `18px 20px`. |

## Reference: Component Classes

| Class | Notes |
| --- | --- |
| `.card` | Vertical flex surface with dark-slate gradient, `1px` bevel border, `6px` radius, and `12px 14px` padding. |
| `.dialog` | Dialog container (`min-width: 320px`, `max-width: 720px`, `padding: 0`) meant to hold `.panel-header`, `.dialog-body`, and `.dialog-footer`. |
| `.dialog-body` | Padded vertical flex body (`gap: 10px`, `padding: 14px 16px 16px 16px`). |
| `.dialog-footer` | Right-aligned horizontal footer bar with recessed background and top rule. |
| `.modal-backdrop` | Fixed full-viewport dimmed overlay that centers a child dialog (`z-index: 100`). |
| `.badge` | Pill label. Variants: `.badge.accent`, `.badge.ok`, `.badge.warn`, `.badge.danger`. |
| `.divider` | `1px` horizontal rule matching Kaira's recessed slate bevel. |
| `.stat-chip` | Compact sunken HUD chip; pair with `.stat-label` and `.stat-value` spans inside. |
| `.toast` | Notification banner with a `3px` left accent bar. Variants: `.toast.accent`, `.toast.ok`, `.toast.warn`, `.toast.danger`. |

## Reference: Built-in `<template>` Components

All built-in templates are embedded into the runtime and served with zero disk I/O under `?kaira/templates/`. Place a matching file at `kaira/templates/<file>` in your project root to override any built-in template.

| URI | Template Name | Content Target | Wraps |
| --- | --- | --- | --- |
| `?kaira/templates/dialog.rml` | `kaira-dialog` | `kaira_dialog_content` | `.dialog > .dialog-body` |
| `?kaira/templates/confirm_modal.rml` | `kaira-confirm-modal` | `kaira_modal_content` | `.modal-backdrop > .dialog > .dialog-body` |
| `?kaira/templates/card.rml` | `kaira-card` | `kaira_card_content` | `.card` |
| `?kaira/templates/stat_chip.rml` | `kaira-stat-chip` | `kaira_stat_chip_content` | `.stat-chip` |
| `?kaira/templates/toast.rml` | `kaira-toast` | `kaira_toast_content` | `.toast.accent` |

Re-attaching the `ResourceManager` via `UiContext::setResourceManager()` clears RmlUi's template cache so updated overrides take effect cleanly.
