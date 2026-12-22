// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "vulkan_renderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#if defined(__linux__)
#define VK_USE_PLATFORM_WAYLAND_KHR
#define VK_USE_PLATFORM_XCB_KHR
#include <xcb/xcb.h>
#include <vulkan/vulkan_wayland.h>
#include <vulkan/vulkan_xcb.h>
#elif defined(_WIN32)
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan_win32.h>
#elif defined(__APPLE__)
#define VK_USE_PLATFORM_METAL_EXT
#include <vulkan/vulkan_metal.h>
#endif

#include <algorithm>
#include <cstring>
#include <limits>
#include <set>

namespace kaira::runtime
{

namespace
{

constexpr const char *kValidationLayer = "VK_LAYER_KHRONOS_validation";

bool isValidationLayerAvailable()
{
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());

    for (const auto &layer : layers) {
        if (std::strcmp(layer.layerName, kValidationLayer) == 0) {
            return true;
        }
    }
    return false;
}

bool deviceSupportsSwapchain(VkPhysicalDevice device)
{
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());

    for (const auto &ext : extensions) {
        if (std::strcmp(ext.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
            return true;
        }
    }
    return false;
}

void recordImageBarrier(VkCommandBuffer cmd,
                        VkImage image,
                        VkImageLayout oldLayout,
                        VkImageLayout newLayout,
                        VkAccessFlags srcAccess,
                        VkAccessFlags dstAccess,
                        VkPipelineStageFlags srcStage,
                        VkPipelineStageFlags dstStage)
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
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;

    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

} // namespace

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanRenderer::debugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*type*/,
    const VkDebugUtilsMessengerCallbackDataEXT *data,
    void * /*userData*/)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        SDL_Log("[vulkan] %s", data->pMessage);
    }
    return VK_FALSE;
}

bool VulkanRenderer::init(SDL_Window *window)
{
    m_window = window;
    m_nativeHandle = {};

    if (!createInstance()) {
        return false;
    }
    if (!setupDebugMessenger()) {
        return false;
    }
    if (!createSurface()) {
        return false;
    }
    if (!pickPhysicalDevice()) {
        return false;
    }
    if (!createLogicalDevice()) {
        return false;
    }
    if (!createSwapchain()) {
        return false;
    }
    if (!createCommandPoolAndBuffer()) {
        return false;
    }
    if (!createSyncObjects()) {
        return false;
    }

    return true;
}

bool VulkanRenderer::init(const NativeWindowHandle &handle)
{
    m_window = nullptr;
    m_nativeHandle = handle;
    m_width = handle.width;
    m_height = handle.height;

    if (!createInstance()) {
        return false;
    }
    if (!setupDebugMessenger()) {
        return false;
    }
    if (!createSurface()) {
        return false;
    }
    if (!pickPhysicalDevice()) {
        return false;
    }
    if (!createLogicalDevice()) {
        return false;
    }
    if (!createSwapchain()) {
        return false;
    }
    if (!createCommandPoolAndBuffer()) {
        return false;
    }
    if (!createSyncObjects()) {
        return false;
    }

    return true;
}

bool VulkanRenderer::createInstance()
{
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Kaira";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "Kaira";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_2;

    std::vector<const char *> extensions;
    if (m_window) {
        uint32_t sdlExtCount = 0;
        const char *const *sdlExts = SDL_Vulkan_GetInstanceExtensions(&sdlExtCount);
        if (!sdlExts) {
            SDL_Log("failed to query SDL3 Vulkan instance extensions: %s", SDL_GetError());
            return false;
        }
        extensions.assign(sdlExts, sdlExts + sdlExtCount);
    } else {
        extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
        switch (m_nativeHandle.system) {
        case NativeWindowSystem::Wayland:
#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
            extensions.push_back(VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME);
#endif
            break;
        case NativeWindowSystem::X11:
#if defined(VK_USE_PLATFORM_XCB_KHR)
            extensions.push_back(VK_KHR_XCB_SURFACE_EXTENSION_NAME);
#endif
            break;
        case NativeWindowSystem::Win32:
#if defined(VK_USE_PLATFORM_WIN32_KHR)
            extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
#endif
            break;
        case NativeWindowSystem::Metal:
#if defined(VK_USE_PLATFORM_METAL_EXT)
            extensions.push_back(VK_EXT_METAL_SURFACE_EXTENSION_NAME);
#endif
            break;
        case NativeWindowSystem::None:
            return false;
        }
    }

    std::vector<const char *> layers;

#ifndef NDEBUG
    if (isValidationLayerAvailable()) {
        m_validationEnabled = true;
        layers.push_back(kValidationLayer);
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    } else {
        SDL_Log("vulkan validation layer %s not available, continuing without it", kValidationLayer);
    }
#endif

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();
    createInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
    createInfo.ppEnabledLayerNames = layers.data();

    const VkResult result = vkCreateInstance(&createInfo, nullptr, &m_instance);
    if (result != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan instance (VkResult=%d)", static_cast<int>(result));
        return false;
    }

    return true;
}

