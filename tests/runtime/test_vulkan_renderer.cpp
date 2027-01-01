// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/runtime/ui_context.hpp"
#include "sprite_frag.hpp"
#include "ui_context_internal.hpp"
#include "vulkan_renderer.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

using namespace kaira::runtime;

namespace
{

void requireImpl(bool condition, const char *expression, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        std::abort();
    }
}

#define REQUIRE(expr) requireImpl(static_cast<bool>(expr), #expr, __LINE__)

// minimal uncompressed 2x2 32-bit BGRA BMP so stb_image decodes without external files
std::array<uint8_t, 70> makeTestBmp2x2()
{
    std::array<uint8_t, 70> data{};
    auto writeU16 = [&](size_t offset, uint16_t value) {
        data[offset + 0] = static_cast<uint8_t>(value & 0xffu);
        data[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xffu);
    };
    auto writeU32 = [&](size_t offset, uint32_t value) {
        data[offset + 0] = static_cast<uint8_t>(value & 0xffu);
        data[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xffu);
        data[offset + 2] = static_cast<uint8_t>((value >> 16) & 0xffu);
        data[offset + 3] = static_cast<uint8_t>((value >> 24) & 0xffu);
    };

    data[0] = 'B';
    data[1] = 'M';
    writeU32(2, static_cast<uint32_t>(data.size()));
    writeU32(10, 54);
    writeU32(14, 40);
    writeU32(18, 2);
    writeU32(22, 2);
    writeU16(26, 1);
    writeU16(28, 32);
    writeU32(34, 16);

    const uint8_t pixels[16] = {
        255,
        0,
        0,
        255, // blue
        0,
        255,
        0,
        255, // green
        0,
        0,
        255,
        255, // red
        255,
        255,
        255,
        255, // white
    };
    std::memcpy(data.data() + 54, pixels, sizeof(pixels));
    return data;
}

