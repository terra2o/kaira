// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#version 450

layout(location = 0) in vec2 fragUv;

layout(set = 0, binding = 0) uniform sampler2D lightmapSampler;

layout(location = 0) out vec4 outColor;

void main()
{
    vec3 light = texture(lightmapSampler, fragUv).rgb;
    outColor = vec4(light, 1.0);
}
