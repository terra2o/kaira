<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Lua API Reference

This page lists the exact globals, modules, entity methods, and export descriptors exposed by `runtime/src/script_engine.cpp`.

## Globals and Logging

Each entity script environment provides:

| Name | Description |
| --- | --- |
| `entity` | `kaira.Entity` handle for the entity running this script. |
| `props` | Table of exported property values with per-entity Inspector overrides applied. |
| `exports(table)` | Declares properties to expose in the Inspector and merge defaults into `props`. |
| `log(...)` | Joins all arguments with tabs and emits an info message to the runtime log / Output panel. |
| `print(...)` | Alias for `log(...)`. |
| `scene` | Global module for querying the active scene. |
| `input` | Global module for querying keyboard, mouse, scroll, and gamepad state. |
| `physics` | Global module for 2D physics queries and gravity control. |
| `tween` | Global module for creating tween sequences. |
| `ui` | Global module for in-game RmlUi documents, data models, and named UI events. |
| `audio` | Global module for audio playback and bus mixer controls. |
| `Ease` | Table of integer easing curve constants for `tween` methods. |
| `Key` | Table of integer key codes for `input.*`. |
| `MouseButton` | Table of integer mouse button codes for `input.*`. |
| `GamepadButton` | Table of integer gamepad button codes for `input.*`. |
| `GamepadAxis` | Table of integer gamepad axis codes for `input.*`. |

## Lifecycle Callbacks

Define any of these global functions in a script file. Kaira invokes them automatically when present:

| Callback | Parameters | Description |
| --- | --- | --- |
| `onReady()` | none | Runs once after the script environment initializes and `props` defaults merge. |
| `onUpdate(dt)` | `dt` (`number`) | Runs every rendered frame with delta time in seconds. |
| `onFixedUpdate(fixedDt)` | `fixedDt` (`number`) | Runs on each fixed simulation step alongside physics. |
| `onDestroy()` | none | Runs when the scene clears or the script unloads. |

## Entity Handle

Methods on `kaira.Entity` (call with colon syntax, e.g. `entity:getPosition()`):

