// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace kaira::shared
{

/// 2D floating-point vector
using Vec2 = glm::vec2;
/// 4D floating-point vector (commonly RGBA colors)
using Vec4 = glm::vec4;
/// 2D integer vector
using IVec2 = glm::ivec2;
/// 3x3 matrix for 2D affine transforms
using Mat3 = glm::mat3;
/// 4x4 matrix for projection and rendering
using Mat4 = glm::mat4;

} // namespace kaira::shared
