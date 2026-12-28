// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#version 450

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec2 inUv;

layout(push_constant) uniform PushConstants
{
    mat4 transform;
    vec2 translate;
} pc;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec2 fragUv;

void main()
{
    vec2 translatedPos = inPos + pc.translate;
    gl_Position = pc.transform * vec4(translatedPos, 0.0, 1.0);
    fragColor = inColor;
    fragUv = inUv;
}