| Method | Returns | Description |
| --- | --- | --- |
| `entity:getId()` | `integer` | Returns the entity's numeric `EntityId` (`0` if invalid). |
| `entity:getName()` | `string` | Returns the entity's name (`""` if invalid). |
| `entity:getPosition()` | `number, number` | Returns local `x, y` position. |
| `entity:getWorldPosition()` | `number, number` | Returns world-space `x, y` position (matches Box2D body coordinates). |
| `entity:setPosition(x, y)` | none | Sets local `x, y` position. |
| `entity:getRotation()` | `number` | Returns local rotation in radians. |
| `entity:setRotation(radians)` | none | Sets local rotation in radians. |
| `entity:getScale()` | `number, number` | Returns local `x, y` scale. |
| `entity:setScale(x, y)` | none | Sets local `x, y` scale. |
| `entity:setColor(r, g, b, [a=1.0])` | none | Sets the entity's `Sprite` RGBA tint color (no-op if no sprite). |
| `entity:getColor()` | `r, g, b, a \| nil` | Returns the sprite's RGBA tint color, or `nil` if no sprite is present. |
| `entity:setVisible(visible)` | none | Sets the entity's `Sprite` or `Tilemap` visibility boolean (no-op if neither is present). |
| `entity:isVisible()` | `boolean` | Returns `true` when the entity's `Sprite` or `Tilemap` is visible. |
| `entity:setFlipX(flip)` | `boolean` | Sets horizontal mirroring on the entity's `Sprite`. Returns `false` if no sprite is present. |
| `entity:getFlipX()` | `boolean` | Returns `true` when the sprite is mirrored horizontally. |
| `entity:setFlipY(flip)` | `boolean` | Sets vertical mirroring on the entity's `Sprite`. Returns `false` if no sprite is present. |
| `entity:getFlipY()` | `boolean` | Returns `true` when the sprite is mirrored vertically. |
| `entity:setSpriteSize(width, height)` | `boolean` | Sets the base world-space dimensions on the entity's `Sprite`. Returns `false` if no sprite is present. |
| `entity:getSpriteSize()` | `width, height \| nil` | Returns the sprite's base world-space dimensions, or `nil` if no sprite is present. |
| `entity:setSpriteLayer(layer)` | `boolean` | Sets the draw order sorting layer on the entity's `Sprite`. Returns `false` if no sprite is present. |
| `entity:getSpriteLayer()` | `integer \| nil` | Returns the sprite's sorting layer, or `nil` if no sprite is present. |
| `entity:setTexture(path)` | `boolean` | Sets the sprite's texture path (`nil` or `""` clears to a solid quad). Returns `false` if no sprite is present. |
| `entity:getTexture()` | `string \| nil` | Returns the sprite's texture path, or `nil` if unset or no sprite is present. |
| `entity:setTilemapTint(r, g, b, [a=1.0])` | `boolean` | Sets the global RGBA tint color on the entity's `Tilemap`. Returns `false` if no tilemap is present. |
| `entity:getTilemapTint()` | `r, g, b, a \| nil` | Returns the tilemap's RGBA tint color, or `nil` if no tilemap is present. |
| `entity:setTilemapBaseLayer(layer)` | `boolean` | Sets the starting draw order layer on the entity's `Tilemap`. Returns `false` if no tilemap is present. |
| `entity:getTilemapBaseLayer()` | `integer \| nil` | Returns the tilemap's base sorting layer, or `nil` if no tilemap is present. |
| `entity:getShader()` | `string \| nil` | Returns the sprite's custom SPIR-V fragment shader path, or `nil` when using the default shader or when no sprite is present. |
| `entity:setShader(path)` | `boolean` | Sets the sprite's custom `.spv` fragment shader path (`nil` or `""` resets to the default shader). Returns `false` if no sprite is present. |
| `entity:getShaderParam(name)` | `number \| x, y \| x, y, z, w \| nil` | Returns unpacked numeric values for the named sprite shader parameter, or `nil` if unset or no sprite is present. |
| `entity:setShaderParam(name, ...)` | `boolean` | Sets or updates a named sprite shader parameter using 1 (`float`), 2 (`vec2`), or 4 (`vec4`) numeric arguments. Returns `false` if no sprite is present. |
| `entity:clearShaderParams()` | none | Clears all custom sprite shader parameters (no-op if no sprite). |
| `entity:setAtlasRegion(x, y, width, height)` | `boolean` | Enables atlas mode and sets the sprite's pixel-space sub-rectangle (`x`, `y`, `width`, `height`). Returns `false` if no sprite is present. |
| `entity:getAtlasRegion()` | `x, y, width, height \| nil` | Returns the sprite's atlas region in pixels, or `nil` when atlas mode is disabled or no sprite is present. |
| `entity:clearAtlasRegion()` | none | Disables atlas mode so the sprite renders the full texture (no-op if no sprite). |
| `entity:playAnimation(name, [restart=false])` | `boolean` | Plays a named clip on the entity's `AnimatedSprite2D` component; returns `false` if missing. |
| `entity:stopAnimation()` | none | Stops playback and resets the current clip to its `startFrame`. |
| `entity:pauseAnimation()` | none | Pauses playback while keeping the current clip and frame. |
| `entity:setAnimationFrame(index)` | none | Jumps directly to a 0-based frame index (clamped to the sheet grid). |
| `entity:getAnimation()` | `string \| nil` | Returns the active clip name, or `nil` if none is selected. |
| `entity:isAnimationPlaying()` | `boolean` | Returns `true` while sprite animation playback is active. |
| `entity:startParticles()` | `boolean` | Starts emitting particles on this entity (fires `burstCount` for one-shot emitters). |
| `entity:stopParticles()` | `boolean` | Stops spawning new particles while allowing live ones to expire. |
| `entity:restartParticles()` | `boolean` | Clears live particles, resets state, enables emission, and fires `burstCount` if > 0. |
| `entity:emitBurst([count])` | `integer` | Spawns `count` particles immediately (or `burstCount` when omitted), clamped to `maxParticles`. |
| `entity:clearParticles()` | `boolean` | Removes all live particles immediately. |
| `entity:isParticlesEmitting()` | `boolean` | Returns `true` when the particle emitter is actively emitting. |
| `entity:getParticleCount()` | `integer` | Returns the number of currently live particles. |
| `entity:setLightEnabled(enabled)` | `boolean` | Enables or disables a `PointLight2D` or `DirectionalLight2D` on this entity. |
| `entity:isLightEnabled()` | `boolean` | Returns `true` if the entity has an enabled light component. |
| `entity:setLightColor(r, g, b)` | `boolean` | Sets the linear RGB color on a `PointLight2D` or `DirectionalLight2D`. |
| `entity:setLightIntensity(intensity)` | `boolean` | Sets the brightness multiplier on a `PointLight2D` or `DirectionalLight2D`. |
| `entity:setLightRadius(radius)` | `boolean` | Sets the world-space attenuation radius on a `PointLight2D`. |
| `entity:setLightCastShadows(castShadows)` | `boolean` | Enables or disables stencil shadow casting on a `PointLight2D`. |
| `entity:getLightColor()` | `r, g, b \| nil` | Returns linear RGB color for a `PointLight2D` or `DirectionalLight2D`, or `nil` if no light is present. |
| `entity:getLightIntensity()` | `number \| nil` | Returns the brightness multiplier for a light component, or `nil` if no light is present. |
| `entity:getLightRadius()` | `number \| nil` | Returns the world-space attenuation radius for a `PointLight2D`, or `nil` if missing. |
| `entity:setLightFalloff(falloff)` | `boolean` | Sets the radial attenuation exponent on a `PointLight2D` (clamped to >= `0.01`). |
| `entity:getLightFalloff()` | `number \| nil` | Returns the radial attenuation exponent for a `PointLight2D`, or `nil` if missing. |
| `entity:getLightCastShadows()` | `boolean` | Returns `true` when the `PointLight2D` casts shadows. |
| `entity:setOccluderEnabled(enabled)` | `boolean` | Enables or disables a `LightOccluder2D` on this entity. |
| `entity:isOccluderEnabled()` | `boolean` | Returns `true` when the entity has an enabled `LightOccluder2D`. |
| `entity:setCameraZoom(zoom)` | `boolean` | Sets the orthographic zoom factor on a `Camera2D` (clamped to >= `0.01`). |
| `entity:getCameraZoom()` | `number \| nil` | Returns the zoom factor on a `Camera2D`, or `nil` if missing. |
| `entity:setCameraIgnoreRotation(ignore)` | `boolean` | Toggles whether a `Camera2D` ignores parent rotation. |
| `entity:isCameraIgnoreRotation()` | `boolean` | Returns `true` when the `Camera2D` ignores parent rotation. |
| `entity:setCameraPrimary(primary)` | `boolean` | Marks or unmarks a `Camera2D` as primary. Passing `true` clears `primary` on all other cameras in the scene. |
| `entity:isCameraPrimary()` | `boolean` | Returns `true` when the `Camera2D` is marked primary. |
| `entity:setCameraFollowTarget(targetEntity, [snap=false])` | `boolean` | Sets the runtime follow target for a `Camera2D` entity (`nil` clears the target). |
| `entity:snapCameraToTarget()` | `boolean` | Immediately snaps camera smoothing to the follow target or own transform. |
| `entity:setCameraSmoothing(enabled, [speed])` | `boolean` | Enables or disables exponential camera position smoothing and sets its decay speed (1/s). |
| `entity:setCameraFollowOffset(x, y)` | `boolean` | Sets the world-space offset added to the camera follow target position. |
| `entity:setCameraLimits(enabled, [left, right, bottom, top])` | `boolean` | Configures world-space bounds clamping keeping viewport edges inside the limit rect. |
| `entity:addCameraTrauma(amount)` | `boolean` | Adds shake trauma in `[0, 1]` to the camera (uses squared falloff). |
| `entity:shakeCamera(offsetMagnitude, duration, [maxRotation=0])` | `boolean` | Triggers a timed screen shake with temporary offset/rotation overrides. |
| `entity:stopCameraShake()` | `boolean` | Immediately clears camera screen shake and trauma. |
| `entity:playPropertyAnimation(name, [restart=false])` | `boolean` | Plays a named clip on the entity's `AnimationPlayer` component; returns `false` if missing. |
| `entity:pausePropertyAnimation()` | none | Pauses property animation playback while preserving the current time. |
| `entity:stopPropertyAnimation()` | none | Stops property animation playback and resets time back to `0`. |
| `entity:seekPropertyAnimation(time)` | none | Seeks the active property animation clip to `time` seconds and applies all tracks. |
| `entity:getPropertyAnimation()` | `string \| nil` | Returns the active property animation clip name, or `nil` if none is selected. |
| `entity:isPropertyAnimationPlaying()` | `boolean` | Returns `true` while property animation playback is active. |
| `entity:setPropertyAnimationSpeedScale(scale)` | `boolean` | Sets the runtime speed multiplier on the entity's `AnimationPlayer`. |
| `entity:getPropertyAnimationSpeedScale()` | `number \| nil` | Returns the runtime speed multiplier on the entity's `AnimationPlayer`, or `nil` if missing. |
| `entity:getVelocity()` | `number, number` | Returns linear velocity `vx, vy` from the entity's Box2D body (`0, 0` if none). |
| `entity:setVelocity(vx, vy)` | none | Sets linear velocity `vx, vy` on the entity's Box2D body (no-op if none). |
| `entity:getAngularVelocity()` | `number` | Returns angular velocity in radians per second from the entity's Box2D body (`0` if none). |
| `entity:setAngularVelocity(w)` | none | Sets angular velocity in radians per second on the entity's Box2D body (no-op if none). |
| `entity:applyForce(fx, fy)` | none | Applies a continuous force `(fx, fy)` to the entity's Box2D body (no-op if none). |
| `entity:applyImpulse(ix, iy)` | none | Applies an instant impulse `(ix, iy)` to the entity's Box2D body (no-op if none). |
| `entity:applyTorque(torque)` | none | Applies torque to the entity's Box2D body (no-op if none). |
| `entity:moveAndSlide(vx, vy, dt)` | `table` or `nil` | Moves a `CharacterBody2D` using collision sliding and updates its local transform. Returns `{ x, y, vx, vy, onFloor, onWall, onCeiling, floorNormalX, floorNormalY, wallNormalX, wallNormalY }`, or `nil` if the entity or physics world is invalid. |
| `entity:isGrounded([distance=0.1], [maxSlopeDegrees=60])` | `boolean` | Checks three downward rays (left, center, right) below the entity's solid collider bounds, ignoring sensors and its own body. Returns `true` if any ray hits a surface within `distance` no steeper than `maxSlopeDegrees`. |
| `entity:connect(signal, fn)` | `integer` | Connects a Lua callback `fn(...)` to a named signal on this entity and returns its connection id (`0` on failure). |
| `entity:disconnect(connectionId)` | `boolean` | Disconnects a signal connection by id and releases its Lua callback reference. |
| `entity:emit(signal, ...)` | none | Emits a named signal from this entity. Supports `nil`, booleans, numbers, strings, `Entity` handles, 2-element numeric tables (`vec2`), and 4-element numeric tables (`vec4`). |
| `entity:destroy()` | `boolean` | Queues this entity and its descendants for deferred destruction at the end of the current tick. |
| `entity:isValid()` | `boolean` | Returns `true` when the entity is alive and not queued for destruction. |
| `entity:getParent()` | `kaira.Entity` or `nil` | Returns the parent entity, or `nil` for root entities. |
| `entity:setParent(parent, [keepWorld=false])` | `boolean` | Reparents this entity under `parent` (pass `nil` to detach to root). Rejects invalid entities, self-parenting, and cycles. Preserves world position, rotation, and scale when `keepWorld` is `true`. Updates world transforms and syncs any attached physics body transform. |
| `entity:getChildren()` | `table` | Returns a 1-indexed array of direct child `kaira.Entity` handles. |
| `entity:findChild(name, [recursive=false])` | `kaira.Entity` or `nil` | Returns the first child matching `name` (direct only unless `recursive` is `true`), or `nil` if absent. |
| `entity:findByPath(path)` | `kaira.Entity` or `nil` | Resolves a `'/'`-separated relative path (supports `.` and `..`) starting from this entity, or `nil` if any segment fails to resolve. |
| `entity:isDescendantOf(ancestor)` | `boolean` | Returns `true` when `ancestor` appears in this entity's parent chain. |
| `entity:isVisible()` | `boolean` | Returns this entity's own `visible` flag. |
| `entity:setVisible(visible)` | none | Sets this entity's own `visible` flag (hiding the subtree from rendering when `false`). |
| `entity:isEnabled()` | `boolean` | Returns this entity's own `enabled` flag. |
| `entity:setEnabled(enabled)` | `boolean` | Sets this entity's own `enabled` flag (skipping scripts, lights, occluders, particles, and startup audio in the subtree when `false`). Returns `false` if the entity is invalid. |
| `entity:isVisibleInHierarchy()` | `boolean` | Returns `true` when this entity and all ancestors have `visible == true` and no hidden `Sprite` or `Tilemap` component. |
| `entity:isEnabledInHierarchy()` | `boolean` | Returns `true` when this entity and all ancestors have `enabled == true` and no disabled light or occluder component. |

