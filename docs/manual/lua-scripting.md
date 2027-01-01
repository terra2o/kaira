<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Lua Scripting

Kaira uses **Lua 5.4** (vendored in `third_party/lua`) for gameplay scripting. Each scripted entity gets its own isolated Lua environment table backed by the global engine modules. If you prefer to write gameplay in C++20 instead of (or alongside) Lua, see [C++ Development](cpp-development.md).

## How Scripting Works in Kaira

When a scene starts, `ScriptEngine` scans all entities with a `Script` component, loads each `.lua` file relative to the project root, and runs it inside an isolated environment containing:

- `entity`: a handle to the entity the script is attached to.
- `props`: a table containing exported property values (merged with any per-entity overrides saved in the `.kscene` file).
- `exports`: a helper function used to declare Inspector-editable properties.

Globals such as `scene`, `input`, `physics`, `tween`, `ui`, `audio`, `Ease`, `Key`, `MouseButton`, `GamepadButton`, `GamepadAxis`, `log`, `print`, and standard Lua libraries are shared across scripts via the environment's `__index` metatable.

## Creating and Attaching a Script

1. Create a `.lua` file in your project (for example `scripts/player.lua`).
2. Select an entity in the **Scene Hierarchy**.
3. Attach or configure the **Script** component in the **Inspector** with the project-relative path (for example `scripts/player.lua`).
4. Switch to the **Script** view (`Ctrl+2`) to edit the file in the built-in `KTextEditor`.

## Lifecycle Callbacks

Define any of these global functions inside your script file; Kaira calls them automatically if present:

- `onReady()`: called once after the script loads and `props` defaults are merged.
- `onUpdate(dt)`: called every frame with the frame delta time in seconds.
- `onFixedUpdate(fixedDt)`: called on each fixed simulation step (default `1/60s`).
- `onDestroy()`: called when the scene is cleared or the script is unloaded/replaced.

### `onUpdate(dt)` vs `onFixedUpdate(fixedDt)`

`onUpdate(dt)` runs once per rendered frame, so `dt` varies with frame rate. Use it for frame-tied logic such as edge-triggered input (`input.isKeyPressed`, `input.isMouseButtonPressed`), UI updates, visual effects, and non-physics animation.

`onFixedUpdate(fixedDt)` runs on a fixed timestep accumulator (default `1/60s`, capped at `8` steps per frame) alongside Box2D physics. On a high-refresh display it may run 0 times on a given frame; after a slow frame it may run multiple times with the same `fixedDt`. Use it for physics calls such as `entity:setVelocity`, `entity:applyForce`, `entity:applyImpulse`, and `entity:moveAndSlide` so simulation behaves consistently across frame rates.

Because `onFixedUpdate` can be skipped on fast frames, do not put edge-triggered press or release checks (`isKeyPressed`, `isMouseButtonPressed`, `isMouseButtonReleased`) exclusively inside it, or inputs can be missed. Held-state checks (`isKeyDown`, `isMouseButtonDown`) are safe in `onFixedUpdate`; for one-shot actions, read the press in `onUpdate` into a flag and consume that flag in `onFixedUpdate`.

For `RigidBody2D` entities, prefer driving motion with `setVelocity`, `applyForce`, or `applyImpulse` instead of calling `setPosition` every frame. `setPosition` teleports the body without updating linear velocity, so releasing the body drops it straight down instead of carrying momentum.

## Exported Properties (`exports` and `props`)

Call `exports { ... }` at the top level of your script to expose tweakable properties in the **Inspector**. Each entry can be either a plain default value (type inferred automatically) or a descriptor table with metadata:

```lua
exports {
    moveSpeed = { type = "float", default = 280.0, min = 0, max = 1000, step = 10, label = "Move Speed", order = 1 },
    tint = { type = "color", default = { 1, 1, 1, 1 }, order = 2 },
    startVisible = true,
}
```

When the script runs, Kaira merges declared defaults into `props` without overwriting any per-entity overrides set in the editor. Always read tunable values from `props.<name>`.

```{note}
During static Inspector inspection, Kaira runs your script in a restricted Lua state without file/code loading helpers (`dofile`, `loadfile`, `load`, `require`, `collectgarbage`) and with an instruction limit of `100000`. Keep top-level code simple and put gameplay logic inside lifecycle callbacks.
```

## Logging and Debugging

