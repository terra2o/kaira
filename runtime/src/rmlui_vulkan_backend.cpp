// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "rmlui_vulkan_backend.hpp"

#include "rmlui_frag.hpp"
#include "rmlui_input.hpp"
#include "rmlui_theme_icons.hpp"
#include "rmlui_vert.hpp"

#include <SDL3/SDL_log.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cstddef>
#include <cstring>

namespace kaira::runtime
{

namespace
{

constexpr uint32_t kMaxUiTextures = 256;

shared::Mat4 toGlmMat4(const Rml::Matrix4f &m)
{
    shared::Mat4 out{};
    // RmlUi uses column-major matrices by default (RMLUI_MATRIX_ROW_MAJOR=OFF)
    std::memcpy(&out[0][0], m.data(), sizeof(float) * 16);
    return out;
}

} // namespace

bool RmlVulkanRenderInterface::init(const RmlVulkanContextInfo &info)
{
    if (info.device == VK_NULL_HANDLE || info.physicalDevice == VK_NULL_HANDLE || info.renderPass == VK_NULL_HANDLE
        || info.descriptorSetLayout == VK_NULL_HANDLE) {
        return false;
    }

    m_ctx = info;
    if (!createDescriptorPool()) {
        shutdown();
        return false;
    }
    if (!createPipelineLayout()) {
        shutdown();
        return false;
    }
    if (!createPipeline(m_ctx.renderPass)) {
        shutdown();
        return false;
    }
    return true;
}

bool RmlVulkanRenderInterface::recreatePipeline(VkRenderPass renderPass)
{
    if (m_ctx.device == VK_NULL_HANDLE || renderPass == VK_NULL_HANDLE) {
        return false;
    }

    if (m_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_ctx.device, m_pipeline, nullptr);
        m_pipeline = VK_NULL_HANDLE;
    }
    m_ctx.renderPass = renderPass;
    return createPipeline(renderPass);
}

void RmlVulkanRenderInterface::shutdown()
{
    if (m_ctx.device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_ctx.device);

        for (auto &[handle, geometry] : m_geometries) {
            destroyGeometryNow(geometry);
        }
        m_geometries.clear();

        for (auto &geometry : m_pendingGeometryReleases) {
            destroyGeometryNow(geometry);
        }
        m_pendingGeometryReleases.clear();

        for (auto &[handle, texture] : m_textures) {
            destroyTextureNow(texture);
        }
        m_textures.clear();

        for (auto &texture : m_pendingTextureReleases) {
            destroyTextureNow(texture);
        }
        m_pendingTextureReleases.clear();

        if (m_pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_ctx.device, m_pipeline, nullptr);
            m_pipeline = VK_NULL_HANDLE;
        }
        if (m_pipelineLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(m_ctx.device, m_pipelineLayout, nullptr);
            m_pipelineLayout = VK_NULL_HANDLE;
        }
        if (m_descriptorPool != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(m_ctx.device, m_descriptorPool, nullptr);
            m_descriptorPool = VK_NULL_HANDLE;
        }
    }

    m_ctx = {};
    m_commandBuffer = VK_NULL_HANDLE;
    m_pipelineBound = false;
    m_scissorEnabled = false;
    m_hasTransform = false;
}

bool RmlVulkanRenderInterface::createDescriptorPool()
{
    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = kMaxUiTextures;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    poolInfo.maxSets = kMaxUiTextures;

    if (vkCreateDescriptorPool(m_ctx.device, &poolInfo, nullptr, &m_descriptorPool) != VK_SUCCESS) {
        SDL_Log("[rmlui] failed to create Vulkan UI descriptor pool");
        return false;
    }
    return true;
}

bool RmlVulkanRenderInterface::createPipelineLayout()
{
    VkPushConstantRange pushConstant{};
    pushConstant.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushConstant.offset = 0;
    pushConstant.size = sizeof(UiPushConstants);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &m_ctx.descriptorSetLayout;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushConstant;

    if (vkCreatePipelineLayout(m_ctx.device, &layoutInfo, nullptr, &m_pipelineLayout) != VK_SUCCESS) {
        SDL_Log("[rmlui] failed to create Vulkan UI pipeline layout");
        return false;
    }
    return true;
}

VkShaderModule RmlVulkanRenderInterface::createShaderModule(const uint32_t *code, size_t sizeInBytes)
{
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = sizeInBytes;
    createInfo.pCode = code;

    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(m_ctx.device, &createInfo, nullptr, &module) != VK_SUCCESS) {
        SDL_Log("[rmlui] failed to create Vulkan UI shader module");
        return VK_NULL_HANDLE;
    }
    return module;
}

