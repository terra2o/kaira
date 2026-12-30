// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/math.hpp"

#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>

namespace kaira::runtime
{

struct VulkanBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void *mapped = nullptr;
};

struct SpriteVertex {
    shared::Vec2 pos;
    shared::Vec2 uv;
    shared::Vec4 color;

    static VkVertexInputBindingDescription bindingDescription();
    static std::array<VkVertexInputAttributeDescription, 3> attributeDescriptions();
};

struct SpritePushConstants {
    shared::Mat4 viewProj;
};

struct SpriteMaterialPushConstants {
    float time = 0.0f;
    float pad0 = 0.0f;
    float pad1 = 0.0f;
    float pad2 = 0.0f;
    shared::Vec4 params[3]{};

    bool operator==(const SpriteMaterialPushConstants &other) const = default;
};

static_assert(sizeof(SpritePushConstants) == 64, "vertex push constants must be 64 bytes");
static_assert(sizeof(SpriteMaterialPushConstants) == 64, "fragment push constants must be 64 bytes");
static_assert(sizeof(SpritePushConstants) + sizeof(SpriteMaterialPushConstants) <= 128, "push constants must fit in Vulkan guaranteed 128-byte limit");

uint32_t findMemoryType(VkPhysicalDevice physicalDevice, uint32_t typeFilter, VkMemoryPropertyFlags properties);

bool createBuffer(VkPhysicalDevice physicalDevice,
                  VkDevice device,
                  VkDeviceSize size,
                  VkBufferUsageFlags usage,
                  VkMemoryPropertyFlags properties,
                  VulkanBuffer &outBuffer,
                  bool persistentMap = false);

void destroyBuffer(VkDevice device, VulkanBuffer &buffer);

bool uploadBufferData(VkDevice device, VulkanBuffer &buffer, const void *data, VkDeviceSize size, VkDeviceSize offset = 0);

VkCommandBuffer beginSingleTimeCommands(VkDevice device, VkCommandPool commandPool);
bool endSingleTimeCommands(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkCommandBuffer cmd);

bool copyBuffer(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size);

// dynamic buffers are persistently mapped host-visible coherent; static ones use device-local memory
bool createVertexBuffer(VkPhysicalDevice physicalDevice, VkDevice device, VkDeviceSize size, bool dynamic, VulkanBuffer &outBuffer);

bool createIndexBuffer(VkPhysicalDevice physicalDevice, VkDevice device, VkDeviceSize size, bool dynamic, VulkanBuffer &outBuffer);

bool createUniformBuffer(VkPhysicalDevice physicalDevice, VkDevice device, VkDeviceSize size, VulkanBuffer &outBuffer);

} // namespace kaira::runtime
