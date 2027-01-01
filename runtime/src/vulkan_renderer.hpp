// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/engine.hpp"
#include "kaira/runtime/runtime_scene.hpp"
#include "kaira/shared/camera2d.hpp"
#include "rmlui_vulkan_backend.hpp"
#include "sprite_batch.hpp"
#include "vulkan_buffer.hpp"
#include "vulkan_texture.hpp"

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

struct SDL_Window;

namespace kaira::runtime
{

class VulkanRenderer
{
public:
    bool init(SDL_Window *window);
    bool init(const NativeWindowHandle &handle);
    void drawFrame();
    void onResize();
    void setSize(uint32_t width, uint32_t height);
    void setElapsedTime(float seconds);
    void setCamera(const shared::Camera2D &camera);
    void setUseSceneCamera(bool enabled);
    [[nodiscard]] bool useSceneCamera() const;
    void setScene(const RuntimeScene *scene);
    void setResourceManager(ResourceManager *resources);
    void clearOverlays();
    void addOverlayLine(shared::Vec2 start, shared::Vec2 end, float thickness, shared::Vec4 color);
    void addOverlayQuad(shared::Vec2 center, shared::Vec2 size, float rotation, shared::Vec4 color);
    void addOverlayTriangle(shared::Vec2 p0, shared::Vec2 p1, shared::Vec2 p2, shared::Vec4 color);
    [[nodiscard]] shared::Camera2D resolveActiveCamera() const;
    VulkanTexture *loadTexture(const std::string &path, shared::TextureFilter filter = shared::TextureFilter::Linear);
    VulkanTexture *
    loadTextureFromMemory(const uint8_t *data, size_t size, const std::string &sourceName, shared::TextureFilter filter = shared::TextureFilter::Linear);
    void destroyLoadedTexture(VulkanTexture *texture);
    bool createCustomSpritePipeline(ShaderResource &resource, std::string *outError = nullptr);
    void destroyCustomSpritePipeline(ShaderResource &resource);
    [[nodiscard]] shared::Camera2D &camera();
    [[nodiscard]] const shared::Camera2D &camera() const;
    [[nodiscard]] RmlVulkanContextInfo uiContextInfo() const;
    [[nodiscard]] VkExtent2D swapchainExtent() const;
    [[nodiscard]] bool validationEnabled() const;
    [[nodiscard]] uint32_t validationErrorCount() const;
    [[nodiscard]] uint32_t validationWarningCount() const;
    void setUiRenderCallbacks(std::function<void(VkCommandBuffer, VkExtent2D)> onRender,
                              std::function<void()> onFlushReleases,
                              std::function<bool(VkRenderPass)> onRecreatePipeline);
    void shutdown();

private:
    bool initInternal();
    bool createInstance();
    bool setupDebugMessenger();
    bool createSurface();
    bool pickPhysicalDevice();
    bool createLogicalDevice();
    bool createSwapchain();
    bool createSwapchainImageViews();
    void destroySwapchain();
    bool recreateSwapchain();
    bool createRenderPass();
    bool createDescriptorSetLayout();
    bool createDescriptorPool();
    bool allocateTextureDescriptorSet(VulkanTexture &texture);
    bool createDefaultTexture();
    bool createGraphicsPipeline();
    bool createSpritePipelineFromModules(VkShaderModule vertModule, VkShaderModule fragModule, VkPipeline &outPipeline, bool additive = false);
    bool createPipelineLayout();
    bool createLightmapCompositePipeline();
    bool ensureLightmapResources();
    bool createLightmapResources(shared::LightingQuality quality, VkExtent2D extent);
    void destroyLightmapResources();
    void destroyLightmapPipelines();
    bool createLightmapRenderPass();
    bool createLightmapPipelines();
    void recordLightmapPass(const shared::Mat4 &viewProj);
    void rebuildCustomSpritePipelines();
    bool createFramebuffers();
    bool createCommandPoolAndBuffer();
    bool createSyncObjects();
    bool createRenderFinishedSemaphores();
    void destroyRenderFinishedSemaphores();
    void recordFrameCommands(uint32_t imageIndex);
    void submitSceneSprites(bool deferAdditiveParticles);
    void submitDeferredAdditiveParticles();
    void submitOverlays();
    void submitAndPresent(uint32_t imageIndex);
    VkShaderModule createShaderModule(const uint32_t *code, size_t sizeInBytes);

    static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                        VkDebugUtilsMessageTypeFlagsEXT type,
                                                        const VkDebugUtilsMessengerCallbackDataEXT *data,
                                                        void *userData);

    SDL_Window *m_window = nullptr;
    NativeWindowHandle m_nativeHandle{};
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_debugMessenger = VK_NULL_HANDLE;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkPhysicalDevice m_physicalDevice = VK_NULL_HANDLE;
    VkDevice m_device = VK_NULL_HANDLE;

