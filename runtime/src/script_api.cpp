// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/script_api.hpp"

#include <array>

namespace kaira::runtime
{

namespace
{

constexpr std::array kScriptApiSymbols = std::to_array<ScriptApiSymbol>({
    // globals
    {"", "log", "(...)", "", "write a message to the Kaira output log", ScriptApiSymbolKind::Function},
    {"", "print", "(...)", "", "alias for log(...)", ScriptApiSymbolKind::Function},
    {"", "exports", "(table)", "", "declare inspector-editable properties for this script", ScriptApiSymbolKind::Function},
    {"", "node", "", "Node", "entity this script is attached to", ScriptApiSymbolKind::Variable},
    {"", "props", "", "table", "resolved exported property values for this entity", ScriptApiSymbolKind::Variable},
    {"", "scene", "", "module", "scene node lookup helpers", ScriptApiSymbolKind::Module},
    {"", "input", "", "module", "keyboard input queries", ScriptApiSymbolKind::Module},
    {"", "physics", "", "module", "physics world queries and gravity", ScriptApiSymbolKind::Module},
    {"", "tween", "", "module", "tween creation helpers", ScriptApiSymbolKind::Module},
    {"", "ui", "", "module", "RmlUi document, data model, and event helpers", ScriptApiSymbolKind::Module},
    {"", "Ease", "", "enum", "easing curve constants for tweens", ScriptApiSymbolKind::Module},
    {"", "Key", "", "enum", "keyboard key constants for input queries", ScriptApiSymbolKind::Module},

    // lifecycle callbacks
    {"", "onReady", "()", "", "called once after the script environment is initialized", ScriptApiSymbolKind::Callback},
    {"", "onUpdate", "(dt)", "", "called every rendered frame with delta time in seconds", ScriptApiSymbolKind::Callback},
    {"", "onFixedUpdate", "(fixedDt)", "", "called every fixed simulation step", ScriptApiSymbolKind::Callback},
    {"", "onDestroy", "()", "", "called when the scene is cleared or the script is torn down", ScriptApiSymbolKind::Callback},

    // scene module
    {"scene", "findNode", "(id)", "Node|nil", "find a node by numeric entity id", ScriptApiSymbolKind::Function},
    {"scene", "findNodeByName", "(name)", "Node|nil", "find the first node matching name", ScriptApiSymbolKind::Function},

    // input module
    {"input", "isKeyDown", "(key)", "bool", "return true while key is held down", ScriptApiSymbolKind::Function},
    {"input", "isKeyPressed", "(key)", "bool", "return true on the frame key was pressed", ScriptApiSymbolKind::Function},

    // physics module
    {"physics", "raycast", "(ox, oy, dx, dy)", "table|nil", "cast a ray and return the closest hit table or nil", ScriptApiSymbolKind::Function},
    {"physics", "getGravity", "()", "number, number", "return physics gravity vector (gx, gy)", ScriptApiSymbolKind::Function},
    {"physics", "setGravity", "(gx, gy)", "", "set physics gravity vector", ScriptApiSymbolKind::Function},

    // tween module
    {"tween", "create", "()", "Tween|nil", "create a new tween sequence", ScriptApiSymbolKind::Function},

    // ui module
    {"ui", "load", "(path)", "int", "load an RML document from file and return its handle id", ScriptApiSymbolKind::Function},
    {"ui", "loadMemory", "(rml, sourceUrl?)", "int", "load an RML document from string and return its handle id", ScriptApiSymbolKind::Function},
    {"ui", "unload", "(handleId)", "bool", "unload a previously loaded UI document", ScriptApiSymbolKind::Function},
    {"ui", "show", "(handleId)", "bool", "show a loaded UI document", ScriptApiSymbolKind::Function},
    {"ui", "hide", "(handleId)", "bool", "hide a loaded UI document", ScriptApiSymbolKind::Function},
    {"ui", "clear", "()", "", "unload all UI documents", ScriptApiSymbolKind::Function},
    {"ui", "loadFont", "(path, fallback?)", "bool", "load a font face for UI rendering", ScriptApiSymbolKind::Function},
    {"ui", "setDefaultTheme", "(enabled)", "", "enable or disable the embedded default RCSS theme", ScriptApiSymbolKind::Function},
    {"ui", "createModel", "(name)", "bool", "create a named UI data model", ScriptApiSymbolKind::Function},
    {"ui", "removeModel", "(name)", "bool", "remove a named UI data model", ScriptApiSymbolKind::Function},
    {"ui", "set", "(modelName, key, value)", "bool", "set a scalar value in a UI data model", ScriptApiSymbolKind::Function},
    {"ui", "get", "(modelName, key)", "any", "get a value from a UI data model", ScriptApiSymbolKind::Function},
    {"ui", "bindEvent", "(modelName, eventName)", "bool", "bind a UI data model event name", ScriptApiSymbolKind::Function},
    {"ui", "on", "(eventName, callback)", "int", "subscribe a Lua callback to a UI event and return its subscription id", ScriptApiSymbolKind::Function},
    {"ui", "off", "(subscriptionId)", "bool", "unsubscribe a Lua UI event listener", ScriptApiSymbolKind::Function},
    {"ui", "emit", "(eventName, ...)", "", "emit a UI event to listeners and SignalDispatcher", ScriptApiSymbolKind::Function},

    // Ease enum
    {"Ease", "Linear", "", "int", "linear easing", ScriptApiSymbolKind::EnumValue},
    {"Ease", "QuadIn", "", "int", "quadratic ease in", ScriptApiSymbolKind::EnumValue},
    {"Ease", "QuadOut", "", "int", "quadratic ease out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "QuadInOut", "", "int", "quadratic ease in and out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "CubicIn", "", "int", "cubic ease in", ScriptApiSymbolKind::EnumValue},
    {"Ease", "CubicOut", "", "int", "cubic ease out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "CubicInOut", "", "int", "cubic ease in and out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "SineIn", "", "int", "sine ease in", ScriptApiSymbolKind::EnumValue},
    {"Ease", "SineOut", "", "int", "sine ease out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "SineInOut", "", "int", "sine ease in and out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "ExpoIn", "", "int", "exponential ease in", ScriptApiSymbolKind::EnumValue},
    {"Ease", "ExpoOut", "", "int", "exponential ease out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "ExpoInOut", "", "int", "exponential ease in and out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "BackIn", "", "int", "back ease in", ScriptApiSymbolKind::EnumValue},
    {"Ease", "BackOut", "", "int", "back ease out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "BackInOut", "", "int", "back ease in and out", ScriptApiSymbolKind::EnumValue},
    {"Ease", "BounceOut", "", "int", "bounce ease out", ScriptApiSymbolKind::EnumValue},

    // Key enum
    {"Key", "A", "", "int", "A key", ScriptApiSymbolKind::EnumValue},
    {"Key", "D", "", "int", "D key", ScriptApiSymbolKind::EnumValue},
    {"Key", "E", "", "int", "E key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Q", "", "int", "Q key", ScriptApiSymbolKind::EnumValue},
    {"Key", "R", "", "int", "R key", ScriptApiSymbolKind::EnumValue},
    {"Key", "S", "", "int", "S key", ScriptApiSymbolKind::EnumValue},
    {"Key", "W", "", "int", "W key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Up", "", "int", "Up arrow key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Down", "", "int", "Down arrow key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Left", "", "int", "Left arrow key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Right", "", "int", "Right arrow key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Space", "", "int", "Space key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Enter", "", "int", "Enter key", ScriptApiSymbolKind::EnumValue},
    {"Key", "Escape", "", "int", "Escape key", ScriptApiSymbolKind::EnumValue},
    {"Key", "LShift", "", "int", "Left Shift key", ScriptApiSymbolKind::EnumValue},
    {"Key", "RShift", "", "int", "Right Shift key", ScriptApiSymbolKind::EnumValue},

    // Node methods
    {"Node", "getId", "()", "int", "return the node's entity id", ScriptApiSymbolKind::Method},
    {"Node", "getName", "()", "string", "return the node's name", ScriptApiSymbolKind::Method},
    {"Node", "getPosition", "()", "number, number", "return local position (x, y)", ScriptApiSymbolKind::Method},
    {"Node", "getWorldPosition", "()", "number, number", "return world position (x, y)", ScriptApiSymbolKind::Method},
    {"Node", "setPosition", "(x, y)", "", "set local position and sync attached physics body", ScriptApiSymbolKind::Method},
    {"Node", "getRotation", "()", "number", "return local rotation in radians", ScriptApiSymbolKind::Method},
    {"Node", "setRotation", "(radians)", "", "set local rotation in radians and sync physics body", ScriptApiSymbolKind::Method},
    {"Node", "getScale", "()", "number, number", "return local scale (x, y)", ScriptApiSymbolKind::Method},
    {"Node", "setScale", "(x, y)", "", "set local scale", ScriptApiSymbolKind::Method},
    {"Node", "setColor", "(r, g, b, a?)", "", "set sprite tint color", ScriptApiSymbolKind::Method},
    {"Node", "setVisible", "(visible)", "", "set sprite visibility", ScriptApiSymbolKind::Method},
    {"Node", "playAnimation", "(clipName, restart?)", "bool", "play a sprite animation clip", ScriptApiSymbolKind::Method},
    {"Node", "stopAnimation", "()", "", "stop the active sprite animation", ScriptApiSymbolKind::Method},
    {"Node", "pauseAnimation", "()", "", "pause the active sprite animation", ScriptApiSymbolKind::Method},
    {"Node", "setAnimationFrame", "(frame)", "", "set the current sprite animation frame index", ScriptApiSymbolKind::Method},
    {"Node", "getAnimation", "()", "string|nil", "return the current sprite animation clip name or nil", ScriptApiSymbolKind::Method},
    {"Node", "isAnimationPlaying", "()", "bool", "return true if a sprite animation is playing", ScriptApiSymbolKind::Method},
    {"Node", "playPropertyAnimation", "(clipName, restart?)", "bool", "play a property animation clip", ScriptApiSymbolKind::Method},
    {"Node", "pausePropertyAnimation", "()", "", "pause the active property animation", ScriptApiSymbolKind::Method},
    {"Node", "stopPropertyAnimation", "()", "", "stop the active property animation", ScriptApiSymbolKind::Method},
    {"Node", "seekPropertyAnimation", "(time)", "", "seek the active property animation to time in seconds", ScriptApiSymbolKind::Method},
    {"Node", "getVelocity", "()", "number, number", "return linear velocity (vx, vy)", ScriptApiSymbolKind::Method},
    {"Node", "setVelocity", "(vx, vy)", "", "set linear velocity", ScriptApiSymbolKind::Method},
    {"Node", "getAngularVelocity", "()", "number", "return angular velocity", ScriptApiSymbolKind::Method},
    {"Node", "setAngularVelocity", "(w)", "", "set angular velocity", ScriptApiSymbolKind::Method},
    {"Node", "applyForce", "(fx, fy)", "", "apply a continuous force to the physics body", ScriptApiSymbolKind::Method},
    {"Node", "applyImpulse", "(ix, iy)", "", "apply an instant impulse to the physics body", ScriptApiSymbolKind::Method},
    {"Node", "applyTorque", "(torque)", "", "apply torque to the physics body", ScriptApiSymbolKind::Method},
    {"Node", "moveAndSlide", "(vx, vy, dt)", "table|nil", "move a character body with collision sliding", ScriptApiSymbolKind::Method},
    {"Node", "isGrounded", "(distance?, maxSlopeDegrees?)", "bool", "return true when the character body is grounded", ScriptApiSymbolKind::Method},
    {"Node", "connect", "(signal, fn)", "int", "connect a Lua callback to a signal on this node", ScriptApiSymbolKind::Method},
    {"Node", "disconnect", "(connectionId)", "bool", "disconnect a signal connection by id", ScriptApiSymbolKind::Method},
    {"Node", "emit", "(signal, ...)", "", "emit a named signal from this node", ScriptApiSymbolKind::Method},

    // Tween methods
    {"Tween", "property", "(node, path, target, duration, ease?)", "Tween", "animate a property on node toward target", ScriptApiSymbolKind::Method},
    {"Tween", "interval", "(duration)", "Tween", "append a delay interval in seconds", ScriptApiSymbolKind::Method},
    {"Tween", "callback", "(fn)", "Tween", "append a callback step", ScriptApiSymbolKind::Method},
    {"Tween", "parallel", "()", "Tween", "run the next step in parallel with the previous step", ScriptApiSymbolKind::Method},
    {"Tween", "setEase", "(ease)", "Tween", "set the default easing curve for subsequent steps", ScriptApiSymbolKind::Method},
    {"Tween", "setLoops", "(loops)", "Tween", "set loop count (-1 for infinite)", ScriptApiSymbolKind::Method},
    {"Tween", "onComplete", "(fn)", "Tween", "register a callback invoked when the tween finishes", ScriptApiSymbolKind::Method},
    {"Tween", "pause", "()", "", "pause tween playback", ScriptApiSymbolKind::Method},
    {"Tween", "resume", "()", "", "resume paused tween playback", ScriptApiSymbolKind::Method},
    {"Tween", "kill", "()", "", "cancel and remove the tween", ScriptApiSymbolKind::Method},
    {"Tween", "isRunning", "()", "bool", "return true while the tween is running", ScriptApiSymbolKind::Method},
    {"Tween", "isFinished", "()", "bool", "return true when the tween has finished or been killed", ScriptApiSymbolKind::Method},
    {"Tween", "isPaused", "()", "bool", "return true while the tween is paused", ScriptApiSymbolKind::Method},
});

} // namespace

std::span<const ScriptApiSymbol> scriptApiSymbols()
{
    return kScriptApiSymbols;
}

} // namespace kaira::runtime
