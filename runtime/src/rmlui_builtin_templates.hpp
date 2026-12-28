// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

namespace kaira::runtime
{

inline constexpr std::string_view kBuiltinUiTemplatePrefix = "?kaira/templates/";

/// returns embedded RML source for a `?kaira/templates/...` URI, or empty if unknown
std::string_view lookupBuiltinUiTemplate(std::string_view uri);

/// returns the relative project override path (for example `kaira/templates/dialog.rml`) for a built-in template URI, or empty if unknown
std::string_view builtinTemplateOverridePath(std::string_view uri);

} // namespace kaira::runtime
