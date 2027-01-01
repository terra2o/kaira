// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <span>
#include <string_view>

namespace kaira::runtime
{

/// category of a Lua API symbol exposed to gameplay scripts
enum class ScriptApiSymbolKind {
    Function,
    Method,
    Module,
    EnumValue,
    Variable,
    Callback,
};

/// metadata describing a single global, module function, enum constant, userdata method, or lifecycle callback
struct ScriptApiSymbol {
    std::string_view scope; ///< empty for globals/callbacks, module name (`"scene"`), or type (`"Entity"`, `"Tween"`)
    std::string_view name; ///< Lua identifier
    std::string_view signature; ///< parameter list shown alongside the name, e.g. `"(x, y)"`
    std::string_view returnType; ///< short return type label, e.g. `"Entity|nil"` or `"bool"`
    std::string_view doc; ///< one-line summary shown in completion tooltips
    ScriptApiSymbolKind kind = ScriptApiSymbolKind::Function; ///< symbol category
};

/// returns the static descriptor list for all Lua API globals, modules, enums, types, and callbacks
[[nodiscard]] std::span<const ScriptApiSymbol> scriptApiSymbols();

} // namespace kaira::runtime
