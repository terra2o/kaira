// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#version 450

layout(location = 0) in vec2 fragLocalPos;
layout(location = 1) in vec4 fragLightColor;

layout(location = 0) out vec4 outColor;

void main()
{
    float dist = length(fragLocalPos);
    if (dist >= 1.0) {
        discard;
    }
    float falloff = max(fragLightColor.a, 0.01);
    float attenuation = pow(1.0 - dist, falloff);
    outColor = vec4(fragLightColor.rgb * attenuation, 1.0);
}