When a non-looping clip reaches its `endFrame`, the entity emits the `"animation_finished"` signal with the finished clip name as its string argument.
When a non-looping property animation clip reaches its `duration`, the entity emits `"property_animation_finished"` with the finished clip name as its string argument.

## `scene` Module

| Function | Returns | Description |
| --- | --- | --- |
| `scene.findEntity(id)` | `kaira.Entity` or `nil` | Looks up an entity by numeric `EntityId`. |
| `scene.findEntityByName(name)` | `kaira.Entity` or `nil` | Returns the first entity matching `name`, or `nil`. |
| `scene.spawn(path, [x], [y], [rotation], [parent])` | `kaira.Entity` or `nil` | Loads and resolves a `.kscene` prefab relative to `project.kaira`, appends it to the active scene, initializes physics, animations, scripts, and signals, calls `onReady()`, and returns the first root entity (or `nil` on failure). |
| `scene.destroy(entity)` | `boolean` | Queues `entity` and its descendants for deferred destruction at the end of the current tick; returns `false` if invalid or already queued. |
| `scene.change(path, [stopMusic])` | `boolean` | Queues switching to a `.kscene` file resolved relative to `project.kaira` at the end of the current tick. `stopMusic` defaults to `true`; pass `false` to keep the active music stream playing. Returns `false` if the file does not exist or no scene is active. |
| `scene.reload([stopMusic])` | `boolean` | Queues reloading the active scene from disk at the end of the current tick. `stopMusic` defaults to `true`; pass `false` to keep the active music stream playing. Returns `false` for in-memory scenes with no source file path. |
| `scene.getCurrentPath()` | `string` or `nil` | Returns the `.kscene` file path of the active scene, or `nil` if empty or instantiated only in memory. |
| `scene.setLightingEnabled(enabled)` | none | Enables or disables the 2D lightmap pass for the active scene. |
| `scene.isLightingEnabled()` | `boolean` | Returns `true` when 2D lighting is enabled for the active scene. |
| `scene.setAmbientColor(r, g, b)` | none | Sets the active scene ambient RGB color. |
| `scene.getAmbientColor()` | `number, number, number` | Returns the active scene ambient RGB color `(r, g, b)`. |
| `scene.setAmbientIntensity(intensity)` | none | Sets the active scene ambient intensity multiplier. |
| `scene.getAmbientIntensity()` | `number` | Returns the active scene ambient intensity multiplier. |
| `scene.setLightingQuality(quality)` | none | Sets the lightmap preset (`"performance"` or `"quality"`). |
| `scene.getLightingQuality()` | `string` | Returns the active lightmap preset (`"performance"` or `"quality"`). |