bool VulkanRenderer::setupDebugMessenger()
{
    if (!m_validationEnabled) {
        return true;
    }

    auto createFn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(m_instance, "vkCreateDebugUtilsMessengerEXT"));
    if (!createFn) {
        return true;
    }

    VkDebugUtilsMessengerCreateInfoEXT createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    createInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT
        | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    createInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
        | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
        | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    createInfo.pfnUserCallback = debugCallback;

    if (createFn(m_instance, &createInfo, nullptr, &m_debugMessenger) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan debug messenger");
        return false;
    }

    return true;
}

bool VulkanRenderer::createSurface()
{
    if (m_window) {
        if (!SDL_Vulkan_CreateSurface(m_window, m_instance, nullptr, &m_surface)) {
            SDL_Log("failed to create SDL3 Vulkan surface: %s", SDL_GetError());
            return false;
        }
        return true;
    }

    switch (m_nativeHandle.system) {
    case NativeWindowSystem::Wayland: {
#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
        VkWaylandSurfaceCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
        info.display = static_cast<wl_display *>(m_nativeHandle.display);
        info.surface = static_cast<wl_surface *>(m_nativeHandle.surface);
        return vkCreateWaylandSurfaceKHR(m_instance, &info, nullptr, &m_surface) == VK_SUCCESS;
#else
        return false;
#endif
    }
    case NativeWindowSystem::X11: {
#if defined(VK_USE_PLATFORM_XCB_KHR)
        VkXcbSurfaceCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR;
        info.connection = static_cast<xcb_connection_t *>(m_nativeHandle.display);
        info.window = static_cast<xcb_window_t>(m_nativeHandle.window);
        return vkCreateXcbSurfaceKHR(m_instance, &info, nullptr, &m_surface) == VK_SUCCESS;
#else
        return false;
#endif
    }
    case NativeWindowSystem::Win32: {
#if defined(VK_USE_PLATFORM_WIN32_KHR)
        VkWin32SurfaceCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        info.hinstance = static_cast<HINSTANCE>(m_nativeHandle.display);
        info.hwnd = reinterpret_cast<HWND>(m_nativeHandle.window);
        return vkCreateWin32SurfaceKHR(m_instance, &info, nullptr, &m_surface) == VK_SUCCESS;
#else
        return false;
#endif
    }
    case NativeWindowSystem::Metal: {
#if defined(VK_USE_PLATFORM_METAL_EXT)
        VkMetalSurfaceCreateInfoEXT info{};
        info.sType = VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT;
        info.pLayer = static_cast<const CAMetalLayer *>(m_nativeHandle.surface);
        return vkCreateMetalSurfaceEXT(m_instance, &info, nullptr, &m_surface) == VK_SUCCESS;
#else
        return false;
#endif
    }
    case NativeWindowSystem::None:
        return false;
    }

    return false;
}

bool VulkanRenderer::pickPhysicalDevice()
{
    uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(m_instance, &deviceCount, nullptr);
    if (deviceCount == 0) {
        SDL_Log("no Vulkan physical devices found");
        return false;
    }

    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(m_instance, &deviceCount, devices.data());

    for (const auto device : devices) {
        if (!deviceSupportsSwapchain(device)) {
            continue;
        }

        uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queueCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(queueCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queueCount, queues.data());

        uint32_t graphics = UINT32_MAX;
        uint32_t present = UINT32_MAX;
        for (uint32_t i = 0; i < queueCount; ++i) {
            if (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                graphics = i;
            }
            VkBool32 supported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_surface, &supported);
            if (supported) {
                present = i;
            }
            if (graphics != UINT32_MAX && present != UINT32_MAX) {
                break;
            }
        }

        if (graphics != UINT32_MAX && present != UINT32_MAX) {
            m_physicalDevice = device;
            m_graphicsFamily = graphics;
            m_presentFamily = present;
            return true;
        }
    }

    SDL_Log("failed to find a suitable Vulkan GPU");
    return false;
}

