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

uint32_t findMemoryType(VkPhysicalDevice physicalDevice,
                        uint32_t typeFilter,
                        VkMemoryPropertyFlags properties);

bool createBuffer(VkPhysicalDevice physicalDevice,
                  VkDevice device,
                  VkDeviceSize size,
                  VkBufferUsageFlags usage,
                  VkMemoryPropertyFlags properties,
                  VulkanBuffer &outBuffer,
                  bool persistentMap = false);

void destroyBuffer(VkDevice device, VulkanBuffer &buffer);

bool uploadBufferData(VkDevice device,
                      VulkanBuffer &buffer,
                      const void *data,
                      VkDeviceSize size,
                      VkDeviceSize offset = 0);

VkCommandBuffer beginSingleTimeCommands(VkDevice device, VkCommandPool commandPool);
bool endSingleTimeCommands(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkCommandBuffer cmd);

bool copyBuffer(VkDevice device,
                VkCommandPool commandPool,
                VkQueue queue,
                VkBuffer srcBuffer,
                VkBuffer dstBuffer,
                VkDeviceSize size);

// dynamic buffers are persistently mapped host-visible coherent; static ones use device-local memory
bool createVertexBuffer(VkPhysicalDevice physicalDevice,
                        VkDevice device,
                        VkDeviceSize size,
                        bool dynamic,
                        VulkanBuffer &outBuffer);

bool createIndexBuffer(VkPhysicalDevice physicalDevice,
                       VkDevice device,
                       VkDeviceSize size,
                       bool dynamic,
                       VulkanBuffer &outBuffer);

bool createUniformBuffer(VkPhysicalDevice physicalDevice,
                         VkDevice device,
                         VkDeviceSize size,
                         VulkanBuffer &outBuffer);

} // namespace kaira::runtime
