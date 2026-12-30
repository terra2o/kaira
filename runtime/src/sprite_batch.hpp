// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/math.hpp"
#include "vulkan_buffer.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace kaira::runtime
{

struct SpriteQuadParams {
    shared::Vec2 position{0.0f, 0.0f};
    shared::Vec2 size{1.0f, 1.0f};
    float rotation = 0.0f;
    shared::Vec2 uvMin{0.0f, 0.0f};
    shared::Vec2 uvMax{1.0f, 1.0f};
    shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    VkDescriptorSet textureSet = VK_NULL_HANDLE;
};

class SpriteBatch
{
public:
    static constexpr uint32_t kMaxQuads = 4096;
    static constexpr uint32_t kMaxVertices = kMaxQuads * 4;
    static constexpr uint32_t kMaxIndices = kMaxQuads * 6;

    bool init(VkPhysicalDevice physicalDevice, VkDevice device, VkCommandPool commandPool, VkQueue queue);
    void shutdown(VkDevice device);

    void begin(VkDescriptorSet defaultTextureSet, VkPipeline defaultPipeline = VK_NULL_HANDLE);
    bool drawQuad(const SpriteQuadParams &params);
    bool drawQuadVertices(const SpriteVertex (&vertices)[4],
                          VkDescriptorSet textureSet,
                          VkPipeline pipeline = VK_NULL_HANDLE,
                          const SpriteMaterialPushConstants *materialConstants = nullptr);
    void flush(VkDevice device, VkCommandBuffer commandBuffer, VkPipelineLayout pipelineLayout);

    [[nodiscard]] uint32_t quadCount() const;
    [[nodiscard]] uint32_t drawCallCount() const;

private:
    struct BatchDrawCall {
        VkDescriptorSet textureSet = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        bool hasCustomMaterial = false;
        SpriteMaterialPushConstants materialConstants{};
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
    };

    VulkanBuffer m_vertexBuffer{};
    VulkanBuffer m_indexBuffer{};
    VkDescriptorSet m_defaultTextureSet = VK_NULL_HANDLE;
    VkPipeline m_defaultPipeline = VK_NULL_HANDLE;
    std::vector<SpriteVertex> m_vertices;
    std::vector<BatchDrawCall> m_drawCalls;
    std::size_t m_flushedVertexCount = 0;
    std::size_t m_flushedDrawCallCount = 0;
    uint32_t m_quadCount = 0;
    bool m_warnedOverflow = false;
};

} // namespace kaira::runtime