bool VulkanRenderer::createLogicalDevice()
{
    const std::set<uint32_t> uniqueFamilies = {m_graphicsFamily, m_presentFamily};
    std::vector<VkDeviceQueueCreateInfo> queueInfos;
    const float priority = 1.0f;

    for (const uint32_t family : uniqueFamilies) {
        VkDeviceQueueCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        info.queueFamilyIndex = family;
        info.queueCount = 1;
        info.pQueuePriorities = &priority;
        queueInfos.push_back(info);
    }

    const char *deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = static_cast<uint32_t>(queueInfos.size());
    createInfo.pQueueCreateInfos = queueInfos.data();
    createInfo.enabledExtensionCount = 1;
    createInfo.ppEnabledExtensionNames = deviceExtensions;

    const VkResult result = vkCreateDevice(m_physicalDevice, &createInfo, nullptr, &m_device);
    if (result != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan logical device (VkResult=%d)", static_cast<int>(result));
        return false;
    }

    vkGetDeviceQueue(m_device, m_graphicsFamily, 0, &m_graphicsQueue);
    vkGetDeviceQueue(m_device, m_presentFamily, 0, &m_presentQueue);
    return true;
}

bool VulkanRenderer::createSwapchain()
{
    VkSurfaceCapabilitiesKHR caps{};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physicalDevice, m_surface, &caps);

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physicalDevice, m_surface, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(m_physicalDevice, m_surface, &formatCount, formats.data());

    VkSurfaceFormatKHR chosenFormat = formats[0];
    for (const auto &fmt : formats) {
        if (fmt.format == VK_FORMAT_B8G8R8A8_SRGB
            && fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosenFormat = fmt;
            break;
        }
    }

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == std::numeric_limits<uint32_t>::max()) {
        int w = static_cast<int>(m_width);
        int h = static_cast<int>(m_height);
        if (m_window) {
            SDL_GetWindowSizeInPixels(m_window, &w, &h);
        }
        extent.width = std::clamp(static_cast<uint32_t>(w), caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(static_cast<uint32_t>(h), caps.minImageExtent.height, caps.maxImageExtent.height);
    }

    if (extent.width == 0 || extent.height == 0) {
        return false;
    }

    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) {
        imageCount = caps.maxImageCount;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = m_surface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = chosenFormat.format;
    createInfo.imageColorSpace = chosenFormat.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    // TRANSFER_DST is needed for vkCmdClearColorImage
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    const uint32_t families[] = {m_graphicsFamily, m_presentFamily};
    if (m_graphicsFamily != m_presentFamily) {
        createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        createInfo.queueFamilyIndexCount = 2;
        createInfo.pQueueFamilyIndices = families;
    } else {
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }

    createInfo.preTransform = caps.currentTransform;
    createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    createInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    createInfo.clipped = VK_TRUE;

    const VkResult result = vkCreateSwapchainKHR(m_device, &createInfo, nullptr, &m_swapchain);
    if (result != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan swapchain (VkResult=%d)", static_cast<int>(result));
        return false;
    }

    m_swapchainFormat = chosenFormat.format;
    m_swapchainExtent = extent;

    uint32_t actualCount = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &actualCount, nullptr);
    m_swapchainImages.resize(actualCount);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &actualCount, m_swapchainImages.data());

    return true;
}

void VulkanRenderer::destroySwapchain()
{
    m_swapchainImages.clear();
    if (m_swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
        m_swapchain = VK_NULL_HANDLE;
    }
}

bool VulkanRenderer::recreateSwapchain()
{
    int w = static_cast<int>(m_width);
    int h = static_cast<int>(m_height);
    if (m_window) {
        SDL_GetWindowSizeInPixels(m_window, &w, &h);
    }
    if (w == 0 || h == 0) {
        return false;
    }

    vkDeviceWaitIdle(m_device);
    destroySwapchain();
    return createSwapchain();
}

bool VulkanRenderer::createCommandPoolAndBuffer()
{
    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = m_graphicsFamily;

    if (vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_commandPool) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan command pool");
        return false;
    }

    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = m_commandPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;

    if (vkAllocateCommandBuffers(m_device, &allocInfo, &m_commandBuffer) != VK_SUCCESS) {
        SDL_Log("failed to allocate Vulkan command buffer");
        return false;
    }

    return true;
}

bool VulkanRenderer::createSyncObjects()
{
    VkSemaphoreCreateInfo semInfo{};
    semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    if (vkCreateSemaphore(m_device, &semInfo, nullptr, &m_imageAvailable) != VK_SUCCESS
        || vkCreateSemaphore(m_device, &semInfo, nullptr, &m_renderFinished) != VK_SUCCESS
        || vkCreateFence(m_device, &fenceInfo, nullptr, &m_inFlight) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan sync objects");
        return false;
    }

    return true;
}

