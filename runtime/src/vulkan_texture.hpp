// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>

namespace kaira::runtime
{

struct VulkanTexture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView imageView = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct TextureSamplerOptions {
    VkFilter filter = VK_FILTER_LINEAR;
    VkSamplerAddressMode addressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;
    bool premultiplyAlpha = false;
};

bool createImage(VkPhysicalDevice physicalDevice,
                 VkDevice device,
                 uint32_t width,
                 uint32_t height,
                 VkFormat format,
                 VkImageTiling tiling,
                 VkImageUsageFlags usage,
                 VkMemoryPropertyFlags properties,
                 VkImage &outImage,
                 VkDeviceMemory &outMemory);

bool transitionImageLayout(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout);

bool copyBufferToImage(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkBuffer buffer, VkImage image, uint32_t width, uint32_t height);

bool createImageView(VkDevice device, VkImage image, VkFormat format, VkImageAspectFlags aspectFlags, VkImageView &outView);

bool createTextureSampler(VkDevice device, const TextureSamplerOptions &options, VkSampler &outSampler);

bool createTextureFromRgba(VkPhysicalDevice physicalDevice,
                           VkDevice device,
                           VkCommandPool commandPool,
                           VkQueue queue,
                           const uint8_t *pixels,
                           uint32_t width,
                           uint32_t height,
                           const TextureSamplerOptions &samplerOptions,
                           VulkanTexture &outTexture);

bool createTextureFromFile(VkPhysicalDevice physicalDevice,
                           VkDevice device,
                           VkCommandPool commandPool,
                           VkQueue queue,
                           const std::string &path,
                           const TextureSamplerOptions &samplerOptions,
                           VulkanTexture &outTexture);

bool createTextureFromMemory(VkPhysicalDevice physicalDevice,
                             VkDevice device,
                             VkCommandPool commandPool,
                             VkQueue queue,
                             const uint8_t *data,
                             size_t size,
                             const std::string &sourceName,
                             const TextureSamplerOptions &samplerOptions,
                             VulkanTexture &outTexture);

void destroyTexture(VkDevice device, VulkanTexture &texture);

} // namespace kaira::runtime