bool RmlVulkanRenderInterface::createPipeline(VkRenderPass renderPass)
{
    VkShaderModule vertModule = createShaderModule(shaders::kRmlUiVertSpv.data(), shaders::kRmlUiVertSpv.size() * sizeof(uint32_t));
    VkShaderModule fragModule = createShaderModule(shaders::kRmlUiFragSpv.data(), shaders::kRmlUiFragSpv.size() * sizeof(uint32_t));
    if (vertModule == VK_NULL_HANDLE || fragModule == VK_NULL_HANDLE) {
        if (vertModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_ctx.device, vertModule, nullptr);
        }
        if (fragModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_ctx.device, fragModule, nullptr);
        }
        return false;
    }

    VkPipelineShaderStageCreateInfo vertStage{};
    vertStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    vertStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
    vertStage.module = vertModule;
    vertStage.pName = "main";

    VkPipelineShaderStageCreateInfo fragStage{};
    fragStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    fragStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    fragStage.module = fragModule;
    fragStage.pName = "main";

    VkPipelineShaderStageCreateInfo shaderStages[] = {vertStage, fragStage};

    VkVertexInputBindingDescription bindingDesc{};
    bindingDesc.binding = 0;
    bindingDesc.stride = sizeof(Rml::Vertex);
    bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    std::array<VkVertexInputAttributeDescription, 3> attrDescs{};
    attrDescs[0].binding = 0;
    attrDescs[0].location = 0;
    attrDescs[0].format = VK_FORMAT_R32G32_SFLOAT;
    attrDescs[0].offset = offsetof(Rml::Vertex, position);

    attrDescs[1].binding = 0;
    attrDescs[1].location = 1;
    attrDescs[1].format = VK_FORMAT_R8G8B8A8_UNORM;
    attrDescs[1].offset = offsetof(Rml::Vertex, colour);

    attrDescs[2].binding = 0;
    attrDescs[2].location = 2;
    attrDescs[2].format = VK_FORMAT_R32G32_SFLOAT;
    attrDescs[2].offset = offsetof(Rml::Vertex, tex_coord);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &bindingDesc;
    vertexInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrDescs.size());
    vertexInput.pVertexAttributeDescriptions = attrDescs.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.depthClampEnable = VK_FALSE;
    rasterizer.rasterizerDiscardEnable = VK_FALSE;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.lineWidth = 1.0f;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.depthBiasEnable = VK_FALSE;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.sampleShadingEnable = VK_FALSE;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // RmlUi outputs premultiplied alpha vertices and textures
    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    colorBlendAttachment.blendEnable = VK_TRUE;
    colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &colorBlendAttachment;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = shaderStages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = m_pipelineLayout;
    pipelineInfo.renderPass = renderPass;
    pipelineInfo.subpass = 0;

    const VkResult result = vkCreateGraphicsPipelines(m_ctx.device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_pipeline);

    vkDestroyShaderModule(m_ctx.device, fragModule, nullptr);
    vkDestroyShaderModule(m_ctx.device, vertModule, nullptr);

    if (result != VK_SUCCESS) {
        SDL_Log("[rmlui] failed to create Vulkan UI graphics pipeline (VkResult=%d)", static_cast<int>(result));
        return false;
    }
    return true;
}

bool RmlVulkanRenderInterface::allocateTextureDescriptorSet(VulkanTexture &texture)
{
    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_descriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_ctx.descriptorSetLayout;

    if (vkAllocateDescriptorSets(m_ctx.device, &allocInfo, &texture.descriptorSet) != VK_SUCCESS) {
        SDL_Log("[rmlui] failed to allocate UI texture descriptor set");
        return false;
    }

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = texture.imageView;
    imageInfo.sampler = texture.sampler;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = texture.descriptorSet;
    write.dstBinding = 0;
    write.dstArrayElement = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;

    vkUpdateDescriptorSets(m_ctx.device, 1, &write, 0, nullptr);
    return true;
}

void RmlVulkanRenderInterface::destroyGeometryNow(CompiledGeometry &geometry)
{
    destroyBuffer(m_ctx.device, geometry.indexBuffer);
    destroyBuffer(m_ctx.device, geometry.vertexBuffer);
    geometry.indexCount = 0;
}

void RmlVulkanRenderInterface::destroyTextureNow(VulkanTexture &texture)
{
    if (texture.descriptorSet != VK_NULL_HANDLE && m_descriptorPool != VK_NULL_HANDLE) {
        vkFreeDescriptorSets(m_ctx.device, m_descriptorPool, 1, &texture.descriptorSet);
        texture.descriptorSet = VK_NULL_HANDLE;
    }
    destroyTexture(m_ctx.device, texture);
}