void VulkanRenderer::onResize()
{
    m_needsResize = true;
}

void VulkanRenderer::setSize(uint32_t width, uint32_t height)
{
    m_width = width;
    m_height = height;
    m_needsResize = true;
}

void VulkanRenderer::drawFrame()
{
    if (m_device == VK_NULL_HANDLE || m_swapchain == VK_NULL_HANDLE) {
        return;
    }

    if (m_needsResize) {
        m_needsResize = false;
        if (!recreateSwapchain()) {
            return;
        }
    }

    vkWaitForFences(m_device, 1, &m_inFlight, VK_TRUE, UINT64_MAX);

    uint32_t imageIndex = 0;
    const VkResult acquireResult = vkAcquireNextImageKHR(
        m_device, m_swapchain, UINT64_MAX, m_imageAvailable, VK_NULL_HANDLE, &imageIndex);

    if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR) {
        recreateSwapchain();
        return;
    }
    if (acquireResult != VK_SUCCESS && acquireResult != VK_SUBOPTIMAL_KHR) {
        return;
    }

    vkResetFences(m_device, 1, &m_inFlight);
    vkResetCommandBuffer(m_commandBuffer, 0);

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(m_commandBuffer, &beginInfo);

    const VkImage image = m_swapchainImages[imageIndex];

    recordImageBarrier(m_commandBuffer,
                       image,
                       VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       0,
                       VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkClearColorValue clearColor{};
    clearColor.float32[0] = 0.11f;
    clearColor.float32[1] = 0.16f;
    clearColor.float32[2] = 0.24f;
    clearColor.float32[3] = 1.0f;

    VkImageSubresourceRange range{};
    range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    range.baseMipLevel = 0;
    range.levelCount = 1;
    range.baseArrayLayer = 0;
    range.layerCount = 1;

    vkCmdClearColorImage(m_commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clearColor, 1, &range);

    recordImageBarrier(m_commandBuffer,
                       image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                       VK_ACCESS_TRANSFER_WRITE_BIT,
                       0,
                       VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);

    vkEndCommandBuffer(m_commandBuffer);

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &m_imageAvailable;
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &m_commandBuffer;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &m_renderFinished;

    if (vkQueueSubmit(m_graphicsQueue, 1, &submitInfo, m_inFlight) != VK_SUCCESS) {
        return;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &m_renderFinished;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &m_swapchain;
    presentInfo.pImageIndices = &imageIndex;

    const VkResult presentResult = vkQueuePresentKHR(m_presentQueue, &presentInfo);
    if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR) {
        m_needsResize = true;
    }
}

void VulkanRenderer::shutdown()
{
    if (m_device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device);
    }

    if (m_inFlight != VK_NULL_HANDLE) {
        vkDestroyFence(m_device, m_inFlight, nullptr);
        m_inFlight = VK_NULL_HANDLE;
    }
    if (m_renderFinished != VK_NULL_HANDLE) {
        vkDestroySemaphore(m_device, m_renderFinished, nullptr);
        m_renderFinished = VK_NULL_HANDLE;
    }
    if (m_imageAvailable != VK_NULL_HANDLE) {
        vkDestroySemaphore(m_device, m_imageAvailable, nullptr);
        m_imageAvailable = VK_NULL_HANDLE;
    }
    if (m_commandPool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(m_device, m_commandPool, nullptr);
        m_commandPool = VK_NULL_HANDLE;
        m_commandBuffer = VK_NULL_HANDLE;
    }

    destroySwapchain();

    if (m_device != VK_NULL_HANDLE) {
        vkDestroyDevice(m_device, nullptr);
        m_device = VK_NULL_HANDLE;
    }
    if (m_surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
    }
    if (m_debugMessenger != VK_NULL_HANDLE) {
        auto destroyFn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(m_instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroyFn) {
            destroyFn(m_instance, m_debugMessenger, nullptr);
        }
        m_debugMessenger = VK_NULL_HANDLE;
    }
    if (m_instance != VK_NULL_HANDLE) {
        vkDestroyInstance(m_instance, nullptr);
        m_instance = VK_NULL_HANDLE;
    }

    m_physicalDevice = VK_NULL_HANDLE;
    m_graphicsQueue = VK_NULL_HANDLE;
    m_presentQueue = VK_NULL_HANDLE;
    m_window = nullptr;
    m_validationEnabled = false;
    m_needsResize = false;
}

} // namespace kaira::runtime