## `input` Module

| Function | Returns | Description |
| --- | --- | --- |
| `input.isKeyDown(key)` | `boolean` | Returns `true` while the key is held down. |
| `input.isKeyPressed(key)` | `boolean` | Returns `true` on the frame the key was pressed. |
| `input.isKeyReleased(key)` | `boolean` | Returns `true` on the frame the key was released. |
| `input.getTextInput()` | `string` | Returns the UTF-8 text typed during the current frame (case preserved). |
| `input.isCharPressed(ch, caseSensitive?)` | `boolean` | Returns `true` if ASCII character `ch` was typed this frame (`caseSensitive` defaults to `false`). |
| `input.isMouseButtonDown(button)` | `boolean` | Returns `true` while the mouse button is held down. |
| `input.isMouseButtonPressed(button)` | `boolean` | Returns `true` on the frame the mouse button was pressed. |
| `input.isMouseButtonReleased(button)` | `boolean` | Returns `true` on the frame the mouse button was released. |
| `input.getMousePosition()` | `number, number` | Returns the current pointer position `x, y` in window coordinates. |
| `input.getMouseWorldPosition()` | `number, number` | Returns the current pointer position `x, y` in 2D world coordinates using the active camera. |
| `input.getMouseDelta()` | `number, number` | Returns accumulated pointer movement `dx, dy` for the current frame. |
| `input.getScrollDelta()` | `number, number` | Returns accumulated mouse wheel scroll offset `dx, dy` for the current frame. |
| `input.getGamepadCount()` | `integer` | Returns the number of currently connected gamepads. |
| `input.isGamepadConnected(index)` | `boolean` | Returns `true` if a gamepad is connected at 0-based `index`. |
| `input.isGamepadButtonDown(index, button)` | `boolean` | Returns `true` while `button` is held on the gamepad at 0-based `index`. |
| `input.isGamepadButtonPressed(index, button)` | `boolean` | Returns `true` on the frame `button` was pressed on the gamepad at 0-based `index`. |
| `input.isGamepadButtonReleased(index, button)` | `boolean` | Returns `true` on the frame `button` was released on the gamepad at 0-based `index`. |
| `input.getGamepadAxis(index, axis)` | `number` | Returns the normalized axis value in `[-1, 1]` for the gamepad at 0-based `index` (`0` if disconnected). |