Use `log(...)` or `print(...)` to emit messages. Multiple arguments are joined with tabs and forwarded to the runtime log callback (shown in the editor's **Output** panel).

Syntax errors, load errors, and runtime errors inside lifecycle callbacks are caught via `lua_pcall` and reported in the **Output** panel with the script path or callback name so the rest of the scene can keep running.

## Worked Examples

### Moving an Entity with Keyboard Input

```lua
exports {
    speed = { type = "float", default = 220.0, min = 0, max = 1000 },
}

function onUpdate(dt)
    local x, y = entity:getPosition()

    if input.isKeyDown(Key.D) or input.isKeyDown(Key.Right) then
        x = x + props.speed * dt
    end
    if input.isKeyDown(Key.A) or input.isKeyDown(Key.Left) then
        x = x - props.speed * dt
    end
    if input.isKeyDown(Key.W) or input.isKeyDown(Key.Up) then
        y = y - props.speed * dt
    end
    if input.isKeyDown(Key.S) or input.isKeyDown(Key.Down) then
        y = y + props.speed * dt
    end

    entity:setPosition(x, y)
end
```

### Toggling Sprite Color on Key Press

```lua
function onUpdate(dt)
    if input.isKeyPressed(Key.Space) then
        entity:setColor(1.0, 0.4, 0.4, 1.0)
        log("Flashed:", entity:getName())
    end
end
```

### Jumping with a Dynamic Rigid Body 2D

```lua
exports {
    jumpSpeed = { type = "float", default = 8.0, min = 0, max = 50 },
}

function onUpdate(dt)
    if input.isKeyPressed(Key.Space) and entity:isGrounded() then
        local vx, _ = entity:getVelocity()
        entity:setVelocity(vx, props.jumpSpeed)
    end
end
```

### Finding Another Entity by ID

```lua
function onReady()
    local target = scene.findEntity(2)
    if target then
        log("Found entity:", target:getName(), "at", target:getPosition())
    end
end
```

### Moving a CharacterBody2D with `moveAndSlide`

Read edge-triggered presses in `onUpdate`, then step movement inside `onFixedUpdate` so collision sliding stays consistent across frame rates:

```lua
exports {
    moveSpeed = { type = "float", default = 6.0, min = 0, max = 50 },
    jumpSpeed = { type = "float", default = 10.0, min = 0, max = 50 },
}

local vx = 0.0
local vy = 0.0
local jumpQueued = false

function onUpdate(dt)
    if input.isKeyPressed(Key.Space) then
        jumpQueued = true
    end
end

function onFixedUpdate(fixedDt)
    local dir = 0.0
    if input.isKeyDown(Key.D) or input.isKeyDown(Key.Right) then
        dir = dir + 1.0
    end
    if input.isKeyDown(Key.A) or input.isKeyDown(Key.Left) then
        dir = dir - 1.0
    end

    local gx, gy = physics.getGravity()
    vx = dir * props.moveSpeed
    vy = vy + gy * fixedDt

    if jumpQueued then
        jumpQueued = false
        if entity:isGrounded() then
            vy = props.jumpSpeed
        end
    end

    local result = entity:moveAndSlide(vx, vy, fixedDt)
    if result then
        vx = result.vx
        vy = result.vy
        if result.onFloor and vy < 0.0 then
            vy = 0.0
        end
    end
end
```

`physics.getGravity()` returns the project's configured world gravity from `project.kaira` (defaulting to `0, -9.81` m/s^2). Adjust `gravity` in **Project Settings** rather than hardcoding a per-script value. If you want a character to fall faster than rigid bodies, multiply `gy` by a local scale factor in the script.

### Playing Sound Effects and Music

```lua
function onReady()
    audio.addBus("SFX", "Master")
    audio.setBusVolumeDb("SFX", -6.0)
    audio.playMusic("audio/theme.ogg", true, "Master")
end

function onUpdate(dt)
    if input.isKeyPressed(Key.Space) then
        audio.playSound("audio/jump.wav", "SFX")
    end
    if input.isKeyPressed(Key.M) then
        if audio.isMusicPlaying() then
            audio.pauseMusic()
        else
            audio.resumeMusic()
        end
    end
end
```

### Animating Properties with a Tween

```lua
function onReady()
    local x, y = entity:getPosition()
    local tw = tween.create()
    if not tw then
        return
    end

    tw:setEase(Ease.QuadOut)
        :property(entity, "pos", { x + 4.0, y }, 0.6)
        :parallel()
        :property(entity, "sprite.color", { 1.0, 0.5, 0.5, 1.0 }, 0.6)
        :interval(0.2)
        :onComplete(function()
            log("Tween finished for", entity:getName())
        end)
end
```

### Connecting and Emitting Signals

```lua
local connId = 0

function onReady()
    connId = entity:connect("body_entered", function(other)
        if other then
            log("Hit:", other:getName())
        end
        entity:emit("scored", 10)
    end)
end

function onDestroy()
    if connId ~= 0 then
        entity:disconnect(connId)
        connId = 0
    end
end
```

### Updating an RmlUi Data Model and Handling Events

Populate all initial keys before calling `ui.load()` so RmlUi binds them when the document parses:

```lua
local score = 0
local hudHandle = 0

function onReady()
    ui.createModel("hud", { score = score })
    ui.bindEvent("hud", "reset_clicked")
    ui.on("reset_clicked", function()
        score = 0
        ui.set("hud", "score", score)
    end)
    hudHandle = ui.load("ui/hud.rml")
end

function onUpdate(dt)
    if input.isKeyPressed(Key.E) then
        score = score + 1
        ui.set("hud", "score", score)
    end
end

function onDestroy()
    if hudHandle ~= 0 then
        ui.unload(hudHandle)
        hudHandle = 0
    end
end
```
