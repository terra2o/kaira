// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "vulkan_buffer.hpp"

#include <SDL3/SDL.h>

#include <cstddef>
#include <cstring>

namespace kaira::runtime
{

VkVertexInputBindingDescription SpriteVertex::bindingDescription()
{
    VkVertexInputBindingDescription desc{};
    desc.binding = 0;
    desc.stride = sizeof(SpriteVertex);
    desc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    return desc;
}

std::array<VkVertexInputAttributeDescription, 3> SpriteVertex::attributeDescriptions()
{
    std::array<VkVertexInputAttributeDescription, 3> attrs{};

    attrs[0].binding = 0;
    attrs[0].location = 0;
    attrs[0].format = VK_FORMAT_R32G32_SFLOAT;
    attrs[0].offset = offsetof(SpriteVertex, pos);

    attrs[1].binding = 0;
    attrs[1].location = 1;
    attrs[1].format = VK_FORMAT_R32G32_SFLOAT;
    attrs[1].offset = offsetof(SpriteVertex, uv);

    attrs[2].binding = 0;
    attrs[2].location = 2;
    attrs[2].format = VK_FORMAT_R32G32B32A32_SFLOAT;
    attrs[2].offset = offsetof(SpriteVertex, color);

    return attrs;
}

uint32_t findMemoryType(VkPhysicalDevice physicalDevice,
                        uint32_t typeFilter,
                        VkMemoryPropertyFlags properties)
{
    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memProps);

    for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }

    return UINT32_MAX;
}

bool createBuffer(VkPhysicalDevice physicalDevice,
                  VkDevice device,
                  VkDeviceSize size,
                  VkBufferUsageFlags usage,
                  VkMemoryPropertyFlags properties,
                  VulkanBuffer &outBuffer,
                  bool persistentMap)
{
    if (size == 0) {
        SDL_Log("cannot create zero-sized Vulkan buffer");
        return false;
    }

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateBuffer(device, &bufferInfo, nullptr, &outBuffer.buffer) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan buffer");
        return false;
    }

    VkMemoryRequirements memReqs{};
    vkGetBufferMemoryRequirements(device, outBuffer.buffer, &memReqs);

    const uint32_t memoryType = findMemoryType(physicalDevice, memReqs.memoryTypeBits, properties);
    if (memoryType == UINT32_MAX) {
        SDL_Log("failed to find suitable Vulkan memory type for buffer");
        vkDestroyBuffer(device, outBuffer.buffer, nullptr);
        outBuffer = {};
        return false;
    }

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memReqs.size;
    allocInfo.memoryTypeIndex = memoryType;

    if (vkAllocateMemory(device, &allocInfo, nullptr, &outBuffer.memory) != VK_SUCCESS) {
        SDL_Log("failed to allocate Vulkan buffer memory");
        vkDestroyBuffer(device, outBuffer.buffer, nullptr);
        outBuffer = {};
        return false;
    }

    if (vkBindBufferMemory(device, outBuffer.buffer, outBuffer.memory, 0) != VK_SUCCESS) {
        SDL_Log("failed to bind Vulkan buffer memory");
        vkFreeMemory(device, outBuffer.memory, nullptr);
        vkDestroyBuffer(device, outBuffer.buffer, nullptr);
        outBuffer = {};
        return false;
    }

    outBuffer.size = size;
    outBuffer.mapped = nullptr;

    if (persistentMap) {
        if (vkMapMemory(device, outBuffer.memory, 0, size, 0, &outBuffer.mapped) != VK_SUCCESS) {
            SDL_Log("failed to persistently map Vulkan buffer memory");
            vkFreeMemory(device, outBuffer.memory, nullptr);
            vkDestroyBuffer(device, outBuffer.buffer, nullptr);
            outBuffer = {};
            return false;
        }
    }

    return true;
}

