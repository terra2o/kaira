// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/math.hpp"
#include "vulkan_buffer.hpp"
#include "vulkan_texture.hpp"

#include <RmlUi/Core/RenderInterface.h>
#include <vulkan/vulkan.h>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace kaira::runtime
{

/// read-only Vulkan handles borrowed from `VulkanRenderer` by the RmlUi backend
struct RmlVulkanContextInfo {
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet whiteTextureSet = VK_NULL_HANDLE;
};

/// Vulkan implementation of `Rml::RenderInterface` rendering UI inside the main render pass
class RmlVulkanRenderInterface final : public Rml::RenderInterface
{
public:
    bool init(const RmlVulkanContextInfo &info);
    bool recreatePipeline(VkRenderPass renderPass);
    void shutdown();

    void beginFrame(VkCommandBuffer commandBuffer, VkExtent2D extent);
    void endFrame();
    void flushDeferredReleases();

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

    Rml::TextureHandle LoadTexture(Rml::Vector2i &textureDimensions, const Rml::String &source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;

    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f *transform) override;

private:
    struct CompiledGeometry {
        VulkanBuffer vertexBuffer{};
        VulkanBuffer indexBuffer{};
        uint32_t indexCount = 0;
    };

    struct UiPushConstants {
        shared::Mat4 transform;
        shared::Vec2 translate;
    };

    bool createDescriptorPool();
    bool createPipelineLayout();
    bool createPipeline(VkRenderPass renderPass);
    bool allocateTextureDescriptorSet(VulkanTexture &texture);
    void destroyGeometryNow(CompiledGeometry &geometry);
    void destroyTextureNow(VulkanTexture &texture);
    void applyCurrentScissor();
    VkShaderModule createShaderModule(const uint32_t *code, size_t sizeInBytes);

    RmlVulkanContextInfo m_ctx{};
    VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
    VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;

    VkCommandBuffer m_commandBuffer = VK_NULL_HANDLE;
    VkExtent2D m_extent{};
    shared::Mat4 m_projection{1.0f};
    shared::Mat4 m_transform{1.0f};
    bool m_hasTransform = false;
    bool m_scissorEnabled = false;
    Rml::Rectanglei m_scissorRegion{};
    bool m_pipelineBound = false;

    uint64_t m_nextGeometryHandle = 1;
    uint64_t m_nextTextureHandle = 1;
    std::unordered_map<Rml::CompiledGeometryHandle, CompiledGeometry> m_geometries;
    std::unordered_map<Rml::TextureHandle, VulkanTexture> m_textures;
    std::vector<CompiledGeometry> m_pendingGeometryReleases;
    std::vector<VulkanTexture> m_pendingTextureReleases;
};

} // namespace kaira::runtime