void RmlVulkanRenderInterface::flushDeferredReleases()
{
    if (m_ctx.device == VK_NULL_HANDLE) {
        return;
    }

    for (auto &geometry : m_pendingGeometryReleases) {
        destroyGeometryNow(geometry);
    }
    m_pendingGeometryReleases.clear();

    for (auto &texture : m_pendingTextureReleases) {
        destroyTextureNow(texture);
    }
    m_pendingTextureReleases.clear();
}

void RmlVulkanRenderInterface::beginFrame(VkCommandBuffer commandBuffer, VkExtent2D extent)
{
    m_commandBuffer = commandBuffer;
    m_extent = extent;
    m_pipelineBound = false;
    m_scissorEnabled = false;
    m_hasTransform = false;
    m_transform = shared::Mat4(1.0f);

    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    // map pixel coordinates [0..width, 0..height] with top-left origin directly to Vulkan NDC (y=-1 top, y=+1 bottom)
    m_projection = glm::ortho(0.0f, width, 0.0f, height, -1.0f, 1.0f);
}

void RmlVulkanRenderInterface::endFrame()
{
    m_commandBuffer = VK_NULL_HANDLE;
    m_pipelineBound = false;
}

void RmlVulkanRenderInterface::applyCurrentScissor()
{
    if (m_commandBuffer == VK_NULL_HANDLE) {
        return;
    }

    VkRect2D scissor{};
    if (!m_scissorEnabled) {
        scissor.offset = {0, 0};
        scissor.extent = m_extent;
    } else {
        const ClampedScissorRect clamped = clampUiScissorRect(m_scissorRegion.Left(),
                                                              m_scissorRegion.Top(),
                                                              m_scissorRegion.Width(),
                                                              m_scissorRegion.Height(),
                                                              m_extent.width,
                                                              m_extent.height);
        scissor.offset = {clamped.x, clamped.y};
        scissor.extent = {clamped.width, clamped.height};
    }
    vkCmdSetScissor(m_commandBuffer, 0, 1, &scissor);
}

Rml::CompiledGeometryHandle RmlVulkanRenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
{
    if (m_ctx.device == VK_NULL_HANDLE || vertices.empty() || indices.empty()) {
        return 0;
    }

    const VkDeviceSize vertexBytes = static_cast<VkDeviceSize>(vertices.size() * sizeof(Rml::Vertex));
    const VkDeviceSize indexBytes = static_cast<VkDeviceSize>(indices.size() * sizeof(int));

    CompiledGeometry geometry{};
    if (!createVertexBuffer(m_ctx.physicalDevice, m_ctx.device, vertexBytes, true, geometry.vertexBuffer)) {
        return 0;
    }
    if (!uploadBufferData(m_ctx.device, geometry.vertexBuffer, vertices.data(), vertexBytes)) {
        destroyGeometryNow(geometry);
        return 0;
    }

    if (!createIndexBuffer(m_ctx.physicalDevice, m_ctx.device, indexBytes, true, geometry.indexBuffer)) {
        destroyGeometryNow(geometry);
        return 0;
    }
    if (!uploadBufferData(m_ctx.device, geometry.indexBuffer, indices.data(), indexBytes)) {
        destroyGeometryNow(geometry);
        return 0;
    }

    geometry.indexCount = static_cast<uint32_t>(indices.size());
    const Rml::CompiledGeometryHandle handle = m_nextGeometryHandle++;
    m_geometries.emplace(handle, geometry);
    return handle;
}