void destroyBuffer(VkDevice device, VulkanBuffer &buffer)
{
    if (buffer.mapped != nullptr && buffer.memory != VK_NULL_HANDLE) {
        vkUnmapMemory(device, buffer.memory);
    }
    if (buffer.buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(device, buffer.buffer, nullptr);
    }
    if (buffer.memory != VK_NULL_HANDLE) {
        vkFreeMemory(device, buffer.memory, nullptr);
    }
    buffer = {};
}

bool uploadBufferData(VkDevice device,
                      VulkanBuffer &buffer,
                      const void *data,
                      VkDeviceSize size,
                      VkDeviceSize offset)
{
    if (data == nullptr || buffer.memory == VK_NULL_HANDLE || offset + size > buffer.size) {
        SDL_Log("invalid arguments to uploadBufferData");
        return false;
    }

    if (buffer.mapped != nullptr) {
        auto *dst = static_cast<std::byte *>(buffer.mapped) + offset;
        std::memcpy(dst, data, static_cast<size_t>(size));
        return true;
    }

    void *mapped = nullptr;
    if (vkMapMemory(device, buffer.memory, offset, size, 0, &mapped) != VK_SUCCESS) {
        SDL_Log("failed to map Vulkan buffer memory for upload");
        return false;
    }

    std::memcpy(mapped, data, static_cast<size_t>(size));
    vkUnmapMemory(device, buffer.memory);
    return true;
}

VkCommandBuffer beginSingleTimeCommands(VkDevice device, VkCommandPool commandPool)
{
    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = commandPool;
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(device, &allocInfo, &cmd) != VK_SUCCESS) {
        SDL_Log("failed to allocate transient command buffer");
        return VK_NULL_HANDLE;
    }

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    vkBeginCommandBuffer(cmd, &beginInfo);
    return cmd;
}

bool endSingleTimeCommands(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkCommandBuffer cmd)
{
    vkEndCommandBuffer(cmd);

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &cmd;

    const VkResult result = vkQueueSubmit(queue, 1, &submitInfo, VK_NULL_HANDLE);
    if (result == VK_SUCCESS) {
        vkQueueWaitIdle(queue);
    } else {
        SDL_Log("failed to submit transient command buffer");
    }

    vkFreeCommandBuffers(device, commandPool, 1, &cmd);
    return result == VK_SUCCESS;
}

bool copyBuffer(VkDevice device,
                VkCommandPool commandPool,
                VkQueue queue,
                VkBuffer srcBuffer,
                VkBuffer dstBuffer,
                VkDeviceSize size)
{
    VkCommandBuffer cmd = beginSingleTimeCommands(device, commandPool);
    if (cmd == VK_NULL_HANDLE) {
        return false;
    }

    VkBufferCopy region{};
    region.srcOffset = 0;
    region.dstOffset = 0;
    region.size = size;
    vkCmdCopyBuffer(cmd, srcBuffer, dstBuffer, 1, &region);

    return endSingleTimeCommands(device, commandPool, queue, cmd);
}

bool createVertexBuffer(VkPhysicalDevice physicalDevice,
                        VkDevice device,
                        VkDeviceSize size,
                        bool dynamic,
                        VulkanBuffer &outBuffer)
{
    if (dynamic) {
        return createBuffer(physicalDevice,
                            device,
                            size,
                            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                            outBuffer,
                            true);
    }

    return createBuffer(physicalDevice,
                        device,
                        size,
                        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                        outBuffer,
                        false);
}

bool createIndexBuffer(VkPhysicalDevice physicalDevice,
                       VkDevice device,
                       VkDeviceSize size,
                       bool dynamic,
                       VulkanBuffer &outBuffer)
{
    if (dynamic) {
        return createBuffer(physicalDevice,
                            device,
                            size,
                            VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                            outBuffer,
                            true);
    }

    return createBuffer(physicalDevice,
                        device,
                        size,
                        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                        outBuffer,
                        false);
}

bool createUniformBuffer(VkPhysicalDevice physicalDevice,
                         VkDevice device,
                         VkDeviceSize size,
                         VulkanBuffer &outBuffer)
{
    return createBuffer(physicalDevice,
                        device,
                        size,
                        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                        outBuffer,
                        true);
}

} // namespace kaira::runtime