    uint32_t m_graphicsFamily = UINT32_MAX;
    uint32_t m_presentFamily = UINT32_MAX;
    VkQueue m_graphicsQueue = VK_NULL_HANDLE;
    VkQueue m_presentQueue = VK_NULL_HANDLE;

    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    VkFormat m_swapchainFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D m_swapchainExtent{};
    std::vector<VkImage> m_swapchainImages;
    std::vector<VkImageView> m_swapchainImageViews;
    std::vector<VkFramebuffer> m_framebuffers;

    VkRenderPass m_renderPass = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_descriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_graphicsPipeline = VK_NULL_HANDLE;
    VkPipeline m_additiveGraphicsPipeline = VK_NULL_HANDLE;

    VkPipelineLayout m_lightmapCompositeLayout = VK_NULL_HANDLE;
    VkPipeline m_lightmapCompositePipeline = VK_NULL_HANDLE;
    VkPipelineLayout m_lightPipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_lightPipeline = VK_NULL_HANDLE;
    VkPipeline m_lightStenciledPipeline = VK_NULL_HANDLE;
    VkPipeline m_shadowVolumePipeline = VK_NULL_HANDLE;
    VkRenderPass m_lightmapRenderPass = VK_NULL_HANDLE;
    VkFramebuffer m_lightmapFramebuffer = VK_NULL_HANDLE;
    VkImage m_lightmapImage = VK_NULL_HANDLE;
    VkDeviceMemory m_lightmapMemory = VK_NULL_HANDLE;
    VkImageView m_lightmapImageView = VK_NULL_HANDLE;
    VkSampler m_lightmapSampler = VK_NULL_HANDLE;
    VkDescriptorSet m_lightmapDescriptorSet = VK_NULL_HANDLE;
    VkImage m_stencilImage = VK_NULL_HANDLE;
    VkDeviceMemory m_stencilMemory = VK_NULL_HANDLE;
    VkImageView m_stencilImageView = VK_NULL_HANDLE;
    VkFormat m_lightmapFormat = VK_FORMAT_UNDEFINED;
    VkFormat m_stencilFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D m_lightmapExtent{};
    shared::LightingQuality m_lightmapQuality = shared::LightingQuality::Quality;
    bool m_lightmapInitFailed = false;
    VkExtent2D m_failedLightmapExtent{};
    shared::LightingQuality m_failedLightmapQuality = shared::LightingQuality::Quality;
    VulkanBuffer m_lightVertexBuffer{};
    VulkanBuffer m_shadowVertexBuffer{};

    VkCommandPool m_commandPool = VK_NULL_HANDLE;
    VkCommandBuffer m_commandBuffer = VK_NULL_HANDLE;

    VulkanTexture m_whiteTexture{};
    SpriteBatch m_spriteBatch{};

    VkSemaphore m_imageAvailable = VK_NULL_HANDLE;
    std::vector<VkSemaphore> m_renderFinishedSemaphores;
    VkFence m_inFlight = VK_NULL_HANDLE;

    bool m_validationEnabled = false;
    uint32_t m_validationErrorCount = 0;
    uint32_t m_validationWarningCount = 0;
    bool m_needsResize = false;
    float m_elapsedTime = 0.0f;
    shared::Camera2D m_camera{};
    bool m_useSceneCamera = true;
    const RuntimeScene *m_scene = nullptr;
    ResourceManager *m_resources = nullptr;

    struct VulkanSpritePipeline {
        VkPipeline pipeline = VK_NULL_HANDLE;
        std::vector<uint32_t> fragCode;
    };

    std::vector<VulkanSpritePipeline *> m_customPipelines;
    std::unordered_set<std::string> m_failedShaderPaths;
    bool m_warnedMaterialParamOverflow = false;

    struct OverlayLine {
        shared::Vec2 start{0.0f, 0.0f};
        shared::Vec2 end{0.0f, 0.0f};
        float thickness = 1.0f;
        shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    };

    struct OverlayQuad {
        shared::Vec2 center{0.0f, 0.0f};
        shared::Vec2 size{1.0f, 1.0f};
        float rotation = 0.0f;
        shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    };

    struct OverlayTriangle {
        shared::Vec2 p0{0.0f, 0.0f};
        shared::Vec2 p1{0.0f, 0.0f};
        shared::Vec2 p2{0.0f, 0.0f};
        shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    };

    std::vector<OverlayLine> m_overlayLines;
    std::vector<OverlayQuad> m_overlayQuads;
    std::vector<OverlayTriangle> m_overlayTriangles;

    struct DeferredParticleDraw {
        shared::Mat3 world{1.0f};
        VkDescriptorSet textureSet = VK_NULL_HANDLE;
        const ParticleEmitter2DComponent *emitter = nullptr;
    };
    std::vector<DeferredParticleDraw> m_deferredAdditiveParticles;

    std::function<void(VkCommandBuffer, VkExtent2D)> m_onUiRender;
    std::function<void()> m_onUiFlushReleases;
    std::function<bool(VkRenderPass)> m_onUiRecreatePipeline;
};

} // namespace kaira::runtime