### `Key` Constants

Bound keys:

- Letters: `Key.A` through `Key.Z`
- Digits: `Key.Num0` through `Key.Num9`
- Control / Editing: `Key.Escape`, `Key.Enter`, `Key.Space`, `Key.Tab`, `Key.Backspace`, `Key.Delete`
- Arrows: `Key.Up`, `Key.Down`, `Key.Left`, `Key.Right`
- Modifiers: `Key.LShift`, `Key.RShift`, `Key.LCtrl`, `Key.RCtrl`, `Key.LAlt`, `Key.RAlt`
- Function keys: `Key.F1` through `Key.F12`

### `MouseButton` Constants

`MouseButton.Left`, `MouseButton.Middle`, `MouseButton.Right`, `MouseButton.X1`, `MouseButton.X2`

### `GamepadButton` Constants

`GamepadButton.South`, `GamepadButton.East`, `GamepadButton.West`, `GamepadButton.North`, `GamepadButton.Back`, `GamepadButton.Guide`, `GamepadButton.Start`, `GamepadButton.LeftStick`, `GamepadButton.RightStick`, `GamepadButton.LeftShoulder`, `GamepadButton.RightShoulder`, `GamepadButton.DPadUp`, `GamepadButton.DPadDown`, `GamepadButton.DPadLeft`, `GamepadButton.DPadRight`

