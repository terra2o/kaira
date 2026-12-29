// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

namespace kaira::runtime
{

/// locates a readable sans-serif font file on the host system; returns an empty string if none is found
[[nodiscard]] std::string findSystemSansFont();

} // namespace kaira::runtime
