// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "vulkan_texture.hpp"

#include "vulkan_buffer.hpp"

#include <SDL3/SDL.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace kaira::runtime
{

bool createImage(VkPhysicalDevice physicalDevice,
                 VkDevice device,
                 uint32_t width,
                 uint32_t height,
                 VkFormat format,
                 VkImageTiling tiling,
                 VkImageUsageFlags usage,
                 VkMemoryPropertyFlags properties,
                 VkImage &outImage,
                 VkDeviceMemory &outMemory)
{
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent.width = width;
    imageInfo.extent.height = height;
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.format = format;
    imageInfo.tiling = tiling;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = usage;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateImage(device, &imageInfo, nullptr, &outImage) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan image");
        return false;
    }

    VkMemoryRequirements memReqs{};
    vkGetImageMemoryRequirements(device, outImage, &memReqs);

    const uint32_t memoryType = findMemoryType(physicalDevice, memReqs.memoryTypeBits, properties);
    if (memoryType == UINT32_MAX) {
        SDL_Log("failed to find suitable memory type for image");
        vkDestroyImage(device, outImage, nullptr);
        outImage = VK_NULL_HANDLE;
        return false;
    }

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memReqs.size;
    allocInfo.memoryTypeIndex = memoryType;

    if (vkAllocateMemory(device, &allocInfo, nullptr, &outMemory) != VK_SUCCESS) {
        SDL_Log("failed to allocate Vulkan image memory");
        vkDestroyImage(device, outImage, nullptr);
        outImage = VK_NULL_HANDLE;
        return false;
    }

    if (vkBindImageMemory(device, outImage, outMemory, 0) != VK_SUCCESS) {
        SDL_Log("failed to bind Vulkan image memory");
        vkFreeMemory(device, outMemory, nullptr);
        vkDestroyImage(device, outImage, nullptr);
        outMemory = VK_NULL_HANDLE;
        outImage = VK_NULL_HANDLE;
        return false;
    }

    return true;
}

bool transitionImageLayout(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout)
{
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkPipelineStageFlags srcStage = 0;
    VkPipelineStageFlags dstStage = 0;

    if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    } else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    } else {
        SDL_Log("unsupported image layout transition");
        return false;
    }

    VkCommandBuffer cmd = beginSingleTimeCommands(device, commandPool);
    if (cmd == VK_NULL_HANDLE) {
        return false;
    }

    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    return endSingleTimeCommands(device, commandPool, queue, cmd);
}

