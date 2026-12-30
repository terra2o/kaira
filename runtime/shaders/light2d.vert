// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#version 450

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;

layout(push_constant) uniform PushConstants
{
    mat4 viewProj;
} pc;

layout(location = 0) out vec2 fragLocalPos;
layout(location = 1) out vec4 fragLightColor;

void main()
{
    gl_Position = pc.viewProj * vec4(inPos, 0.0, 1.0);
    fragLocalPos = inUv;
    fragLightColor = inColor;
}
