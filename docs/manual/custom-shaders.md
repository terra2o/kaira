<!--
SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Custom Sprite Shaders

Custom sprite shaders are GLSL 450 fragment shaders (`#version 450`, Vulkan semantics) compiled to SPIR-V (`.spv`). All custom sprite pipelines share the built-in vertex shader (`runtime/shaders/sprite.vert`).

`ResourceManager` loads `.spv` binaries directly at runtime. Source `.frag` or `.glsl` files must be compiled before a sprite can use them.

## Creating a Shader

In the editor's Filesystem panel, right-click a folder and choose **New Sprite Shader...**. This creates a `.frag` file pre-filled with Kaira's push-constant layout and opens it in the script editor.

## Shader Interface

Custom fragment shaders receive:

- `layout(location = 0) in vec2 fragUv;` (interpolated UV coordinates)
- `layout(location = 1) in vec4 fragColor;` (sprite vertex color / tint)
- `layout(set = 0, binding = 0) uniform sampler2D texSampler;` (sprite texture, or a 1x1 white texture when `texturePath` is empty)
- Fragment push constants starting at byte offset `64` (bytes `0..63` hold the vertex shader's `mat4 viewProj`)

Minimal template:

```glsl
#version 450

layout(location = 0) in vec2 fragUv;
layout(location = 1) in vec4 fragColor;

layout(set = 0, binding = 0) uniform sampler2D texSampler;

layout(push_constant) uniform MaterialConstants
{
    layout(offset = 64) float uTime;
    layout(offset = 68) float uPad0;
    layout(offset = 72) float uPad1;
    layout(offset = 76) float uPad2;
    layout(offset = 80) vec4 uParams[3];
} mat;

layout(location = 0) out vec4 outColor;

void main()
{
    float pulse = 0.5 + 0.5 * sin(mat.uTime * max(mat.uParams[0].x, 1.0));
    vec4 tex = texture(texSampler, fragUv) * fragColor;
    outColor = vec4(tex.rgb * mix(0.6, 1.2, pulse), tex.a);
}
```

### Parameter Packing

`SpriteComponent::shaderParams` supports `float` (1 float), `vec2` (2 floats), and `vec4` (4 floats). Parameters are packed sequentially in insertion order into `mat.uParams[0..2]` (12 floats total, fitting within Vulkan's guaranteed 128-byte minimum push constant limit). Parameters beyond 12 floats are truncated and logged once.

`mat.uTime` is set to the runtime's monotonic elapsed time in seconds.

## Compiling to SPIR-V

Four options exist (all use `glslc` from `shaderc`, falling back to `glslangValidator` from `glslang`):

1. Script editor auto-compile: saving a `.frag` or `.glsl` file in the built-in **Script** editor automatically compiles it to `<name>.spv`, logs compiler output to the **Output** panel, and reloads the compiled `.spv` in the 2D viewport.
2. Editor right-click: right-click a `.frag` or `.glsl` file in the Filesystem panel and select **Compile to .spv**. Compiler output appears in the Output panel, and the viewport reloads the compiled `.spv` in place.
3. Asset pipeline CLI:

```bash
kaira_asset_pipeline compile-shaders <project_dir> <output_dir>
```

4. Direct CLI:

```bash
glslc -o shaders/custom.spv shaders/custom.frag
# or:
glslangValidator -V -o shaders/custom.spv shaders/custom.frag
```

## Assigning and Animating

- In the Inspector, select an entity with a **Sprite** component, set **Shader (.spv)** to a project-relative `.spv` file, and add entries under **Shader Params**.
- In Lua scripts, call `entity:setShader(path)`, `entity:getShader()`, `entity:setShaderParam(name, ...)`, `entity:getShaderParam(name)`, and `entity:clearShaderParams()`. See [Lua API Reference](lua-api-reference.md) for signatures.

If a referenced `.spv` file is missing or invalid, the runtime logs an error once per path and falls back to the built-in `sprite.frag`.
