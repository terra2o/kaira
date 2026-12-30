// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "sprite_batch.hpp"

#include <SDL3/SDL_log.h>

#include <cmath>
#include <cstring>

namespace kaira::runtime
{

bool SpriteBatch::init(VkPhysicalDevice physicalDevice, VkDevice device, VkCommandPool commandPool, VkQueue queue)
{
    const VkDeviceSize vertexBytes = static_cast<VkDeviceSize>(kMaxVertices) * sizeof(SpriteVertex);
    if (!createVertexBuffer(physicalDevice, device, vertexBytes, true, m_vertexBuffer)) {
        return false;
    }

    std::vector<uint32_t> indices(kMaxIndices);
    for (uint32_t i = 0; i < kMaxQuads; ++i) {
        const uint32_t baseVertex = i * 4;
        const uint32_t baseIndex = i * 6;
        indices[baseIndex + 0] = baseVertex + 0;
        indices[baseIndex + 1] = baseVertex + 1;
        indices[baseIndex + 2] = baseVertex + 2;
        indices[baseIndex + 3] = baseVertex + 2;
        indices[baseIndex + 4] = baseVertex + 3;
        indices[baseIndex + 5] = baseVertex + 0;
    }

    const VkDeviceSize indexBytes = static_cast<VkDeviceSize>(kMaxIndices) * sizeof(uint32_t);
    VulkanBuffer staging{};
    if (!createBuffer(physicalDevice,
                      device,
                      indexBytes,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      staging,
                      false)) {
        destroyBuffer(device, m_vertexBuffer);
        return false;
    }

    if (!uploadBufferData(device, staging, indices.data(), indexBytes)) {
        destroyBuffer(device, staging);
        destroyBuffer(device, m_vertexBuffer);
        return false;
    }

    if (!createIndexBuffer(physicalDevice, device, indexBytes, false, m_indexBuffer)) {
        destroyBuffer(device, staging);
        destroyBuffer(device, m_vertexBuffer);
        return false;
    }

    const bool copied = copyBuffer(device, commandPool, queue, staging.buffer, m_indexBuffer.buffer, indexBytes);
    destroyBuffer(device, staging);
    if (!copied) {
        shutdown(device);
        return false;
    }

    m_vertices.reserve(kMaxVertices);
    m_drawCalls.reserve(64);
    return true;
}

void SpriteBatch::shutdown(VkDevice device)
{
    destroyBuffer(device, m_indexBuffer);
    destroyBuffer(device, m_vertexBuffer);
    m_vertices.clear();
    m_drawCalls.clear();
    m_flushedVertexCount = 0;
    m_flushedDrawCallCount = 0;
    m_defaultTextureSet = VK_NULL_HANDLE;
    m_defaultPipeline = VK_NULL_HANDLE;
    m_quadCount = 0;
    m_warnedOverflow = false;
}

void SpriteBatch::begin(VkDescriptorSet defaultTextureSet, VkPipeline defaultPipeline)
{
    m_defaultTextureSet = defaultTextureSet;
    m_defaultPipeline = defaultPipeline;
    m_vertices.clear();
    m_drawCalls.clear();
    m_flushedVertexCount = 0;
    m_flushedDrawCallCount = 0;
    m_quadCount = 0;
    m_warnedOverflow = false;
}

bool SpriteBatch::drawQuad(const SpriteQuadParams &params)
{
    const shared::Vec2 half = params.size * 0.5f;
    const float c = std::cos(params.rotation);
    const float s = std::sin(params.rotation);

    auto rotateOffset = [c, s](float x, float y) {
        return shared::Vec2{x * c - y * s, x * s + y * c};
    };

    const SpriteVertex vertices[4] = {
        {params.position + rotateOffset(-half.x, -half.y), {params.uvMin.x, params.uvMin.y}, params.color},
        {params.position + rotateOffset(half.x, -half.y), {params.uvMax.x, params.uvMin.y}, params.color},
        {params.position + rotateOffset(half.x, half.y), {params.uvMax.x, params.uvMax.y}, params.color},
        {params.position + rotateOffset(-half.x, half.y), {params.uvMin.x, params.uvMax.y}, params.color},
    };
    return drawQuadVertices(vertices, params.textureSet);
}

bool SpriteBatch::drawQuadVertices(const SpriteVertex (&vertices)[4],
                                   VkDescriptorSet textureSet,
                                   VkPipeline pipeline,
                                   const SpriteMaterialPushConstants *materialConstants)
{
    if (m_quadCount >= kMaxQuads) {
        if (!m_warnedOverflow) {
            SDL_Log("sprite batch overflow: exceeded %u quads in a single frame", kMaxQuads);
            m_warnedOverflow = true;
        }
        return false;
    }

    const VkDescriptorSet resolvedSet = (textureSet != VK_NULL_HANDLE) ? textureSet : m_defaultTextureSet;
    const VkPipeline resolvedPipeline = (pipeline != VK_NULL_HANDLE) ? pipeline : m_defaultPipeline;
    const bool hasCustomMaterial = (materialConstants != nullptr);
    const SpriteMaterialPushConstants resolvedConstants = hasCustomMaterial ? *materialConstants : SpriteMaterialPushConstants{};
    const uint32_t firstIndex = m_quadCount * 6;

    m_vertices.insert(m_vertices.end(), vertices, vertices + 4);

    if (!m_drawCalls.empty()) {
        BatchDrawCall &last = m_drawCalls.back();
        const bool sameState = last.textureSet == resolvedSet && last.pipeline == resolvedPipeline && last.hasCustomMaterial == hasCustomMaterial
            && (!hasCustomMaterial || last.materialConstants == resolvedConstants);
        if (sameState) {
            last.indexCount += 6;
            ++m_quadCount;
            return true;
        }
    }

    m_drawCalls.push_back(BatchDrawCall{resolvedSet, resolvedPipeline, hasCustomMaterial, resolvedConstants, firstIndex, 6});
    ++m_quadCount;
    return true;
}

void SpriteBatch::flush(VkDevice device, VkCommandBuffer commandBuffer, VkPipelineLayout pipelineLayout)
{
    if (m_flushedVertexCount >= m_vertices.size() || m_flushedDrawCallCount >= m_drawCalls.size()) {
        return;
    }

    // append into the shared vertex buffer so earlier flushes in the same frame stay valid
    const VkDeviceSize byteOffset = static_cast<VkDeviceSize>(m_flushedVertexCount) * sizeof(SpriteVertex);
    const VkDeviceSize uploadSize = static_cast<VkDeviceSize>(m_vertices.size() - m_flushedVertexCount) * sizeof(SpriteVertex);
    if (!uploadBufferData(device, m_vertexBuffer, m_vertices.data() + m_flushedVertexCount, uploadSize, byteOffset)) {
        return;
    }

    const VkBuffer vertexBuffers[] = {m_vertexBuffer.buffer};
    const VkDeviceSize offsets[] = {0};
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, vertexBuffers, offsets);
    vkCmdBindIndexBuffer(commandBuffer, m_indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);