bool copyBufferToImage(VkDevice device, VkCommandPool commandPool, VkQueue queue, VkBuffer buffer, VkImage image, uint32_t width, uint32_t height)
{
    VkCommandBuffer cmd = beginSingleTimeCommands(device, commandPool);
    if (cmd == VK_NULL_HANDLE) {
        return false;
    }

    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {width, height, 1};

    vkCmdCopyBufferToImage(cmd, buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    return endSingleTimeCommands(device, commandPool, queue, cmd);
}

bool createImageView(VkDevice device, VkImage image, VkFormat format, VkImageAspectFlags aspectFlags, VkImageView &outView)
{
    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = aspectFlags;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    if (vkCreateImageView(device, &viewInfo, nullptr, &outView) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan image view");
        return false;
    }

    return true;
}

bool createTextureSampler(VkDevice device, const TextureSamplerOptions &options, VkSampler &outSampler)
{
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = options.filter;
    samplerInfo.minFilter = options.filter;
    samplerInfo.addressModeU = options.addressMode;
    samplerInfo.addressModeV = options.addressMode;
    samplerInfo.addressModeW = options.addressMode;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.maxAnisotropy = 1.0f;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.mipLodBias = 0.0f;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = 0.0f;

    if (vkCreateSampler(device, &samplerInfo, nullptr, &outSampler) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan texture sampler");
        return false;
    }

    return true;
}

bool createTextureFromRgba(VkPhysicalDevice physicalDevice,
                           VkDevice device,
                           VkCommandPool commandPool,
                           VkQueue queue,
                           const uint8_t *pixels,
                           uint32_t width,
                           uint32_t height,
                           const TextureSamplerOptions &samplerOptions,
                           VulkanTexture &outTexture)
{
    if (pixels == nullptr || width == 0 || height == 0) {
        SDL_Log("invalid pixel data for createTextureFromRgba");
        return false;
    }

    const VkDeviceSize imageSize = static_cast<VkDeviceSize>(width) * height * 4;
    VulkanBuffer stagingBuffer{};
    if (!createBuffer(physicalDevice,
                      device,
                      imageSize,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      stagingBuffer,
                      false)) {
        return false;
    }

    if (!uploadBufferData(device, stagingBuffer, pixels, imageSize)) {
        destroyBuffer(device, stagingBuffer);
        return false;
    }

    const VkFormat format = samplerOptions.format;
    VulkanTexture tex{};
    tex.width = width;
    tex.height = height;

    auto cleanupFailure = [&]() {
        destroyBuffer(device, stagingBuffer);
        destroyTexture(device, tex);
        return false;
    };

    if (!createImage(physicalDevice,
                     device,
                     width,
                     height,
                     format,
                     VK_IMAGE_TILING_OPTIMAL,
                     VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                     tex.image,
                     tex.memory)) {
        return cleanupFailure();
    }

    if (!transitionImageLayout(device, commandPool, queue, tex.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)) {
        return cleanupFailure();
    }

    if (!copyBufferToImage(device, commandPool, queue, stagingBuffer.buffer, tex.image, width, height)) {
        return cleanupFailure();
    }

    if (!transitionImageLayout(device, commandPool, queue, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)) {
        return cleanupFailure();
    }

    destroyBuffer(device, stagingBuffer);

    if (!createImageView(device, tex.image, format, VK_IMAGE_ASPECT_COLOR_BIT, tex.imageView)) {
        destroyTexture(device, tex);
        return false;
    }

    if (!createTextureSampler(device, samplerOptions, tex.sampler)) {
        destroyTexture(device, tex);
        return false;
    }

    outTexture = tex;
    return true;
}

namespace
{

bool uploadDecodedPixels(VkPhysicalDevice physicalDevice,
                         VkDevice device,
                         VkCommandPool commandPool,
                         VkQueue queue,
                         stbi_uc *pixels,
                         int width,
                         int height,
                         const TextureSamplerOptions &samplerOptions,
                         VulkanTexture &outTexture)
{
    if (samplerOptions.premultiplyAlpha && width > 0 && height > 0) {
        const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
        for (size_t i = 0; i < pixelCount; ++i) {
            const uint32_t alpha = pixels[i * 4 + 3];
            pixels[i * 4 + 0] = static_cast<uint8_t>((static_cast<uint32_t>(pixels[i * 4 + 0]) * alpha + 127) / 255);
            pixels[i * 4 + 1] = static_cast<uint8_t>((static_cast<uint32_t>(pixels[i * 4 + 1]) * alpha + 127) / 255);
            pixels[i * 4 + 2] = static_cast<uint8_t>((static_cast<uint32_t>(pixels[i * 4 + 2]) * alpha + 127) / 255);
        }
    }

    const bool ok = createTextureFromRgba(physicalDevice,
                                          device,
                                          commandPool,
                                          queue,
                                          pixels,
                                          static_cast<uint32_t>(width),
                                          static_cast<uint32_t>(height),
                                          samplerOptions,
                                          outTexture);
    stbi_image_free(pixels);
    return ok;
}

} // namespace

bool createTextureFromFile(VkPhysicalDevice physicalDevice,
                           VkDevice device,
                           VkCommandPool commandPool,
                           VkQueue queue,
                           const std::string &path,
                           const TextureSamplerOptions &samplerOptions,
                           VulkanTexture &outTexture)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc *pixels = stbi_load(path.c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (pixels == nullptr) {
        SDL_Log("failed to load texture '%s': %s", path.c_str(), stbi_failure_reason());
        return false;
    }

    return uploadDecodedPixels(physicalDevice, device, commandPool, queue, pixels, width, height, samplerOptions, outTexture);
}

bool createTextureFromMemory(VkPhysicalDevice physicalDevice,
                             VkDevice device,
                             VkCommandPool commandPool,
                             VkQueue queue,
                             const uint8_t *data,
                             size_t size,
                             const std::string &sourceName,
                             const TextureSamplerOptions &samplerOptions,
                             VulkanTexture &outTexture)
{
    if (data == nullptr || size == 0) {
        SDL_Log("failed to load texture '%s': buffer is empty", sourceName.c_str());
        return false;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc *pixels = stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &channels, STBI_rgb_alpha);
    if (pixels == nullptr) {
        SDL_Log("failed to load texture '%s' from memory: %s", sourceName.c_str(), stbi_failure_reason());
        return false;
    }

    return uploadDecodedPixels(physicalDevice, device, commandPool, queue, pixels, width, height, samplerOptions, outTexture);
}

void destroyTexture(VkDevice device, VulkanTexture &texture)
{
    if (texture.sampler != VK_NULL_HANDLE) {
        vkDestroySampler(device, texture.sampler, nullptr);
    }
    if (texture.imageView != VK_NULL_HANDLE) {
        vkDestroyImageView(device, texture.imageView, nullptr);
    }
    if (texture.image != VK_NULL_HANDLE) {
        vkDestroyImage(device, texture.image, nullptr);
    }
    if (texture.memory != VK_NULL_HANDLE) {
        vkFreeMemory(device, texture.memory, nullptr);
    }
    texture = {};
}

} // namespace kaira::runtime