### `GamepadAxis` Constants

`GamepadAxis.LeftX`, `GamepadAxis.LeftY`, `GamepadAxis.RightX`, `GamepadAxis.RightY`, `GamepadAxis.LeftTrigger`, `GamepadAxis.RightTrigger`

Gamepad slot indices are 0-based (`0` through `input.getGamepadCount() - 1`). Negative or out-of-range indices return `false` for connection/button queries and `0` for axis queries.

## `physics` Module

| Function | Returns | Description |
| --- | --- | --- |
| `physics.raycast(originX, originY, deltaX, deltaY)` | `table` or `nil` | Casts a closest-hit ray along `(deltaX, deltaY)`. Returns `{ entity, x, y, normalX, normalY, fraction }` on hit, or `nil` on miss. |
| `physics.getGravity()` | `number, number` | Returns world gravity `gx, gy` in m/s^2 (`0, 0` if no physics world). Initialized from `gravity` in `project.kaira` (default `0, -9.81`). |
| `physics.setGravity(gx, gy)` | none | Sets world gravity `gx, gy` in m/s^2 at runtime, overriding the `project.kaira` default. |

## `tween` Module and `Tween` Handle

| Function | Returns | Description |
| --- | --- | --- |
| `tween.create()` | `kaira.Tween` or `nil` | Creates a new tween sequence managed by the active `TweenManager`. Returns `nil` if no tween manager exists. |

Methods on `kaira.Tween` (call with colon syntax, for example `tw:property(...)`). Builder methods return the `Tween` handle for chaining:

