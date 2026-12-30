// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#version 450

layout(location = 0) in vec2 inPos;

layout(push_constant) uniform PushConstants
{
    mat4 viewProj;
} pc;

void main()
{
    gl_Position = pc.viewProj * vec4(inPos, 0.0, 1.0);
}