    VkPipeline boundPipeline = m_defaultPipeline;
    VkDescriptorSet boundSet = VK_NULL_HANDLE;
    bool hasBoundMaterial = false;
    SpriteMaterialPushConstants boundMaterial{};
    for (std::size_t i = m_flushedDrawCallCount; i < m_drawCalls.size(); ++i) {
        const auto &call = m_drawCalls[i];
        if (call.pipeline != VK_NULL_HANDLE && call.pipeline != boundPipeline) {
            vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, call.pipeline);
            boundPipeline = call.pipeline;
        }
        if (call.textureSet != boundSet && call.textureSet != VK_NULL_HANDLE) {
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &call.textureSet, 0, nullptr);
            boundSet = call.textureSet;
        }
        if (call.hasCustomMaterial && (!hasBoundMaterial || !(call.materialConstants == boundMaterial))) {
            vkCmdPushConstants(commandBuffer,
                               pipelineLayout,
                               VK_SHADER_STAGE_FRAGMENT_BIT,
                               sizeof(SpritePushConstants),
                               sizeof(SpriteMaterialPushConstants),
                               &call.materialConstants);
            boundMaterial = call.materialConstants;
            hasBoundMaterial = true;
        }
        vkCmdDrawIndexed(commandBuffer, call.indexCount, 1, call.firstIndex, 0, 0);
    }

    m_flushedVertexCount = m_vertices.size();
    m_flushedDrawCallCount = m_drawCalls.size();
}

uint32_t SpriteBatch::quadCount() const
{
    return m_quadCount;
}

uint32_t SpriteBatch::drawCallCount() const
{
    return static_cast<uint32_t>(m_drawCalls.size());
}

} // namespace kaira::runtime