| Method | Returns | Description |
| --- | --- | --- |
| `tw:property(entity, path, target, duration, [ease])` | `kaira.Tween` | Animates `path` on `entity` toward `target` over `duration` seconds, optionally overriding the easing curve. Supported paths: `"pos"` (`{x, y}`), `"scale"` (`{x, y}`), `"rot"` (number), `"sprite.color"` (`{r, g, b, a}`), and `"script.*"` (number, `{x, y}`, or `{x, y, z, w}`). |
| `tw:interval(duration)` | `kaira.Tween` | Appends a delay interval in seconds. |
| `tw:callback(fn)` | `kaira.Tween` | Appends a Lua callback step. |
| `tw:parallel()` | `kaira.Tween` | Runs the next step in parallel with the previous step. |
| `tw:setEase(ease)` | `kaira.Tween` | Sets the default easing curve for subsequent steps. Accepts an `Ease` constant or matching string name. |
| `tw:setLoops(loops)` | `kaira.Tween` | Sets the repeat count (`-1` loops indefinitely). |
| `tw:onComplete(fn)` | `kaira.Tween` | Registers a Lua callback invoked when the tween finishes. |
| `tw:pause()` | none | Pauses tween playback. |
| `tw:resume()` | none | Resumes paused tween playback. |
| `tw:kill()` | none | Cancels and removes the tween. |
| `tw:isRunning()` | `boolean` | Returns `true` while the tween runs. |
| `tw:isFinished()` | `boolean` | Returns `true` when the tween finishes or cancels. |
| `tw:isPaused()` | `boolean` | Returns `true` while the tween is paused. |

### `Ease` Constants

`Ease.Linear`, `Ease.QuadIn`, `Ease.QuadOut`, `Ease.QuadInOut`, `Ease.CubicIn`, `Ease.CubicOut`, `Ease.CubicInOut`, `Ease.SineIn`, `Ease.SineOut`, `Ease.SineInOut`, `Ease.ExpoIn`, `Ease.ExpoOut`, `Ease.ExpoInOut`, `Ease.BackIn`, `Ease.BackOut`, `Ease.BackInOut`, `Ease.BounceOut`

## `audio` Module

Asset paths resolve relative to `project.kaira`.

| Function | Returns | Description |
| --- | --- | --- |
| `audio.playSound(path, [bus="Master"])` | `boolean` | Plays a one-shot sound effect on `bus`. |
| `audio.playSource(path, [volume=1.0], [pitch=1.0], [loop=false], [bus="Master"])` | `boolean` | Plays an audio source with volume, pitch, loop, and bus settings. |
| `audio.stopAllSources()` | none | Stops and unloads all active sources started via `audio.playSource`. |
| `audio.playMusic(path, [loop=true], [bus="Master"])` | `boolean` | Streams a music track on `bus`. |
| `audio.stopMusic()` | none | Stops and unloads the active music track. |
| `audio.pauseMusic()` | none | Pauses the active music track without unloading it. |
| `audio.resumeMusic()` | none | Resumes the paused music track. |
| `audio.isMusicPlaying()` | `boolean` | Returns `true` when a music track is loaded and playing. |
| `audio.addBus(name, [sendBus="Master"])` | `boolean` | Creates a named audio bus routing into `sendBus`. |
| `audio.removeBus(name)` | `boolean` | Removes a non-`Master` bus and reroutes its child buses to `Master`. |
| `audio.hasBus(name)` | `boolean` | Returns `true` when an audio bus named `name` exists. |
| `audio.getBusNames()` | `string[]` | Returns an array of all registered audio bus names. |
| `audio.setBusSend(name, sendBus)` | `boolean` | Routes bus `name` into `sendBus`. Rejects `Master` and routing cycles. |
| `audio.getBusSend(name)` | `string` | Returns the parent bus name for `name`, or `""` if none exists. |
| `audio.setBusVolumeDb(name, db)` | none | Sets bus volume in decibels (`<= -80` dB silences the bus). |
| `audio.getBusVolumeDb(name)` | `number` | Returns bus volume in decibels (`0.0` if unknown). |
| `audio.setBusMuted(name, muted)` | none | Mutes or unmutes a bus while preserving its stored volume. |
| `audio.isBusMuted(name)` | `boolean` | Returns `true` when bus `name` is muted. |
| `audio.setBusSolo(name, solo)` | none | Enables or disables solo state on a bus. |
| `audio.isBusSolo(name)` | `boolean` | Returns `true` when bus `name` is soloed. |
| `audio.dbToLinear(db)` | `number` | Converts decibels to linear gain (`<= -80` dB returns `0.0`). |
| `audio.linearToDb(linear)` | `number` | Converts linear gain to decibels (`<= 0.0` returns `-80.0`). |