void testVulkanRenderer()
{
    REQUIRE(SDL_Init(SDL_INIT_VIDEO));

    SDL_Window *window = SDL_CreateWindow("kaira_gpu_test", 320, 240, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
    REQUIRE(window != nullptr);

    VulkanRenderer renderer;
    REQUIRE(renderer.init(window));

    if (!renderer.validationEnabled()) {
        const char *requireValidation = std::getenv("KAIRA_REQUIRE_VULKAN_VALIDATION");
        if (requireValidation != nullptr && requireValidation[0] == '1') {
            std::cerr << "FAIL: KAIRA_REQUIRE_VULKAN_VALIDATION=1 but VK_LAYER_KHRONOS_validation is not active\n";
            std::abort();
        }
        std::cerr << "note: VK_LAYER_KHRONOS_validation not active for this run\n";
    }

    RuntimeScene scene;
    ResourceManager resources;
    resources.setTextureBackend({
        .load =
            [&renderer](const std::string &path, kaira::shared::TextureFilter filter, TextureResource &outResource, std::string *outError) {
                VulkanTexture *tex = renderer.loadTexture(path, filter);
                if (!tex) {
                    if (outError) {
                        *outError = "failed to load texture";
                    }
                    return false;
                }
                outResource.backend = tex;
                outResource.width = tex->width;
                outResource.height = tex->height;
                return true;
            },
        .loadFromMemory =
            [&renderer](const uint8_t *bytes,
                        size_t size,
                        const std::string &sourceName,
                        kaira::shared::TextureFilter filter,
                        TextureResource &outResource,
                        std::string *outError) {
                VulkanTexture *tex = renderer.loadTextureFromMemory(bytes, size, sourceName, filter);
                if (!tex) {
                    if (outError) {
                        *outError = "failed to load texture from memory";
                    }
                    return false;
                }
                outResource.backend = tex;
                outResource.width = tex->width;
                outResource.height = tex->height;
                return true;
            },
        .destroy =
            [&renderer](TextureResource &resource) {
                if (auto *tex = static_cast<VulkanTexture *>(resource.backend)) {
                    renderer.destroyLoadedTexture(tex);
                    resource.backend = nullptr;
                }
            },
    });
    resources.setShaderBackend({
        .create =
            [&renderer](ShaderResource &resource, std::string *outError) {
                return renderer.createCustomSpritePipeline(resource, outError);
            },
        .destroy =
            [&renderer](ShaderResource &resource) {
                renderer.destroyCustomSpritePipeline(resource);
            },
    });

    renderer.setScene(&scene);
    renderer.setResourceManager(&resources);

    // empty scene frame + resize/swapchain recreation
    renderer.drawFrame();
    renderer.setSize(400, 300);
    renderer.onResize();
    renderer.drawFrame();

    // texture upload and sprite draw
    const auto bmp = makeTestBmp2x2();
    VulkanTexture *uploadedTex = renderer.loadTextureFromMemory(bmp.data(), bmp.size(), "gpu_test_2x2.bmp");
    REQUIRE(uploadedTex != nullptr);

    const entt::entity spriteEntity = scene.createEntity("test_sprite");
    auto &sprite = scene.registry().emplace<SpriteComponent>(spriteEntity);
    sprite.size = {64.0f, 64.0f};
    sprite.color = {0.9f, 0.5f, 0.2f, 1.0f};
    renderer.drawFrame();

    // custom sprite shader pipeline creation, draw, and teardown
    ShaderResource customShader;
    customShader.path = "test_sprite.frag.spv";
    customShader.code.assign(std::begin(shaders::kSpriteFragSpv), std::end(shaders::kSpriteFragSpv));
    std::string shaderError;
    REQUIRE(renderer.createCustomSpritePipeline(customShader, &shaderError));
    REQUIRE(customShader.backend != nullptr);
    renderer.drawFrame();
    renderer.destroyCustomSpritePipeline(customShader);
    REQUIRE(customShader.backend == nullptr);

    renderer.destroyLoadedTexture(uploadedTex);

    // 2D lighting pass in both Quality and Performance modes with a shadow caster
    const entt::entity lightEntity = scene.createEntity("point_light");
    auto &light = scene.registry().emplace<PointLight2DComponent>(lightEntity);
    light.radius = 8.0f;
    light.intensity = 1.5f;
    light.castShadows = true;

    const entt::entity occluderEntity = scene.createEntity("occluder");
    auto &occluder = scene.registry().emplace<LightOccluder2DComponent>(occluderEntity);
    occluder.size = {2.0f, 2.0f};

    scene.setLightingEnabled(true);
    scene.setLightingQuality(kaira::shared::LightingQuality::Quality);
    renderer.drawFrame();

    scene.setLightingQuality(kaira::shared::LightingQuality::Performance);
    renderer.drawFrame();

    // RmlUi Vulkan pass and deferred release flush
    UiContext ui;
    const VkExtent2D extent = renderer.swapchainExtent();
    REQUIRE(UiContextInternal::init(ui, renderer.uiContextInfo(), extent.width, extent.height));
    renderer.setUiRenderCallbacks(
        [&ui](VkCommandBuffer cmd, VkExtent2D frameExtent) {
            UiContextInternal::render(ui, cmd, frameExtent);
        },
        [&ui]() {
            UiContextInternal::flushDeferredReleases(ui);
        },
        [&ui](VkRenderPass renderPass) {
            return UiContextInternal::recreatePipeline(ui, renderPass);
        });

    const UiDocumentHandle doc = ui.loadDocumentFromMemory("<rml><body><div>gpu test</div></body></rml>");
    REQUIRE(doc.isValid());
    UiContextInternal::update(ui);
    renderer.drawFrame();

    renderer.setUiRenderCallbacks({}, {}, {});
    UiContextInternal::shutdown(ui);

    resources.clear();
    resources.setTextureBackend({});
    resources.setShaderBackend({});

    const uint32_t validationErrors = renderer.validationErrorCount();
    const uint32_t validationWarnings = renderer.validationWarningCount();
    renderer.shutdown();

    SDL_DestroyWindow(window);
    SDL_Quit();

    if (validationWarnings > 0) {
        std::cerr << "note: " << validationWarnings << " Vulkan validation warning(s) reported\n";
    }
    REQUIRE(validationErrors == 0);
}

} // namespace

int main()
{
    testVulkanRenderer();
    std::cout << "test_vulkan_renderer passed\n";
    return 0;
}