void RmlVulkanRenderInterface::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture)
{
    if (m_commandBuffer == VK_NULL_HANDLE || m_pipeline == VK_NULL_HANDLE || m_extent.width == 0 || m_extent.height == 0) {
        return;
    }

    const auto it = m_geometries.find(handle);
    if (it == m_geometries.end() || it->second.indexCount == 0) {
        return;
    }

    if (!m_pipelineBound) {
        vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);

        VkViewport viewport{};
        viewport.x = 0.0f;
        viewport.y = 0.0f;
        viewport.width = static_cast<float>(m_extent.width);
        viewport.height = static_cast<float>(m_extent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(m_commandBuffer, 0, 1, &viewport);
        applyCurrentScissor();
        m_pipelineBound = true;
    }

    VkDescriptorSet textureSet = m_ctx.whiteTextureSet;
    if (texture != 0) {
        const auto texIt = m_textures.find(texture);
        if (texIt != m_textures.end() && texIt->second.descriptorSet != VK_NULL_HANDLE) {
            textureSet = texIt->second.descriptorSet;
        }
    }

    UiPushConstants pc{};
    pc.transform = m_hasTransform ? (m_projection * m_transform) : m_projection;
    pc.translate = shared::Vec2(translation.x, translation.y);

    vkCmdPushConstants(m_commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
    vkCmdBindDescriptorSets(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &textureSet, 0, nullptr);

    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(m_commandBuffer, 0, 1, &it->second.vertexBuffer.buffer, &offset);
    vkCmdBindIndexBuffer(m_commandBuffer, it->second.indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(m_commandBuffer, it->second.indexCount, 1, 0, 0, 0);
}

void RmlVulkanRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle handle)
{
    const auto it = m_geometries.find(handle);
    if (it == m_geometries.end()) {
        return;
    }
    m_pendingGeometryReleases.push_back(it->second);
    m_geometries.erase(it);
}

Rml::TextureHandle RmlVulkanRenderInterface::LoadTexture(Rml::Vector2i &textureDimensions, const Rml::String &source)
{
    if (m_ctx.device == VK_NULL_HANDLE) {
        return 0;
    }

    BuiltinUiIcon builtinIcon;
    if (generateBuiltinUiIcon(source, builtinIcon)) {
        VulkanTexture texture{};
        TextureSamplerOptions options{};
        options.filter = VK_FILTER_LINEAR;
        options.addressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        options.format = VK_FORMAT_R8G8B8A8_UNORM;
        options.premultiplyAlpha = false;

        if (!createTextureFromRgba(m_ctx.physicalDevice,
                                   m_ctx.device,
                                   m_ctx.commandPool,
                                   m_ctx.graphicsQueue,
                                   builtinIcon.rgbaPremultiplied.data(),
                                   builtinIcon.width,
                                   builtinIcon.height,
                                   options,
                                   texture)) {
            return 0;
        }
        if (!allocateTextureDescriptorSet(texture)) {
            destroyTexture(m_ctx.device, texture);
            return 0;
        }

        textureDimensions = Rml::Vector2i(static_cast<int>(texture.width), static_cast<int>(texture.height));
        const Rml::TextureHandle handle = m_nextTextureHandle++;
        m_textures.emplace(handle, texture);
        return handle;
    }

    VulkanTexture texture{};
    TextureSamplerOptions options{};
    options.filter = VK_FILTER_LINEAR;
    options.addressMode = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    options.format = VK_FORMAT_R8G8B8A8_UNORM;
    options.premultiplyAlpha = true;

    if (!createTextureFromFile(m_ctx.physicalDevice, m_ctx.device, m_ctx.commandPool, m_ctx.graphicsQueue, source, options, texture)) {
        return 0;
    }
    if (!allocateTextureDescriptorSet(texture)) {
        destroyTexture(m_ctx.device, texture);
        return 0;
    }

    textureDimensions = Rml::Vector2i(static_cast<int>(texture.width), static_cast<int>(texture.height));
    const Rml::TextureHandle handle = m_nextTextureHandle++;
    m_textures.emplace(handle, texture);
    return handle;
}

Rml::TextureHandle RmlVulkanRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions)
{
    if (m_ctx.device == VK_NULL_HANDLE || source.empty() || sourceDimensions.x <= 0 || sourceDimensions.y <= 0) {
        return 0;
    }

    VulkanTexture texture{};
    TextureSamplerOptions options{};
    options.filter = VK_FILTER_LINEAR;
    options.addressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    options.format = VK_FORMAT_R8G8B8A8_UNORM;
    options.premultiplyAlpha = false;

    if (!createTextureFromRgba(m_ctx.physicalDevice,
                               m_ctx.device,
                               m_ctx.commandPool,
                               m_ctx.graphicsQueue,
                               source.data(),
                               static_cast<uint32_t>(sourceDimensions.x),
                               static_cast<uint32_t>(sourceDimensions.y),
                               options,
                               texture)) {
        return 0;
    }
    if (!allocateTextureDescriptorSet(texture)) {
        destroyTexture(m_ctx.device, texture);
        return 0;
    }

    const Rml::TextureHandle handle = m_nextTextureHandle++;
    m_textures.emplace(handle, texture);
    return handle;
}

void RmlVulkanRenderInterface::ReleaseTexture(Rml::TextureHandle texture)
{
    const auto it = m_textures.find(texture);
    if (it == m_textures.end()) {
        return;
    }
    m_pendingTextureReleases.push_back(it->second);
    m_textures.erase(it);
}

void RmlVulkanRenderInterface::EnableScissorRegion(bool enable)
{
    m_scissorEnabled = enable;
    applyCurrentScissor();
}

void RmlVulkanRenderInterface::SetScissorRegion(Rml::Rectanglei region)
{
    m_scissorRegion = region;
    if (m_scissorEnabled) {
        applyCurrentScissor();
    }
}

void RmlVulkanRenderInterface::SetTransform(const Rml::Matrix4f *transform)
{
    if (transform == nullptr) {
        m_hasTransform = false;
        m_transform = shared::Mat4(1.0f);
        return;
    }
    m_hasTransform = true;
    m_transform = toGlmMat4(*transform);
}

} // namespace kaira::runtime