## `ui` Module

| Function | Returns | Description |
| --- | --- | --- |
| `ui.load(path)` | `integer` | Loads and shows an RML document from disk (relative to `project.kaira`); returns `0` on failure. |
| `ui.loadMemory(rml, [sourceUrl="memory.rml"])` | `integer` | Loads and shows an RML document from a string (`sourceUrl` resolves relative to `project.kaira` for linked `.rcss`, templates, and images); returns `0` on failure. |
| `ui.unload(handle)` | `boolean` | Closes and removes a loaded document. |
| `ui.show(handle)` | `boolean` | Shows a loaded document. |
| `ui.hide(handle)` | `boolean` | Hides a loaded document. |
| `ui.clear()` | none | Closes all loaded documents. |
| `ui.loadFont(path, [fallback=false])` | `boolean` | Loads a font face into the UI context from disk (relative to `project.kaira`). |
| `ui.setDefaultTheme(enabled)` | none | Enables or disables Kaira's built-in default RCSS theme for newly loaded documents (enabled by default). |
| `ui.createModel(name, [defaults])` | `boolean` | Creates a named RmlUi data model for `data-model` bindings and optionally registers initial string-keyed values from `defaults`. |
| `ui.removeModel(name)` | `boolean` | Removes a named data model. |
| `ui.hasModel(name)` | `boolean` | Returns `true` when a data model with `name` exists. |
| `ui.set(model, key, value)` | `boolean` | Sets a dynamic value (`nil`, `boolean`, `integer`, `number`, or `string`) on `model` and marks it dirty. |
| `ui.get(model, key)` | value or `nil` | Returns the current value stored for `key` on `model`. |
| `ui.bindEvent(model, eventName)` | `boolean` | Binds a named RmlUi data-model event so firing it notifies `ui.on` listeners and forwards to `SignalDispatcher`. |
| `ui.on(eventName, fn)` | `integer` | Subscribes `fn(...)` to a named UI event; returns `0` on failure. Automatically released when the scene clears. |
| `ui.off(id)` | `boolean` | Removes a named UI event subscription and releases its Lua callback reference. |
| `ui.emit(eventName, ...)` | none | Emits a named UI event with scalar arguments to all listeners and `SignalDispatcher`. |

> **Ordering note:** RmlUi resolves `data-model` expressions (`{{score}}`, `data-text`, `data-if`, etc.) once when a document loads and drops any view whose variable does not already exist in the model. Always pass all initial keys via `ui.createModel(name, { ... })` or call `ui.set()` before calling `ui.load()` / `ui.loadMemory()`.

## Export Property Types and Fields

### Supported Types

| Type string | Aliases | Lua value format |
| --- | --- | --- |
| `"bool"` | `"boolean"` | `true` / `false` |
| `"int"` | `"integer"` | integer number |
| `"float"` | `"number"` | floating-point number |
| `"vec2"` | none | `{ x, y }` (2-element array) |
| `"vec4"` | none | `{ x, y, z, w }` (4-element array) |
| `"color"` | none | `{ r, g, b, a }` (4-element array) |
| `"string"` | none | string |

When using a shorthand plain value (without a descriptor table), Kaira infers `bool`, `int`, `float`, `string`, `vec2` (2-element numeric table), or `vec4` (4-element numeric table).

### Descriptor Table Fields

| Field | Type | Description |
| --- | --- | --- |
| `type` | `string` | Explicit property type (required for `"color"`). |
| `default` | varies | Required default value matching `type`. |
| `label` | `string` | Optional display label in the Inspector. |
| `min` | `number` | Optional minimum numeric value. |
| `max` | `number` | Optional maximum numeric value. |
| `step` | `number` | Optional spinbox step size. |
| `order` | `integer` | Optional explicit sort order (ordered properties sort before unordered ones, then by name). |
| `enum` | `string[]` | Optional list of string options for a combo box. |
| `asset` | `string` or `boolean` | Optional asset filter hint (for example `"texture"`, `"audio"`, `"scene"`; `true` maps to `"file"`). |
