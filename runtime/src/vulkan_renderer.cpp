// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "vulkan_renderer.hpp"

#include "kaira/runtime/lighting2d.hpp"
#include "kaira/runtime/sprite_animation.hpp"
#include "light2d_frag.hpp"
#include "light2d_vert.hpp"
#include "lightmap_composite_frag.hpp"
#include "lightmap_composite_vert.hpp"
#include "shadow2d_frag.hpp"
#include "shadow2d_vert.hpp"
#include "sprite_frag.hpp"
#include "sprite_vert.hpp"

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
#include <windows.h>

#include <vulkan/vulkan_win32.h>
#elif defined(__APPLE__)
#define VK_USE_PLATFORM_METAL_EXT
#include <vulkan/vulkan_metal.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <set>

namespace kaira::runtime
{

namespace
{

constexpr const char *kValidationLayer = "VK_LAYER_KHRONOS_validation";

VkFormat chooseLightmapFormat(VkPhysicalDevice physicalDevice, shared::LightingQuality quality)
{
    if (quality == shared::LightingQuality::Quality) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, VK_FORMAT_R16G16B16A16_SFLOAT, &props);
        const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT
            | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((props.optimalTilingFeatures & required) == required) {
            return VK_FORMAT_R16G16B16A16_SFLOAT;
        }
    }
    return VK_FORMAT_R8G8B8A8_UNORM;
}

VkFormat chooseStencilFormat(VkPhysicalDevice physicalDevice)
{
    const VkFormat candidates[] = {
        VK_FORMAT_D24_UNORM_S8_UINT,
        VK_FORMAT_D32_SFLOAT_S8_UINT,
        VK_FORMAT_D16_UNORM_S8_UINT,
        VK_FORMAT_S8_UINT,
    };
    for (const VkFormat candidate : candidates) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, candidate, &props);
        if ((props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) {
            return candidate;
        }
    }
    return VK_FORMAT_UNDEFINED;
}

VkImageAspectFlags stencilImageAspect(VkFormat format)
{
    if (format == VK_FORMAT_S8_UINT) {
        return VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
}

bool emitParticleEmitterQuads(SpriteBatch &batch,
                              const ParticleEmitter2DComponent &emitter,
                              const shared::Mat3 &world,
                              VkDescriptorSet textureSet,
                              VkPipeline pipeline)
{
    for (const auto &p : emitter.particles) {
        const float t = (p.lifetime > 0.0f) ? std::clamp(p.age / p.lifetime, 0.0f, 1.0f) : 1.0f;
        const float size = p.sizeStart + (p.sizeEnd - p.sizeStart) * t;
        if (size <= 0.0f) {
            continue;
        }
        const shared::Vec4 color{
            p.colorStart.x + (p.colorEnd.x - p.colorStart.x) * t,
            p.colorStart.y + (p.colorEnd.y - p.colorStart.y) * t,
            p.colorStart.z + (p.colorEnd.z - p.colorStart.z) * t,
            p.colorStart.w + (p.colorEnd.w - p.colorStart.w) * t,
        };
        const float half = size * 0.5f;
        const float c = std::cos(p.rotation);
        const float s = std::sin(p.rotation);
        const shared::Vec2 offsets[4] = {
            {-half, -half},
            {half, -half},
            {half, half},
            {-half, half},
        };
        const shared::Vec2 uvs[4] = {
            {0.0f, 1.0f},
            {1.0f, 1.0f},
            {1.0f, 0.0f},
            {0.0f, 0.0f},
        };
        SpriteVertex vertices[4];
        for (int i = 0; i < 4; ++i) {
            const float rx = offsets[i].x * c - offsets[i].y * s + p.position.x;
            const float ry = offsets[i].x * s + offsets[i].y * c + p.position.y;
            if (emitter.localSpace) {
                vertices[i].pos = {
                    world[0][0] * rx + world[1][0] * ry + world[2][0],
                    world[0][1] * rx + world[1][1] * ry + world[2][1],
                };
            } else {
                vertices[i].pos = {rx, ry};
            }
            vertices[i].uv = uvs[i];
            vertices[i].color = color;
        }
        if (!batch.drawQuadVertices(vertices, textureSet, pipeline)) {
            return false;
        }
    }
    return true;
}

bool createOffscreenImage(VkPhysicalDevice physicalDevice,
                          VkDevice device,
                          VkExtent2D extent,
                          VkFormat format,
                          VkImageUsageFlags usage,
                          VkImageAspectFlags aspectFlags,
                          VkImage &outImage,
                          VkDeviceMemory &outMemory,
                          VkImageView &outView)
{
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent = {extent.width, extent.height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.format = format;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = usage;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateImage(device, &imageInfo, nullptr, &outImage) != VK_SUCCESS) {
        return false;
    }

    VkMemoryRequirements memReqs{};
    vkGetImageMemoryRequirements(device, outImage, &memReqs);
    const uint32_t memoryType = findMemoryType(physicalDevice, memReqs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memReqs.size;
    allocInfo.memoryTypeIndex = memoryType;

    if (vkAllocateMemory(device, &allocInfo, nullptr, &outMemory) != VK_SUCCESS) {
        vkDestroyImage(device, outImage, nullptr);
        outImage = VK_NULL_HANDLE;
        return false;
    }
    vkBindImageMemory(device, outImage, outMemory, 0);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = outImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = aspectFlags;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    if (vkCreateImageView(device, &viewInfo, nullptr, &outView) != VK_SUCCESS) {
        vkFreeMemory(device, outMemory, nullptr);
        vkDestroyImage(device, outImage, nullptr);
        outMemory = VK_NULL_HANDLE;
        outImage = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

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

bool findQueueFamilies(VkPhysicalDevice device, VkSurfaceKHR surface, uint32_t &outGraphics, uint32_t &outPresent)
{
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
        vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface, &supported);
        if (supported) {
            present = i;
        }
        if (graphics != UINT32_MAX && present != UINT32_MAX) {
            outGraphics = graphics;
            outPresent = present;
            return true;
        }
    }
    return false;
}

bool isValidationRequested()
{
#ifndef NDEBUG
    return true;
#else
    const char *env = std::getenv("KAIRA_VK_VALIDATION");
    return env != nullptr && env[0] != '\0' && std::strcmp(env, "0") != 0;
#endif
}

} // namespace

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanRenderer::debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                             VkDebugUtilsMessageTypeFlagsEXT /*type*/,
                                                             const VkDebugUtilsMessengerCallbackDataEXT *data,
                                                             void *userData)
{
    if (auto *renderer = static_cast<VulkanRenderer *>(userData)) {
        if ((severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0) {
            ++renderer->m_validationErrorCount;
        } else if ((severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) != 0) {
            ++renderer->m_validationWarningCount;
        }
    }
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        SDL_Log("[vulkan] %s", data->pMessage);
    }
    return VK_FALSE;
}

bool VulkanRenderer::validationEnabled() const
{
    return m_validationEnabled;
}

uint32_t VulkanRenderer::validationErrorCount() const
{
    return m_validationErrorCount;
}

uint32_t VulkanRenderer::validationWarningCount() const
{
    return m_validationWarningCount;
}

bool VulkanRenderer::init(SDL_Window *window)
{
    m_window = window;
    m_nativeHandle = {};
    return initInternal();
}

bool VulkanRenderer::init(const NativeWindowHandle &handle)
{
    m_window = nullptr;
    m_nativeHandle = handle;
    m_width = handle.width;
    m_height = handle.height;
    return initInternal();
}

bool VulkanRenderer::initInternal()
{
    m_validationEnabled = false;
    m_validationErrorCount = 0;
    m_validationWarningCount = 0;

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
    if (!createSwapchainImageViews()) {
        return false;
    }
    if (!createRenderPass()) {
        return false;
    }
    if (!createDescriptorSetLayout()) {
        return false;
    }
    if (!createGraphicsPipeline()) {
        return false;
    }
    if (!createFramebuffers()) {
        return false;
    }
    if (!createCommandPoolAndBuffer()) {
        return false;
    }
    if (!createDescriptorPool()) {
        return false;
    }
    if (!createDefaultTexture()) {
        return false;
    }
    if (!m_spriteBatch.init(m_physicalDevice, m_device, m_commandPool, m_graphicsQueue)) {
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

    if (isValidationRequested()) {
        if (isValidationLayerAvailable()) {
            m_validationEnabled = true;
            layers.push_back(kValidationLayer);
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        } else {
            SDL_Log("vulkan validation layer %s not available, continuing without it", kValidationLayer);
        }
    }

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

    auto createFn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(m_instance, "vkCreateDebugUtilsMessengerEXT"));
    if (!createFn) {
        return true;
    }

    VkDebugUtilsMessengerCreateInfoEXT createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    createInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    createInfo.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    createInfo.pfnUserCallback = debugCallback;
    createInfo.pUserData = this;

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

        uint32_t graphics = UINT32_MAX;
        uint32_t present = UINT32_MAX;
        if (findQueueFamilies(device, m_surface, graphics, present)) {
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
        if (fmt.format == VK_FORMAT_B8G8R8A8_SRGB && fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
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
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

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
    createInfo.oldSwapchain = m_swapchain;

    VkSwapchainKHR newSwapchain = VK_NULL_HANDLE;
    const VkResult result = vkCreateSwapchainKHR(m_device, &createInfo, nullptr, &newSwapchain);
    if (result != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan swapchain (VkResult=%d)", static_cast<int>(result));
        return false;
    }

    m_swapchain = newSwapchain;
    m_swapchainFormat = chosenFormat.format;
    m_swapchainExtent = extent;
    m_camera.setViewportSize(static_cast<float>(extent.width), static_cast<float>(extent.height));

    uint32_t actualCount = 0;
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &actualCount, nullptr);
    m_swapchainImages.resize(actualCount);
    vkGetSwapchainImagesKHR(m_device, m_swapchain, &actualCount, m_swapchainImages.data());

    return true;
}

bool VulkanRenderer::createSwapchainImageViews()
{
    m_swapchainImageViews.resize(m_swapchainImages.size(), VK_NULL_HANDLE);

    for (size_t i = 0; i < m_swapchainImages.size(); ++i) {
        VkImageViewCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        createInfo.image = m_swapchainImages[i];
        createInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        createInfo.format = m_swapchainFormat;
        createInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        createInfo.subresourceRange.baseMipLevel = 0;
        createInfo.subresourceRange.levelCount = 1;
        createInfo.subresourceRange.baseArrayLayer = 0;
        createInfo.subresourceRange.layerCount = 1;

        if (vkCreateImageView(m_device, &createInfo, nullptr, &m_swapchainImageViews[i]) != VK_SUCCESS) {
            SDL_Log("failed to create Vulkan swapchain image view");
            return false;
        }
    }

    return true;
}

void VulkanRenderer::destroySwapchain()
{
    for (VkFramebuffer framebuffer : m_framebuffers) {
        vkDestroyFramebuffer(m_device, framebuffer, nullptr);
    }
    m_framebuffers.clear();

    for (VkImageView imageView : m_swapchainImageViews) {
        vkDestroyImageView(m_device, imageView, nullptr);
    }
    m_swapchainImageViews.clear();

    m_swapchainImages.clear();
    if (m_swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
        m_swapchain = VK_NULL_HANDLE;
    }
}

bool VulkanRenderer::recreateSwapchain()
{
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physicalDevice, m_surface, &caps) != VK_SUCCESS) {
        return false;
    }

    int w = static_cast<int>(m_width);
    int h = static_cast<int>(m_height);
    if (m_window) {
        SDL_GetWindowSizeInPixels(m_window, &w, &h);
    }

    const uint32_t extentWidth = caps.currentExtent.width != std::numeric_limits<uint32_t>::max() ? caps.currentExtent.width : static_cast<uint32_t>(w);
    const uint32_t extentHeight = caps.currentExtent.height != std::numeric_limits<uint32_t>::max() ? caps.currentExtent.height : static_cast<uint32_t>(h);

    if (extentWidth == 0 || extentHeight == 0) {
        return false;
    }

    vkDeviceWaitIdle(m_device);

    const VkSwapchainKHR oldSwapchain = m_swapchain;
    const VkFormat oldFormat = m_swapchainFormat;

    if (!createSwapchain()) {
        return false;
    }

    for (VkFramebuffer framebuffer : m_framebuffers) {
        vkDestroyFramebuffer(m_device, framebuffer, nullptr);
    }
    m_framebuffers.clear();

    for (VkImageView imageView : m_swapchainImageViews) {
        vkDestroyImageView(m_device, imageView, nullptr);
    }
    m_swapchainImageViews.clear();

    if (oldSwapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(m_device, oldSwapchain, nullptr);
    }

    if (m_swapchainFormat != oldFormat) {
        if (m_lightmapCompositePipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_lightmapCompositePipeline, nullptr);
            m_lightmapCompositePipeline = VK_NULL_HANDLE;
        }
        if (m_lightmapCompositeLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(m_device, m_lightmapCompositeLayout, nullptr);
            m_lightmapCompositeLayout = VK_NULL_HANDLE;
        }
        if (m_additiveGraphicsPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_additiveGraphicsPipeline, nullptr);
            m_additiveGraphicsPipeline = VK_NULL_HANDLE;
        }
        if (m_graphicsPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_graphicsPipeline, nullptr);
            m_graphicsPipeline = VK_NULL_HANDLE;
        }
        if (m_pipelineLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
            m_pipelineLayout = VK_NULL_HANDLE;
        }
        if (m_renderPass != VK_NULL_HANDLE) {
            vkDestroyRenderPass(m_device, m_renderPass, nullptr);
            m_renderPass = VK_NULL_HANDLE;
        }
        if (!createRenderPass() || !createGraphicsPipeline()) {
            return false;
        }
        rebuildCustomSpritePipelines();
        if (m_onUiRecreatePipeline && !m_onUiRecreatePipeline(m_renderPass)) {
            return false;
        }
    }

    destroyRenderFinishedSemaphores();
    if (!createRenderFinishedSemaphores()) {
        return false;
    }

    return createSwapchainImageViews() && createFramebuffers();
}

bool VulkanRenderer::createRenderPass()
{
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = m_swapchainFormat;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.srcAccessMask = 0;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = 1;
    renderPassInfo.pAttachments = &colorAttachment;
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies = &dependency;

    if (vkCreateRenderPass(m_device, &renderPassInfo, nullptr, &m_renderPass) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan render pass");
        return false;
    }

    return true;
}

bool VulkanRenderer::createDescriptorSetLayout()
{
    VkDescriptorSetLayoutBinding samplerBinding{};
    samplerBinding.binding = 0;
    samplerBinding.descriptorCount = 1;
    samplerBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    samplerBinding.pImmutableSamplers = nullptr;
    samplerBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &samplerBinding;

    if (vkCreateDescriptorSetLayout(m_device, &layoutInfo, nullptr, &m_descriptorSetLayout) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan descriptor set layout");
        return false;
    }

    return true;
}

bool VulkanRenderer::createDescriptorPool()
{
    constexpr uint32_t kMaxTextures = 128;

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = kMaxTextures;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    poolInfo.maxSets = kMaxTextures;

    if (vkCreateDescriptorPool(m_device, &poolInfo, nullptr, &m_descriptorPool) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan descriptor pool");
        return false;
    }

    return true;
}

bool VulkanRenderer::allocateTextureDescriptorSet(VulkanTexture &texture)
{
    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_descriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_descriptorSetLayout;

    if (vkAllocateDescriptorSets(m_device, &allocInfo, &texture.descriptorSet) != VK_SUCCESS) {
        SDL_Log("failed to allocate texture descriptor set");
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

    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    return true;
}

bool VulkanRenderer::createDefaultTexture()
{
    const uint8_t whitePixel[4] = {255, 255, 255, 255};
    TextureSamplerOptions options{};
    options.filter = VK_FILTER_NEAREST;
    options.addressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    if (!createTextureFromRgba(m_physicalDevice, m_device, m_commandPool, m_graphicsQueue, whitePixel, 1, 1, options, m_whiteTexture)) {
        return false;
    }

    return allocateTextureDescriptorSet(m_whiteTexture);
}

VulkanTexture *VulkanRenderer::loadTexture(const std::string &path, shared::TextureFilter filter)
{
    if (m_device == VK_NULL_HANDLE || m_commandPool == VK_NULL_HANDLE) {
        return nullptr;
    }

    auto *texture = new VulkanTexture();
    TextureSamplerOptions options{};
    options.filter = (filter == shared::TextureFilter::Nearest) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    options.addressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    if (!createTextureFromFile(m_physicalDevice, m_device, m_commandPool, m_graphicsQueue, path, options, *texture)) {
        delete texture;
        return nullptr;
    }

    if (!allocateTextureDescriptorSet(*texture)) {
        destroyTexture(m_device, *texture);
        delete texture;
        return nullptr;
    }

    return texture;
}

VulkanTexture *VulkanRenderer::loadTextureFromMemory(const uint8_t *data, size_t size, const std::string &sourceName, shared::TextureFilter filter)
{
    if (m_device == VK_NULL_HANDLE || m_commandPool == VK_NULL_HANDLE) {
        return nullptr;
    }

    auto *texture = new VulkanTexture();
    TextureSamplerOptions options{};
    options.filter = (filter == shared::TextureFilter::Nearest) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    options.addressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    if (!createTextureFromMemory(m_physicalDevice, m_device, m_commandPool, m_graphicsQueue, data, size, sourceName, options, *texture)) {
        delete texture;
        return nullptr;
    }

    if (!allocateTextureDescriptorSet(*texture)) {
        destroyTexture(m_device, *texture);
        delete texture;
        return nullptr;
    }

    return texture;
}

void VulkanRenderer::destroyLoadedTexture(VulkanTexture *texture)
{
    if (!texture) {
        return;
    }
    if (m_device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device);
        destroyTexture(m_device, *texture);
    }
    delete texture;
}

bool VulkanRenderer::createCustomSpritePipeline(ShaderResource &resource, std::string *outError)
{
    if (m_device == VK_NULL_HANDLE || m_renderPass == VK_NULL_HANDLE || m_pipelineLayout == VK_NULL_HANDLE) {
        if (outError) {
            *outError = "renderer is not initialized for custom sprite pipelines";
        }
        return false;
    }
    if (resource.code.empty()) {
        if (outError) {
            *outError = "shader resource has empty SPIR-V code: " + resource.path;
        }
        return false;
    }

    VkShaderModule vertModule = createShaderModule(shaders::kSpriteVertSpv.data(), shaders::kSpriteVertSpv.size() * sizeof(uint32_t));
    VkShaderModule fragModule = createShaderModule(resource.code.data(), resource.code.size() * sizeof(uint32_t));
    if (vertModule == VK_NULL_HANDLE || fragModule == VK_NULL_HANDLE) {
        if (vertModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, vertModule, nullptr);
        }
        if (fragModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, fragModule, nullptr);
        }
        if (outError) {
            *outError = "failed to create Vulkan shader module for: " + resource.path;
        }
        return false;
    }

    VkPipeline pipeline = VK_NULL_HANDLE;
    const bool created = createSpritePipelineFromModules(vertModule, fragModule, pipeline);
    vkDestroyShaderModule(m_device, fragModule, nullptr);
    vkDestroyShaderModule(m_device, vertModule, nullptr);

    if (!created) {
        if (outError) {
            *outError = "failed to create custom sprite pipeline for: " + resource.path;
        }
        return false;
    }

    auto *handle = new VulkanSpritePipeline();
    handle->pipeline = pipeline;
    handle->fragCode = resource.code;
    resource.backend = handle;
    m_customPipelines.push_back(handle);
    m_failedShaderPaths.erase(resource.path);
    return true;
}

void VulkanRenderer::destroyCustomSpritePipeline(ShaderResource &resource)
{
    auto *handle = static_cast<VulkanSpritePipeline *>(resource.backend);
    if (!handle) {
        return;
    }

    std::erase(m_customPipelines, handle);
    if (m_device != VK_NULL_HANDLE && handle->pipeline != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(m_device);
        vkDestroyPipeline(m_device, handle->pipeline, nullptr);
    }
    delete handle;
    resource.backend = nullptr;
}

void VulkanRenderer::rebuildCustomSpritePipelines()
{
    if (m_customPipelines.empty()) {
        return;
    }

    VkShaderModule vertModule = createShaderModule(shaders::kSpriteVertSpv.data(), shaders::kSpriteVertSpv.size() * sizeof(uint32_t));
    if (vertModule == VK_NULL_HANDLE) {
        return;
    }

    for (VulkanSpritePipeline *entry : m_customPipelines) {
        if (entry->pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, entry->pipeline, nullptr);
            entry->pipeline = VK_NULL_HANDLE;
        }
        VkShaderModule fragModule = createShaderModule(entry->fragCode.data(), entry->fragCode.size() * sizeof(uint32_t));
        if (fragModule == VK_NULL_HANDLE) {
            continue;
        }
        createSpritePipelineFromModules(vertModule, fragModule, entry->pipeline);
        vkDestroyShaderModule(m_device, fragModule, nullptr);
    }

    vkDestroyShaderModule(m_device, vertModule, nullptr);
}

VkShaderModule VulkanRenderer::createShaderModule(const uint32_t *code, size_t sizeInBytes)
{
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = sizeInBytes;
    createInfo.pCode = code;

    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(m_device, &createInfo, nullptr, &module) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan shader module");
        return VK_NULL_HANDLE;
    }
    return module;
}

bool VulkanRenderer::createPipelineLayout()
{
    VkPushConstantRange pushConstants[2]{};
    pushConstants[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushConstants[0].offset = 0;
    pushConstants[0].size = sizeof(SpritePushConstants);

    pushConstants[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    pushConstants[1].offset = sizeof(SpritePushConstants);
    pushConstants[1].size = sizeof(SpriteMaterialPushConstants);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &m_descriptorSetLayout;
    layoutInfo.pushConstantRangeCount = 2;
    layoutInfo.pPushConstantRanges = pushConstants;

    if (vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &m_pipelineLayout) != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan pipeline layout");
        return false;
    }
    return true;
}

bool VulkanRenderer::createSpritePipelineFromModules(VkShaderModule vertModule, VkShaderModule fragModule, VkPipeline &outPipeline, bool additive)
{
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

    const auto bindingDesc = SpriteVertex::bindingDescription();
    const auto attrDescs = SpriteVertex::attributeDescriptions();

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

    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    colorBlendAttachment.blendEnable = VK_TRUE;
    colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    colorBlendAttachment.dstColorBlendFactor = additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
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
    pipelineInfo.renderPass = m_renderPass;
    pipelineInfo.subpass = 0;

    const VkResult result = vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &outPipeline);
    if (result != VK_SUCCESS) {
        SDL_Log("failed to create Vulkan graphics pipeline (VkResult=%d)", static_cast<int>(result));
        outPipeline = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

bool VulkanRenderer::createGraphicsPipeline()
{
    if (!createPipelineLayout()) {
        return false;
    }

    VkShaderModule vertModule = createShaderModule(shaders::kSpriteVertSpv.data(), shaders::kSpriteVertSpv.size() * sizeof(uint32_t));
    VkShaderModule fragModule = createShaderModule(shaders::kSpriteFragSpv.data(), shaders::kSpriteFragSpv.size() * sizeof(uint32_t));
    if (vertModule == VK_NULL_HANDLE || fragModule == VK_NULL_HANDLE) {
        if (vertModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, vertModule, nullptr);
        }
        if (fragModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, fragModule, nullptr);
        }
        return false;
    }

    const bool created = createSpritePipelineFromModules(vertModule, fragModule, m_graphicsPipeline, false)
        && createSpritePipelineFromModules(vertModule, fragModule, m_additiveGraphicsPipeline, true) && createLightmapCompositePipeline();
    vkDestroyShaderModule(m_device, fragModule, nullptr);
    vkDestroyShaderModule(m_device, vertModule, nullptr);
    return created;
}

bool VulkanRenderer::createLightmapCompositePipeline()
{
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &m_descriptorSetLayout;

    if (vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &m_lightmapCompositeLayout) != VK_SUCCESS) {
        SDL_Log("failed to create lightmap composite pipeline layout");
        return false;
    }

    VkShaderModule vertModule = createShaderModule(shaders::kLightmapCompositeVertSpv.data(), shaders::kLightmapCompositeVertSpv.size() * sizeof(uint32_t));
    VkShaderModule fragModule = createShaderModule(shaders::kLightmapCompositeFragSpv.data(), shaders::kLightmapCompositeFragSpv.size() * sizeof(uint32_t));
    if (vertModule == VK_NULL_HANDLE || fragModule == VK_NULL_HANDLE) {
        if (vertModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, vertModule, nullptr);
        }
        if (fragModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, fragModule, nullptr);
        }
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragModule;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // multiply scene RGB by lightmap RGB while leaving alpha untouched
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    blendAttachment.blendEnable = VK_TRUE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &blendAttachment;

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = m_lightmapCompositeLayout;
    pipelineInfo.renderPass = m_renderPass;
    pipelineInfo.subpass = 0;

    const VkResult result = vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_lightmapCompositePipeline);
    vkDestroyShaderModule(m_device, fragModule, nullptr);
    vkDestroyShaderModule(m_device, vertModule, nullptr);
    if (result != VK_SUCCESS) {
        SDL_Log("failed to create lightmap composite pipeline (VkResult=%d)", static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanRenderer::createLightmapRenderPass()
{
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = m_lightmapFormat;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentDescription stencilAttachment{};
    stencilAttachment.format = m_stencilFormat;
    stencilAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    stencilAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    stencilAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    stencilAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    stencilAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    stencilAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    stencilAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference stencilRef{};
    stencilRef.attachment = 1;
    stencilRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = (m_stencilFormat != VK_FORMAT_UNDEFINED) ? &stencilRef : nullptr;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = 0;
    dependency.dstSubpass = VK_SUBPASS_EXTERNAL;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependency.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

    const VkAttachmentDescription attachments[2] = {colorAttachment, stencilAttachment};
    VkRenderPassCreateInfo rpInfo{};
    rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpInfo.attachmentCount = (m_stencilFormat != VK_FORMAT_UNDEFINED) ? 2u : 1u;
    rpInfo.pAttachments = attachments;
    rpInfo.subpassCount = 1;
    rpInfo.pSubpasses = &subpass;
    rpInfo.dependencyCount = 1;
    rpInfo.pDependencies = &dependency;

    return vkCreateRenderPass(m_device, &rpInfo, nullptr, &m_lightmapRenderPass) == VK_SUCCESS;
}

bool VulkanRenderer::createLightmapPipelines()
{
    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(SpritePushConstants);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;

    if (vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &m_lightPipelineLayout) != VK_SUCCESS) {
        return false;
    }

    VkShaderModule lightVert = createShaderModule(shaders::kLight2DVertSpv.data(), shaders::kLight2DVertSpv.size() * sizeof(uint32_t));
    VkShaderModule lightFrag = createShaderModule(shaders::kLight2DFragSpv.data(), shaders::kLight2DFragSpv.size() * sizeof(uint32_t));
    VkShaderModule shadowVert = createShaderModule(shaders::kShadow2DVertSpv.data(), shaders::kShadow2DVertSpv.size() * sizeof(uint32_t));
    VkShaderModule shadowFrag = createShaderModule(shaders::kShadow2DFragSpv.data(), shaders::kShadow2DFragSpv.size() * sizeof(uint32_t));
    if (lightVert == VK_NULL_HANDLE || lightFrag == VK_NULL_HANDLE || shadowVert == VK_NULL_HANDLE || shadowFrag == VK_NULL_HANDLE) {
        if (lightVert != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, lightVert, nullptr);
        }
        if (lightFrag != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, lightFrag, nullptr);
        }
        if (shadowVert != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, shadowVert, nullptr);
        }
        if (shadowFrag != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, shadowFrag, nullptr);
        }
        return false;
    }

    const auto spriteBinding = SpriteVertex::bindingDescription();
    const auto spriteAttrs = SpriteVertex::attributeDescriptions();

    VkPipelineVertexInputStateCreateInfo lightVertexInput{};
    lightVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    lightVertexInput.vertexBindingDescriptionCount = 1;
    lightVertexInput.pVertexBindingDescriptions = &spriteBinding;
    lightVertexInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(spriteAttrs.size());
    lightVertexInput.pVertexAttributeDescriptions = spriteAttrs.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState additiveBlend{};
    additiveBlend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    additiveBlend.blendEnable = VK_TRUE;
    additiveBlend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveBlend.colorBlendOp = VK_BLEND_OP_ADD;
    additiveBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveBlend.alphaBlendOp = VK_BLEND_OP_MAX;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &additiveBlend;

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkPipelineDepthStencilStateCreateInfo noStencil{};
    noStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

    VkPipelineShaderStageCreateInfo lightStages[2]{};
    lightStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    lightStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    lightStages[0].module = lightVert;
    lightStages[0].pName = "main";
    lightStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    lightStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    lightStages[1].module = lightFrag;
    lightStages[1].pName = "main";

    VkGraphicsPipelineCreateInfo lightInfo{};
    lightInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    lightInfo.stageCount = 2;
    lightInfo.pStages = lightStages;
    lightInfo.pVertexInputState = &lightVertexInput;
    lightInfo.pInputAssemblyState = &inputAssembly;
    lightInfo.pViewportState = &viewportState;
    lightInfo.pRasterizationState = &rasterizer;
    lightInfo.pMultisampleState = &multisampling;
    lightInfo.pDepthStencilState = &noStencil;
    lightInfo.pColorBlendState = &colorBlending;
    lightInfo.pDynamicState = &dynamicState;
    lightInfo.layout = m_lightPipelineLayout;
    lightInfo.renderPass = m_lightmapRenderPass;
    lightInfo.subpass = 0;

    bool ok = (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &lightInfo, nullptr, &m_lightPipeline) == VK_SUCCESS);

    if (ok && m_stencilFormat != VK_FORMAT_UNDEFINED) {
        VkStencilOpState stencilTest{};
        stencilTest.failOp = VK_STENCIL_OP_KEEP;
        stencilTest.passOp = VK_STENCIL_OP_KEEP;
        stencilTest.depthFailOp = VK_STENCIL_OP_KEEP;
        stencilTest.compareOp = VK_COMPARE_OP_EQUAL;
        stencilTest.compareMask = 0xFF;
        stencilTest.writeMask = 0x00;
        stencilTest.reference = 0;

        VkPipelineDepthStencilStateCreateInfo readStencil{};
        readStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        readStencil.stencilTestEnable = VK_TRUE;
        readStencil.front = stencilTest;
        readStencil.back = stencilTest;

        lightInfo.pDepthStencilState = &readStencil;
        ok = (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &lightInfo, nullptr, &m_lightStenciledPipeline) == VK_SUCCESS);

        if (ok) {
            VkVertexInputBindingDescription shadowBinding{};
            shadowBinding.binding = 0;
            shadowBinding.stride = sizeof(shared::Vec2);
            shadowBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

            VkVertexInputAttributeDescription shadowAttr{};
            shadowAttr.location = 0;
            shadowAttr.binding = 0;
            shadowAttr.format = VK_FORMAT_R32G32_SFLOAT;
            shadowAttr.offset = 0;

            VkPipelineVertexInputStateCreateInfo shadowVertexInput{};
            shadowVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            shadowVertexInput.vertexBindingDescriptionCount = 1;
            shadowVertexInput.pVertexBindingDescriptions = &shadowBinding;
            shadowVertexInput.vertexAttributeDescriptionCount = 1;
            shadowVertexInput.pVertexAttributeDescriptions = &shadowAttr;

            VkPipelineColorBlendAttachmentState noColorWrite{};
            noColorWrite.colorWriteMask = 0;
            noColorWrite.blendEnable = VK_FALSE;

            VkPipelineColorBlendStateCreateInfo shadowColorBlend{};
            shadowColorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            shadowColorBlend.attachmentCount = 1;
            shadowColorBlend.pAttachments = &noColorWrite;

            VkStencilOpState stencilWriteOp{};
            stencilWriteOp.failOp = VK_STENCIL_OP_REPLACE;
            stencilWriteOp.passOp = VK_STENCIL_OP_REPLACE;
            stencilWriteOp.depthFailOp = VK_STENCIL_OP_REPLACE;
            stencilWriteOp.compareOp = VK_COMPARE_OP_ALWAYS;
            stencilWriteOp.compareMask = 0xFF;
            stencilWriteOp.writeMask = 0xFF;
            stencilWriteOp.reference = 1;

            VkPipelineDepthStencilStateCreateInfo writeStencil{};
            writeStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
            writeStencil.stencilTestEnable = VK_TRUE;
            writeStencil.front = stencilWriteOp;
            writeStencil.back = stencilWriteOp;

            VkPipelineShaderStageCreateInfo shadowStages[2]{};
            shadowStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shadowStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            shadowStages[0].module = shadowVert;
            shadowStages[0].pName = "main";
            shadowStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shadowStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            shadowStages[1].module = shadowFrag;
            shadowStages[1].pName = "main";

            VkGraphicsPipelineCreateInfo shadowInfo{};
            shadowInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            shadowInfo.stageCount = 2;
            shadowInfo.pStages = shadowStages;
            shadowInfo.pVertexInputState = &shadowVertexInput;
            shadowInfo.pInputAssemblyState = &inputAssembly;
            shadowInfo.pViewportState = &viewportState;
            shadowInfo.pRasterizationState = &rasterizer;
            shadowInfo.pMultisampleState = &multisampling;
            shadowInfo.pDepthStencilState = &writeStencil;
            shadowInfo.pColorBlendState = &shadowColorBlend;
            shadowInfo.pDynamicState = &dynamicState;
            shadowInfo.layout = m_lightPipelineLayout;
            shadowInfo.renderPass = m_lightmapRenderPass;
            shadowInfo.subpass = 0;

            ok = (vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &shadowInfo, nullptr, &m_shadowVolumePipeline) == VK_SUCCESS);
        }
    }

    vkDestroyShaderModule(m_device, shadowFrag, nullptr);
    vkDestroyShaderModule(m_device, shadowVert, nullptr);
    vkDestroyShaderModule(m_device, lightFrag, nullptr);
    vkDestroyShaderModule(m_device, lightVert, nullptr);
    return ok;
}

void VulkanRenderer::destroyLightmapPipelines()
{
    if (m_shadowVolumePipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_device, m_shadowVolumePipeline, nullptr);
        m_shadowVolumePipeline = VK_NULL_HANDLE;
    }
    if (m_lightStenciledPipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_device, m_lightStenciledPipeline, nullptr);
        m_lightStenciledPipeline = VK_NULL_HANDLE;
    }
    if (m_lightPipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_device, m_lightPipeline, nullptr);
        m_lightPipeline = VK_NULL_HANDLE;
    }
    if (m_lightPipelineLayout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(m_device, m_lightPipelineLayout, nullptr);
        m_lightPipelineLayout = VK_NULL_HANDLE;
    }
    if (m_lightmapRenderPass != VK_NULL_HANDLE) {
        vkDestroyRenderPass(m_device, m_lightmapRenderPass, nullptr);
        m_lightmapRenderPass = VK_NULL_HANDLE;
    }
}

void VulkanRenderer::destroyLightmapResources()
{
    if (m_device == VK_NULL_HANDLE) {
        return;
    }
    if (m_lightmapFramebuffer != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(m_device, m_lightmapFramebuffer, nullptr);
        m_lightmapFramebuffer = VK_NULL_HANDLE;
    }
    destroyLightmapPipelines();
    if (m_stencilImageView != VK_NULL_HANDLE) {
        vkDestroyImageView(m_device, m_stencilImageView, nullptr);
        m_stencilImageView = VK_NULL_HANDLE;
    }
    if (m_stencilImage != VK_NULL_HANDLE) {
        vkDestroyImage(m_device, m_stencilImage, nullptr);
        m_stencilImage = VK_NULL_HANDLE;
    }
    if (m_stencilMemory != VK_NULL_HANDLE) {
        vkFreeMemory(m_device, m_stencilMemory, nullptr);
        m_stencilMemory = VK_NULL_HANDLE;
    }
    if (m_lightmapImageView != VK_NULL_HANDLE) {
        vkDestroyImageView(m_device, m_lightmapImageView, nullptr);
        m_lightmapImageView = VK_NULL_HANDLE;
    }
    if (m_lightmapImage != VK_NULL_HANDLE) {
        vkDestroyImage(m_device, m_lightmapImage, nullptr);
        m_lightmapImage = VK_NULL_HANDLE;
    }
    if (m_lightmapMemory != VK_NULL_HANDLE) {
        vkFreeMemory(m_device, m_lightmapMemory, nullptr);
        m_lightmapMemory = VK_NULL_HANDLE;
    }
    m_lightmapExtent = {};
}

bool VulkanRenderer::createLightmapResources(shared::LightingQuality quality, VkExtent2D extent)
{
    if (extent.width == 0 || extent.height == 0) {
        return false;
    }

    const VkFormat newColorFormat = chooseLightmapFormat(m_physicalDevice, quality);
    const VkFormat newStencilFormat = chooseStencilFormat(m_physicalDevice);

    vkDeviceWaitIdle(m_device);
    destroyLightmapResources();

    m_lightmapFormat = newColorFormat;
    m_stencilFormat = newStencilFormat;
    m_lightmapExtent = extent;
    m_lightmapQuality = quality;

    if (!createOffscreenImage(m_physicalDevice,
                              m_device,
                              extent,
                              m_lightmapFormat,
                              VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                              VK_IMAGE_ASPECT_COLOR_BIT,
                              m_lightmapImage,
                              m_lightmapMemory,
                              m_lightmapImageView)) {
        SDL_Log("failed to create 2D lightmap image");
        return false;
    }

    if (m_stencilFormat != VK_FORMAT_UNDEFINED) {
        if (!createOffscreenImage(m_physicalDevice,
                                  m_device,
                                  extent,
                                  m_stencilFormat,
                                  VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                  stencilImageAspect(m_stencilFormat),
                                  m_stencilImage,
                                  m_stencilMemory,
                                  m_stencilImageView)) {
            SDL_Log("failed to create 2D lightmap stencil image; continuing without shadows");
            m_stencilFormat = VK_FORMAT_UNDEFINED;
        }
    }

    if (m_lightmapSampler == VK_NULL_HANDLE) {
        VkSamplerCreateInfo samplerInfo{};
        samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(m_device, &samplerInfo, nullptr, &m_lightmapSampler) != VK_SUCCESS) {
            return false;
        }
    }

    if (m_lightmapDescriptorSet == VK_NULL_HANDLE) {
        VkDescriptorSetAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocInfo.descriptorPool = m_descriptorPool;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &m_descriptorSetLayout;
        if (vkAllocateDescriptorSets(m_device, &allocInfo, &m_lightmapDescriptorSet) != VK_SUCCESS) {
            return false;
        }
    }

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = m_lightmapImageView;
    imageInfo.sampler = m_lightmapSampler;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_lightmapDescriptorSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);

    if (!createLightmapRenderPass() || !createLightmapPipelines()) {
        destroyLightmapResources();
        return false;
    }

    const VkImageView attachments[2] = {m_lightmapImageView, m_stencilImageView};
    VkFramebufferCreateInfo fbInfo{};
    fbInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fbInfo.renderPass = m_lightmapRenderPass;
    fbInfo.attachmentCount = (m_stencilFormat != VK_FORMAT_UNDEFINED) ? 2u : 1u;
    fbInfo.pAttachments = attachments;
    fbInfo.width = extent.width;
    fbInfo.height = extent.height;
    fbInfo.layers = 1;

    if (vkCreateFramebuffer(m_device, &fbInfo, nullptr, &m_lightmapFramebuffer) != VK_SUCCESS) {
        destroyLightmapResources();
        return false;
    }

    return true;
}

bool VulkanRenderer::ensureLightmapResources()
{
    if (m_scene == nullptr || !m_scene->lightingEnabled()) {
        return false;
    }
    const shared::LightingQuality quality = m_scene->lightingQuality();
    VkExtent2D desired = m_swapchainExtent;
    if (quality == shared::LightingQuality::Performance) {
        desired.width = std::max(1u, desired.width / 2u);
        desired.height = std::max(1u, desired.height / 2u);
    }
    if (m_lightmapFramebuffer != VK_NULL_HANDLE && m_lightmapExtent.width == desired.width && m_lightmapExtent.height == desired.height
        && m_lightmapQuality == quality) {
        return true;
    }
    if (m_lightmapInitFailed && m_failedLightmapExtent.width == desired.width && m_failedLightmapExtent.height == desired.height
        && m_failedLightmapQuality == quality) {
        return false;
    }
    if (!createLightmapResources(quality, desired)) {
        m_lightmapInitFailed = true;
        m_failedLightmapExtent = desired;
        m_failedLightmapQuality = quality;
        return false;
    }
    m_lightmapInitFailed = false;
    return true;
}

bool VulkanRenderer::createFramebuffers()
{
    m_framebuffers.resize(m_swapchainImageViews.size(), VK_NULL_HANDLE);

    for (size_t i = 0; i < m_swapchainImageViews.size(); ++i) {
        VkImageView attachments[] = {m_swapchainImageViews[i]};

        VkFramebufferCreateInfo fbInfo{};
        fbInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbInfo.renderPass = m_renderPass;
        fbInfo.attachmentCount = 1;
        fbInfo.pAttachments = attachments;
        fbInfo.width = m_swapchainExtent.width;
        fbInfo.height = m_swapchainExtent.height;
        fbInfo.layers = 1;

        if (vkCreateFramebuffer(m_device, &fbInfo, nullptr, &m_framebuffers[i]) != VK_SUCCESS) {
            SDL_Log("failed to create Vulkan framebuffer");
            return false;
        }
    }

    return true;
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

bool VulkanRenderer::createRenderFinishedSemaphores()
{
    destroyRenderFinishedSemaphores();

    VkSemaphoreCreateInfo semInfo{};
    semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    // index per swapchain image so present wait semaphores are not reused before re-acquire
    m_renderFinishedSemaphores.resize(m_swapchainImages.size(), VK_NULL_HANDLE);
    for (VkSemaphore &semaphore : m_renderFinishedSemaphores) {
        if (vkCreateSemaphore(m_device, &semInfo, nullptr, &semaphore) != VK_SUCCESS) {
            SDL_Log("failed to create Vulkan render-finished semaphore");
            destroyRenderFinishedSemaphores();
            return false;
        }
    }

    return true;
}

void VulkanRenderer::destroyRenderFinishedSemaphores()
{
    for (VkSemaphore semaphore : m_renderFinishedSemaphores) {
        if (semaphore != VK_NULL_HANDLE) {
            vkDestroySemaphore(m_device, semaphore, nullptr);
        }
    }
    m_renderFinishedSemaphores.clear();
}

bool VulkanRenderer::createSyncObjects()
{
    VkSemaphoreCreateInfo semInfo{};
    semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    if (vkCreateSemaphore(m_device, &semInfo, nullptr, &m_imageAvailable) != VK_SUCCESS
        || vkCreateFence(m_device, &fenceInfo, nullptr, &m_inFlight) != VK_SUCCESS || !createRenderFinishedSemaphores()) {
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
    if (width == m_width && height == m_height && m_swapchain != VK_NULL_HANDLE) {
        return;
    }
    m_width = width;
    m_height = height;
    m_needsResize = true;
}

void VulkanRenderer::setElapsedTime(float seconds)
{
    m_elapsedTime = seconds;
}

void VulkanRenderer::setCamera(const shared::Camera2D &camera)
{
    m_camera = camera;
}

shared::Camera2D &VulkanRenderer::camera()
{
    return m_camera;
}

const shared::Camera2D &VulkanRenderer::camera() const
{
    return m_camera;
}

RmlVulkanContextInfo VulkanRenderer::uiContextInfo() const
{
    return RmlVulkanContextInfo{
        .physicalDevice = m_physicalDevice,
        .device = m_device,
        .commandPool = m_commandPool,
        .graphicsQueue = m_graphicsQueue,
        .renderPass = m_renderPass,
        .descriptorSetLayout = m_descriptorSetLayout,
        .whiteTextureSet = m_whiteTexture.descriptorSet,
    };
}

VkExtent2D VulkanRenderer::swapchainExtent() const
{
    return m_swapchainExtent;
}

void VulkanRenderer::setUiRenderCallbacks(std::function<void(VkCommandBuffer, VkExtent2D)> onRender,
                                          std::function<void()> onFlushReleases,
                                          std::function<bool(VkRenderPass)> onRecreatePipeline)
{
    m_onUiRender = std::move(onRender);
    m_onUiFlushReleases = std::move(onFlushReleases);
    m_onUiRecreatePipeline = std::move(onRecreatePipeline);
}

void VulkanRenderer::setScene(const RuntimeScene *scene)
{
    m_scene = scene;
}

void VulkanRenderer::setUseSceneCamera(bool enabled)
{
    m_useSceneCamera = enabled;
}

bool VulkanRenderer::useSceneCamera() const
{
    return m_useSceneCamera;
}

void VulkanRenderer::setResourceManager(ResourceManager *resources)
{
    m_resources = resources;
}

namespace
{

struct TileUvQuad {
    shared::Vec2 uv[4];
};

TileUvQuad computeTileUvs(const shared::TilesetInfo &tileset, std::uint32_t localId, std::uint32_t texWidth, std::uint32_t texHeight, std::uint8_t flipFlags)
{
    TileUvQuad out{};
    if (tileset.columns == 0 || texWidth == 0 || texHeight == 0) {
        return out;
    }

    const std::uint32_t col = localId % tileset.columns;
    const std::uint32_t row = localId / tileset.columns;

    const float px = static_cast<float>(tileset.margin + col * (tileset.tileWidth + tileset.spacing));
    const float py = static_cast<float>(tileset.margin + row * (tileset.tileHeight + tileset.spacing));
    const float invW = 1.0f / static_cast<float>(texWidth);
    const float invH = 1.0f / static_cast<float>(texHeight);

    // inset by half a texel so linear filtering never bleeds into neighboring atlas tiles
    const float insetX = (tileset.tileWidth > 1) ? (0.5f * invW) : 0.0f;
    const float insetY = (tileset.tileHeight > 1) ? (0.5f * invH) : 0.0f;

    const float uLeft = px * invW + insetX;
    const float uRight = (px + static_cast<float>(tileset.tileWidth)) * invW - insetX;
    const float vTop = py * invH + insetY;
    const float vBottom = (py + static_cast<float>(tileset.tileHeight)) * invH - insetY;

    // local quad corners are BL, BR, TR, TL (y points up; texture v=0 is top edge)
    shared::Vec2 corners[4] = {
        {0.0f, 1.0f}, // BL
        {1.0f, 1.0f}, // BR
        {1.0f, 0.0f}, // TR
        {0.0f, 0.0f}, // TL
    };

    const bool flipH = (flipFlags & static_cast<std::uint8_t>(shared::TileFlipFlags::Horizontal)) != 0;
    const bool flipV = (flipFlags & static_cast<std::uint8_t>(shared::TileFlipFlags::Vertical)) != 0;
    const bool flipD = (flipFlags & static_cast<std::uint8_t>(shared::TileFlipFlags::Diagonal)) != 0;

    for (int i = 0; i < 4; ++i) {
        float nu = corners[i].x;
        float nv = corners[i].y;
        // inverse of Tiled's forward transform (V * H * D) maps quad corners back to source UVs
        if (flipH) {
            nu = 1.0f - nu;
        }
        if (flipV) {
            nv = 1.0f - nv;
        }
        if (flipD) {
            std::swap(nu, nv);
        }
        out.uv[i] = {
            uLeft + nu * (uRight - uLeft),
            vTop + nv * (vBottom - vTop),
        };
    }
    return out;
}

} // namespace

void VulkanRenderer::submitSceneSprites(bool deferAdditiveParticles)
{
    m_spriteBatch.begin(m_whiteTexture.descriptorSet, m_graphicsPipeline);
    m_deferredAdditiveParticles.clear();
    if (m_scene == nullptr) {
        return;
    }

    auto packMaterialParams = [this](const std::vector<shared::SpriteShaderParam> &params) {
        SpriteMaterialPushConstants out{};
        out.time = m_elapsedTime;
        constexpr size_t kMaxFloats = 12;
        float packed[kMaxFloats]{};
        size_t cursor = 0;
        for (const auto &param : params) {
            std::visit(
                [&](const auto &v) {
                    using T = std::decay_t<decltype(v)>;
                    if constexpr (std::is_same_v<T, float>) {
                        if (cursor + 1 <= kMaxFloats) {
                            packed[cursor++] = v;
                        } else if (!m_warnedMaterialParamOverflow) {
                            SDL_Log("sprite shader params overflow: truncated beyond 12 floats");
                            m_warnedMaterialParamOverflow = true;
                        }
                    } else if constexpr (std::is_same_v<T, shared::Vec2>) {
                        if (cursor + 2 <= kMaxFloats) {
                            packed[cursor++] = v.x;
                            packed[cursor++] = v.y;
                        } else if (!m_warnedMaterialParamOverflow) {
                            SDL_Log("sprite shader params overflow: truncated beyond 12 floats");
                            m_warnedMaterialParamOverflow = true;
                        }
                    } else if constexpr (std::is_same_v<T, shared::Vec4>) {
                        if (cursor + 4 <= kMaxFloats) {
                            packed[cursor++] = v.x;
                            packed[cursor++] = v.y;
                            packed[cursor++] = v.z;
                            packed[cursor++] = v.w;
                        } else if (!m_warnedMaterialParamOverflow) {
                            SDL_Log("sprite shader params overflow: truncated beyond 12 floats");
                            m_warnedMaterialParamOverflow = true;
                        }
                    }
                },
                param.value);
        }
        for (int i = 0; i < 3; ++i) {
            out.params[i] = {packed[i * 4 + 0], packed[i * 4 + 1], packed[i * 4 + 2], packed[i * 4 + 3]};
        }
        return out;
    };

    struct DrawItem {
        enum class Kind {
            Sprite,
            TileLayer,
            ParticleEmitter,
        };
        Kind kind = Kind::Sprite;
        int layer = 0;
        shared::Mat3 world{1.0f};
        // sprite fields
        shared::Vec2 size{1.0f, 1.0f};
        shared::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
        shared::Vec2 uvMin{0.0f, 0.0f};
        shared::Vec2 uvMax{1.0f, 1.0f};
        bool flipX = false;
        bool flipY = false;
        VkDescriptorSet textureSet = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        bool hasCustomMaterial = false;
        SpriteMaterialPushConstants materialConstants{};
        // tile layer fields
        const shared::TilemapData *tilemap = nullptr;
        const shared::TileLayer *tileLayer = nullptr;
        float pixelsPerUnit = 16.0f;
        shared::TextureFilterOverride textureFilter = shared::TextureFilterOverride::Inherit;
        // particle emitter fields
        const ParticleEmitter2DComponent *emitter = nullptr;
    };

    std::vector<DrawItem> items;
    const auto &registry = m_scene->registry();
    const auto view = registry.view<WorldTransformComponent>();
    for (const entt::entity entity : view) {
        if (!m_scene->isEntityVisibleInHierarchy(entity)) {
            continue;
        }
        const shared::Mat3 &world = view.get<WorldTransformComponent>(entity).world;
        if (const auto *sprite = registry.try_get<SpriteComponent>(entity); sprite != nullptr && sprite->visible) {
            VkDescriptorSet textureSet = m_whiteTexture.descriptorSet;
            uint32_t textureWidth = 0;
            uint32_t textureHeight = 0;
            if (!sprite->texturePath.empty() && m_resources != nullptr) {
                const TextureHandle handle = m_resources->loadTexture(sprite->texturePath);
                if (const TextureResource *res = m_resources->getTexture(handle); res && res->backend) {
                    const auto *tex = static_cast<const VulkanTexture *>(res->backend);
                    if (tex->descriptorSet != VK_NULL_HANDLE) {
                        textureSet = tex->descriptorSet;
                        textureWidth = res->width;
                        textureHeight = res->height;
                    }
                }
            }
            VkPipeline pipeline = m_graphicsPipeline;
            bool hasCustomMaterial = false;
            SpriteMaterialPushConstants materialConstants{};
            if (!sprite->shaderPath.empty() && m_resources != nullptr) {
                std::string shaderError;
                const ShaderHandle shaderHandle = m_resources->loadShader(sprite->shaderPath, &shaderError);
                if (const ShaderResource *shaderRes = m_resources->getShader(shaderHandle); shaderRes && shaderRes->backend) {
                    const auto *custom = static_cast<const VulkanSpritePipeline *>(shaderRes->backend);
                    if (custom->pipeline != VK_NULL_HANDLE) {
                        pipeline = custom->pipeline;
                        hasCustomMaterial = true;
                        materialConstants = packMaterialParams(sprite->shaderParams);
                    }
                } else if (m_failedShaderPaths.insert(sprite->shaderPath).second) {
                    SDL_Log("custom sprite shader '%s' failed (%s); falling back to default shader",
                            sprite->shaderPath.c_str(),
                            shaderError.empty() ? "unknown error" : shaderError.c_str());
                }
            }
            const SpriteSheetUvRect resolvedUv =
                resolveSpriteUvRect(sprite->uvMin, sprite->uvMax, sprite->useAtlas, sprite->atlasRegion, textureWidth, textureHeight);
            DrawItem item;
            item.kind = DrawItem::Kind::Sprite;
            item.layer = sprite->layer;
            item.world = world;
            item.size = sprite->size;
            item.color = sprite->color;
            item.uvMin = resolvedUv.uvMin;
            item.uvMax = resolvedUv.uvMax;
            item.flipX = sprite->flipX;
            item.flipY = sprite->flipY;
            item.textureSet = textureSet;
            item.pipeline = pipeline;
            item.hasCustomMaterial = hasCustomMaterial;
            item.materialConstants = materialConstants;
            items.push_back(item);
        }

        if (const auto *tilemap = registry.try_get<TilemapComponent>(entity);
            tilemap != nullptr && tilemap->visible && !tilemap->mapPath.empty() && m_resources != nullptr) {
            const TilemapHandle handle = m_resources->loadTilemap(tilemap->mapPath);
            const TilemapResource *res = m_resources->getTilemap(handle);
            if (res == nullptr) {
                continue;
            }
            const float ppu = res->data.resolvePixelsPerUnit(tilemap->pixelsPerUnit);
            for (const auto &tileLayer : res->data.tileLayers) {
                if (!tileLayer.visible) {
                    continue;
                }
                DrawItem item;
                item.kind = DrawItem::Kind::TileLayer;
                item.layer = tilemap->baseLayer + tileLayer.sortOrder;
                item.world = world;
                item.color = {tilemap->tint.x, tilemap->tint.y, tilemap->tint.z, tilemap->tint.w * tileLayer.opacity};
                item.tilemap = &res->data;
                item.tileLayer = &tileLayer;
                item.pixelsPerUnit = ppu;
                item.textureFilter = tilemap->textureFilter;
                items.push_back(item);
            }
        }

        if (const auto *emitter = registry.try_get<ParticleEmitter2DComponent>(entity); emitter != nullptr && !emitter->particles.empty()) {
            VkDescriptorSet textureSet = m_whiteTexture.descriptorSet;
            if (!emitter->texturePath.empty() && m_resources != nullptr) {
                const TextureHandle texHandle = m_resources->loadTexture(emitter->texturePath);
                if (const TextureResource *texRes = m_resources->getTexture(texHandle); texRes && texRes->backend) {
                    const auto *tex = static_cast<const VulkanTexture *>(texRes->backend);
                    if (tex->descriptorSet != VK_NULL_HANDLE) {
                        textureSet = tex->descriptorSet;
                    }
                }
            }
            if (deferAdditiveParticles && emitter->additive) {
                m_deferredAdditiveParticles.push_back(DeferredParticleDraw{world, textureSet, emitter});
                continue;
            }
            DrawItem item;
            item.kind = DrawItem::Kind::ParticleEmitter;
            item.layer = emitter->layer;
            item.world = world;
            item.textureSet = textureSet;
            item.pipeline = (emitter->additive && m_additiveGraphicsPipeline != VK_NULL_HANDLE) ? m_additiveGraphicsPipeline : m_graphicsPipeline;
            item.emitter = emitter;
            items.push_back(item);
        }
    }

    std::stable_sort(items.begin(), items.end(), [](const DrawItem &a, const DrawItem &b) {
        return a.layer < b.layer;
    });

    for (const auto &item : items) {
        if (item.kind == DrawItem::Kind::Sprite) {
            const float halfW = item.size.x * 0.5f;
            const float halfH = item.size.y * 0.5f;
            const shared::Vec2 localCorners[4] = {
                {-halfW, -halfH},
                {halfW, -halfH},
                {halfW, halfH},
                {-halfW, halfH},
            };
            const float u0 = item.flipX ? item.uvMax.x : item.uvMin.x;
            const float u1 = item.flipX ? item.uvMin.x : item.uvMax.x;
            // y points up in world space while texture v=0 is the top edge
            const float v0 = item.flipY ? item.uvMin.y : item.uvMax.y;
            const float v1 = item.flipY ? item.uvMax.y : item.uvMin.y;
            const shared::Vec2 uvs[4] = {
                {u0, v0},
                {u1, v0},
                {u1, v1},
                {u0, v1},
            };

            SpriteVertex vertices[4];
            for (int i = 0; i < 4; ++i) {
                const float lx = localCorners[i].x;
                const float ly = localCorners[i].y;
                vertices[i].pos = {
                    item.world[0][0] * lx + item.world[1][0] * ly + item.world[2][0],
                    item.world[0][1] * lx + item.world[1][1] * ly + item.world[2][1],
                };
                vertices[i].uv = uvs[i];
                vertices[i].color = item.color;
            }
            if (!m_spriteBatch.drawQuadVertices(vertices, item.textureSet, item.pipeline, item.hasCustomMaterial ? &item.materialConstants : nullptr)) {
                break;
            }
            continue;
        }

        if (item.kind == DrawItem::Kind::ParticleEmitter) {
            if (!emitParticleEmitterQuads(m_spriteBatch, *item.emitter, item.world, item.textureSet, item.pipeline)) {
                break;
            }
            continue;
        }

        const auto &map = *item.tilemap;
        const auto &layer = *item.tileLayer;
        if (layer.width == 0 || layer.height == 0 || item.pixelsPerUnit <= 0.0f) {
            continue;
        }

        // resolve tileset GPU textures once per layer
        struct ResolvedTileset {
            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
            std::uint32_t texWidth = 0;
            std::uint32_t texHeight = 0;
        };
        std::vector<ResolvedTileset> resolvedTilesets(map.tilesets.size());
        for (std::size_t i = 0; i < map.tilesets.size(); ++i) {
            if (map.tilesets[i].texturePath.empty()) {
                continue;
            }
            const TextureHandle texHandle = m_resources->loadTexture(map.tilesets[i].texturePath, nullptr, item.textureFilter);
            if (const TextureResource *texRes = m_resources->getTexture(texHandle); texRes && texRes->backend) {
                const auto *tex = static_cast<const VulkanTexture *>(texRes->backend);
                resolvedTilesets[i].descriptorSet = tex->descriptorSet;
                resolvedTilesets[i].texWidth = texRes->width;
                resolvedTilesets[i].texHeight = texRes->height;
            }
        }

        const float invPpu = 1.0f / item.pixelsPerUnit;
        const float tileW = static_cast<float>(map.tileWidth) * invPpu;
        const float tileH = static_cast<float>(map.tileHeight) * invPpu;
        const float offX = layer.offset.x * invPpu;
        const float offY = -layer.offset.y * invPpu;

        bool batchFull = false;
        for (std::uint32_t ty = 0; ty < layer.height && !batchFull; ++ty) {
            for (std::uint32_t tx = 0; tx < layer.width; ++tx) {
                const auto &cell = layer.cells[static_cast<std::size_t>(ty) * layer.width + tx];
                if (cell.tilesetIndex < 0 || static_cast<std::size_t>(cell.tilesetIndex) >= map.tilesets.size()) {
                    continue;
                }
                const auto &rt = resolvedTilesets[static_cast<std::size_t>(cell.tilesetIndex)];
                if (rt.descriptorSet == VK_NULL_HANDLE) {
                    continue;
                }

                const auto &ts = map.tilesets[static_cast<std::size_t>(cell.tilesetIndex)];
                const float drawW = static_cast<float>(ts.tileWidth) * invPpu;
                const float drawH = static_cast<float>(ts.tileHeight) * invPpu;

                // map top-left sits at entity local (0, 0), descending downward in y-up world space
                const float x0 = offX + static_cast<float>(tx) * tileW;
                const float yBottom = offY - static_cast<float>(ty + 1) * tileH;
                const float x1 = x0 + drawW;
                const float yTop = yBottom + drawH;

                const shared::Vec2 localCorners[4] = {
                    {x0, yBottom},
                    {x1, yBottom},
                    {x1, yTop},
                    {x0, yTop},
                };
                const TileUvQuad uvs = computeTileUvs(ts, cell.localId, rt.texWidth, rt.texHeight, cell.flipFlags);

                SpriteVertex vertices[4];
                for (int i = 0; i < 4; ++i) {
                    const float lx = localCorners[i].x;
                    const float ly = localCorners[i].y;
                    vertices[i].pos = {
                        item.world[0][0] * lx + item.world[1][0] * ly + item.world[2][0],
                        item.world[0][1] * lx + item.world[1][1] * ly + item.world[2][1],
                    };
                    vertices[i].uv = uvs.uv[i];
                    vertices[i].color = item.color;
                }
                if (!m_spriteBatch.drawQuadVertices(vertices, rt.descriptorSet)) {
                    batchFull = true;
                    break;
                }
            }
        }
        if (batchFull) {
            break;
        }
    }
}

void VulkanRenderer::clearOverlays()
{
    m_overlayLines.clear();
    m_overlayQuads.clear();
    m_overlayTriangles.clear();
}

void VulkanRenderer::addOverlayLine(shared::Vec2 start, shared::Vec2 end, float thickness, shared::Vec4 color)
{
    m_overlayLines.push_back(OverlayLine{start, end, thickness, color});
}

void VulkanRenderer::addOverlayQuad(shared::Vec2 center, shared::Vec2 size, float rotation, shared::Vec4 color)
{
    m_overlayQuads.push_back(OverlayQuad{center, size, rotation, color});
}

void VulkanRenderer::addOverlayTriangle(shared::Vec2 p0, shared::Vec2 p1, shared::Vec2 p2, shared::Vec4 color)
{
    m_overlayTriangles.push_back(OverlayTriangle{p0, p1, p2, color});
}

shared::Camera2D VulkanRenderer::resolveActiveCamera() const
{
    shared::Camera2D activeCamera = m_camera;
    if (m_useSceneCamera && m_scene != nullptr) {
        const float w = static_cast<float>(m_swapchainExtent.width > 0 ? m_swapchainExtent.width : m_width);
        const float h = static_cast<float>(m_swapchainExtent.height > 0 ? m_swapchainExtent.height : m_height);
        if (w > 0.0f && h > 0.0f) {
            if (const auto primaryCamera = m_scene->buildPrimaryCamera(w, h)) {
                activeCamera = *primaryCamera;
            }
        }
    }
    return activeCamera;
}

void VulkanRenderer::submitOverlays()
{
    if (m_whiteTexture.descriptorSet == VK_NULL_HANDLE) {
        return;
    }

    // draw filled triangles first so outlines always sit crisply on top
    for (const auto &tri : m_overlayTriangles) {
        const SpriteVertex vertices[4] = {
            {tri.p0, {0.0f, 0.0f}, tri.color},
            {tri.p1, {1.0f, 0.0f}, tri.color},
            {tri.p2, {1.0f, 1.0f}, tri.color},
            {tri.p2, {1.0f, 1.0f}, tri.color},
        };
        if (!m_spriteBatch.drawQuadVertices(vertices, m_whiteTexture.descriptorSet)) {
            return;
        }
    }

    for (const auto &line : m_overlayLines) {
        const shared::Vec2 delta = line.end - line.start;
        const float length = std::hypot(delta.x, delta.y);
        if (length < 1e-6f) {
            continue;
        }
        const float halfThickness = line.thickness * 0.5f;
        const shared::Vec2 normal{-delta.y / length * halfThickness, delta.x / length * halfThickness};
        const SpriteVertex vertices[4] = {
            {line.start - normal, {0.0f, 0.0f}, line.color},
            {line.end - normal, {1.0f, 0.0f}, line.color},
            {line.end + normal, {1.0f, 1.0f}, line.color},
            {line.start + normal, {0.0f, 1.0f}, line.color},
        };
        if (!m_spriteBatch.drawQuadVertices(vertices, m_whiteTexture.descriptorSet)) {
            return;
        }
    }

    for (const auto &quad : m_overlayQuads) {
        SpriteQuadParams params{};
        params.position = quad.center;
        params.size = quad.size;
        params.rotation = quad.rotation;
        params.color = quad.color;
        params.textureSet = m_whiteTexture.descriptorSet;
        if (!m_spriteBatch.drawQuad(params)) {
            return;
        }
    }
}

void VulkanRenderer::submitDeferredAdditiveParticles()
{
    if (m_deferredAdditiveParticles.empty()) {
        return;
    }
    const VkPipeline pipeline = (m_additiveGraphicsPipeline != VK_NULL_HANDLE) ? m_additiveGraphicsPipeline : m_graphicsPipeline;
    for (const auto &entry : m_deferredAdditiveParticles) {
        if (!emitParticleEmitterQuads(m_spriteBatch, *entry.emitter, entry.world, entry.textureSet, pipeline)) {
            break;
        }
    }
}

void VulkanRenderer::recordLightmapPass(const shared::Mat4 &viewProj)
{
    if (m_scene == nullptr || m_lightmapRenderPass == VK_NULL_HANDLE || m_lightmapFramebuffer == VK_NULL_HANDLE) {
        return;
    }

    const shared::Vec4 ambient = computeEffectiveAmbient(*m_scene);
    VkClearValue clearValues[2]{};
    clearValues[0].color = {{ambient.x, ambient.y, ambient.z, 1.0f}};
    clearValues[1].depthStencil = {1.0f, 0};

    VkRenderPassBeginInfo rpInfo{};
    rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rpInfo.renderPass = m_lightmapRenderPass;
    rpInfo.framebuffer = m_lightmapFramebuffer;
    rpInfo.renderArea.offset = {0, 0};
    rpInfo.renderArea.extent = m_lightmapExtent;
    rpInfo.clearValueCount = (m_stencilFormat != VK_FORMAT_UNDEFINED) ? 2u : 1u;
    rpInfo.pClearValues = clearValues;

    vkCmdBeginRenderPass(m_commandBuffer, &rpInfo, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(m_lightmapExtent.width);
    viewport.height = static_cast<float>(m_lightmapExtent.height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(m_commandBuffer, 0, 1, &viewport);

    const VkRect2D fullScissor{{0, 0}, m_lightmapExtent};
    vkCmdSetScissor(m_commandBuffer, 0, 1, &fullScissor);

    const SpritePushConstants pc{viewProj};
    vkCmdPushConstants(m_commandBuffer, m_lightPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);

    // collect world-space occluder edge lists once for all shadow-casting lights
    struct CachedOccluder {
        WorldAabb2D aabb{};
        std::vector<ShadowEdge2D> edges;
    };
    std::vector<CachedOccluder> occluders;

    const auto &registry = m_scene->registry();
    const auto lightView = registry.view<WorldTransformComponent, PointLight2DComponent>();
    bool hasAnyShadowLight = false;
    for (const entt::entity entity : lightView) {
        const auto &light = lightView.get<PointLight2DComponent>(entity);
        if (light.enabled && m_scene->isEntityEnabledInHierarchy(entity) && light.castShadows && light.radius > 0.0f && light.intensity > 0.0f) {
            hasAnyShadowLight = true;
            break;
        }
    }

    if (hasAnyShadowLight && m_shadowVolumePipeline != VK_NULL_HANDLE && m_lightStenciledPipeline != VK_NULL_HANDLE) {
        const auto occView = registry.view<WorldTransformComponent, LightOccluder2DComponent>();
        for (const entt::entity entity : occView) {
            const auto &occluder = occView.get<LightOccluder2DComponent>(entity);
            if (!occluder.enabled || !m_scene->isEntityEnabledInHierarchy(entity)) {
                continue;
            }
            CachedOccluder cached;
            extractOccluderEdges(occluder, occView.get<WorldTransformComponent>(entity).world, cached.edges);
            if (cached.edges.empty()) {
                continue;
            }
            cached.aabb = computeEdgesAabb(cached.edges);
            occluders.push_back(std::move(cached));
        }

        if (m_resources != nullptr) {
            const auto tilemapView = registry.view<WorldTransformComponent, TilemapComponent>();
            std::vector<std::vector<ShadowEdge2D>> groups;
            for (const entt::entity entity : tilemapView) {
                const auto &tilemap = tilemapView.get<TilemapComponent>(entity);
                if (!tilemap.visible || !m_scene->isEntityVisibleInHierarchy(entity) || tilemap.mapPath.empty()) {
                    continue;
                }
                const TilemapHandle handle = m_resources->loadTilemap(tilemap.mapPath);
                const TilemapResource *res = m_resources->getTilemap(handle);
                if (res == nullptr) {
                    continue;
                }
                groups.clear();
                extractTilemapOccluderEdgeGroups(res->data, tilemap.pixelsPerUnit, tilemapView.get<WorldTransformComponent>(entity).world, groups);
                for (auto &edgeGroup : groups) {
                    CachedOccluder cached;
                    cached.aabb = computeEdgesAabb(edgeGroup);
                    cached.edges = std::move(edgeGroup);
                    occluders.push_back(std::move(cached));
                }
            }
        }
    }

    auto computeLightScissor = [&](shared::Vec2 center, float radius) -> VkRect2D {
        const shared::Vec2 corners[4] = {
            {center.x - radius, center.y - radius},
            {center.x + radius, center.y - radius},
            {center.x + radius, center.y + radius},
            {center.x - radius, center.y + radius},
        };
        float minX = viewport.width;
        float minY = viewport.height;
        float maxX = 0.0f;
        float maxY = 0.0f;
        for (const auto &c : corners) {
            const shared::Vec4 clip = viewProj * shared::Vec4{c.x, c.y, 0.0f, 1.0f};
            if (std::abs(clip.w) < 1e-6f) {
                return fullScissor;
            }
            const float ndcX = clip.x / clip.w;
            const float ndcY = clip.y / clip.w;
            const float sx = (ndcX * 0.5f + 0.5f) * viewport.width;
            const float sy = (ndcY * 0.5f + 0.5f) * viewport.height;
            minX = std::min(minX, sx);
            minY = std::min(minY, sy);
            maxX = std::max(maxX, sx);
            maxY = std::max(maxY, sy);
        }
        const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(minX)), 0, static_cast<int32_t>(m_lightmapExtent.width));
        const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(minY)), 0, static_cast<int32_t>(m_lightmapExtent.height));
        const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil(maxX)), 0, static_cast<int32_t>(m_lightmapExtent.width));
        const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil(maxY)), 0, static_cast<int32_t>(m_lightmapExtent.height));
        if (x1 <= x0 || y1 <= y0) {
            return VkRect2D{{0, 0}, {0, 0}};
        }
        return VkRect2D{{x0, y0}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
    };

    std::vector<SpriteVertex> lightVerts;
    std::vector<shared::Vec2> shadowVerts;
    struct LightDrawEntry {
        uint32_t firstLightVertex = 0;
        uint32_t firstShadowVertex = 0;
        uint32_t shadowVertexCount = 0;
        VkRect2D scissor{};
        bool shadowed = false;
    };
    std::vector<LightDrawEntry> entries;

    for (const entt::entity entity : lightView) {
        const auto &light = lightView.get<PointLight2DComponent>(entity);
        if (!light.enabled || !m_scene->isEntityEnabledInHierarchy(entity) || light.radius <= 0.0f || light.intensity <= 0.0f) {
            continue;
        }
        const auto &world = lightView.get<WorldTransformComponent>(entity).world;
        const shared::Vec2 center{world[2][0], world[2][1]};
        const VkRect2D scissor = computeLightScissor(center, light.radius);
        if (scissor.extent.width == 0 || scissor.extent.height == 0) {
            continue;
        }

        LightDrawEntry entry;
        entry.scissor = scissor;
        entry.firstLightVertex = static_cast<uint32_t>(lightVerts.size());

        const shared::Vec4 packedColor{
            light.color.x * light.intensity,
            light.color.y * light.intensity,
            light.color.z * light.intensity,
            std::max(light.falloff, 0.01f),
        };
        const float r = light.radius;
        const SpriteVertex bl{{center.x - r, center.y - r}, {-1.0f, -1.0f}, packedColor};
        const SpriteVertex br{{center.x + r, center.y - r}, {1.0f, -1.0f}, packedColor};
        const SpriteVertex tr{{center.x + r, center.y + r}, {1.0f, 1.0f}, packedColor};
        const SpriteVertex tl{{center.x - r, center.y + r}, {-1.0f, 1.0f}, packedColor};
        lightVerts.push_back(bl);
        lightVerts.push_back(br);
        lightVerts.push_back(tr);
        lightVerts.push_back(tr);
        lightVerts.push_back(tl);
        lightVerts.push_back(bl);

        if (light.castShadows && !occluders.empty() && m_shadowVolumePipeline != VK_NULL_HANDLE && m_lightStenciledPipeline != VK_NULL_HANDLE) {
            const WorldAabb2D lightAabb = computeLightAabb(center, light.radius);
            entry.firstShadowVertex = static_cast<uint32_t>(shadowVerts.size());
            for (const auto &occ : occluders) {
                if (!aabbOverlaps(lightAabb, occ.aabb)) {
                    continue;
                }
                buildShadowVolumeTriangles(center, light.radius, occ.edges, shadowVerts);
            }
            entry.shadowVertexCount = static_cast<uint32_t>(shadowVerts.size()) - entry.firstShadowVertex;
            entry.shadowed = entry.shadowVertexCount > 0;
        }
        entries.push_back(entry);
    }

    if (entries.empty()) {
        vkCmdEndRenderPass(m_commandBuffer);
        return;
    }

    const VkDeviceSize lightBytes = static_cast<VkDeviceSize>(lightVerts.size()) * sizeof(SpriteVertex);
    if (m_lightVertexBuffer.buffer == VK_NULL_HANDLE || m_lightVertexBuffer.size < lightBytes) {
        destroyBuffer(m_device, m_lightVertexBuffer);
        const VkDeviceSize allocSize = std::max<VkDeviceSize>(lightBytes, 64 * 6 * sizeof(SpriteVertex));
        if (!createVertexBuffer(m_physicalDevice, m_device, allocSize, true, m_lightVertexBuffer)) {
            vkCmdEndRenderPass(m_commandBuffer);
            return;
        }
    }
    if (!uploadBufferData(m_device, m_lightVertexBuffer, lightVerts.data(), lightBytes)) {
        vkCmdEndRenderPass(m_commandBuffer);
        return;
    }

    if (!shadowVerts.empty()) {
        const VkDeviceSize shadowBytes = static_cast<VkDeviceSize>(shadowVerts.size()) * sizeof(shared::Vec2);
        if (m_shadowVertexBuffer.buffer == VK_NULL_HANDLE || m_shadowVertexBuffer.size < shadowBytes) {
            destroyBuffer(m_device, m_shadowVertexBuffer);
            const VkDeviceSize allocSize = std::max<VkDeviceSize>(shadowBytes, 1024 * sizeof(shared::Vec2));
            if (!createVertexBuffer(m_physicalDevice, m_device, allocSize, true, m_shadowVertexBuffer)) {
                vkCmdEndRenderPass(m_commandBuffer);
                return;
            }
        }
        if (!uploadBufferData(m_device, m_shadowVertexBuffer, shadowVerts.data(), shadowBytes)) {
            vkCmdEndRenderPass(m_commandBuffer);
            return;
        }
    }

    const VkDeviceSize zeroOffset = 0;
    for (const auto &entry : entries) {
        vkCmdSetScissor(m_commandBuffer, 0, 1, &entry.scissor);

        if (entry.shadowed) {
            VkClearAttachment clearStencil{};
            clearStencil.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
            clearStencil.clearValue.depthStencil.stencil = 0;
            VkClearRect clearRect{};
            clearRect.rect = entry.scissor;
            clearRect.baseArrayLayer = 0;
            clearRect.layerCount = 1;
            vkCmdClearAttachments(m_commandBuffer, 1, &clearStencil, 1, &clearRect);

            vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowVolumePipeline);
            vkCmdBindVertexBuffers(m_commandBuffer, 0, 1, &m_shadowVertexBuffer.buffer, &zeroOffset);
            vkCmdDraw(m_commandBuffer, entry.shadowVertexCount, 1, entry.firstShadowVertex, 0);

            vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_lightStenciledPipeline);
        } else {
            vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_lightPipeline);
        }

        vkCmdBindVertexBuffers(m_commandBuffer, 0, 1, &m_lightVertexBuffer.buffer, &zeroOffset);
        vkCmdDraw(m_commandBuffer, 6, 1, entry.firstLightVertex, 0);
    }

    vkCmdEndRenderPass(m_commandBuffer);
}

void VulkanRenderer::recordFrameCommands(uint32_t imageIndex)
{
    vkResetCommandBuffer(m_commandBuffer, 0);

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(m_commandBuffer, &beginInfo);

    shared::Camera2D activeCamera = m_camera;
    const float viewW = static_cast<float>(m_swapchainExtent.width);
    const float viewH = static_cast<float>(m_swapchainExtent.height);
    if (m_useSceneCamera && m_scene != nullptr) {
        if (const auto primaryCamera = m_scene->buildPrimaryCamera(viewW, viewH)) {
            activeCamera = *primaryCamera;
        }
    }

    shared::Mat4 proj = activeCamera.projectionMatrix();
    proj[1][1] *= -1.0f; // vulkan clip space has y pointing down
    const shared::Mat4 viewProj = proj * activeCamera.viewMatrix();

    const bool lightingActive = (m_scene != nullptr && m_scene->lightingEnabled() && m_lightmapFramebuffer != VK_NULL_HANDLE
                                 && m_lightmapCompositePipeline != VK_NULL_HANDLE && m_lightmapDescriptorSet != VK_NULL_HANDLE);
    if (lightingActive) {
        recordLightmapPass(viewProj);
    }

    VkClearValue clearColor{};
    clearColor.color = {{0.11f, 0.16f, 0.24f, 1.0f}};

    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = m_renderPass;
    renderPassInfo.framebuffer = m_framebuffers[imageIndex];
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = m_swapchainExtent;
    renderPassInfo.clearValueCount = 1;
    renderPassInfo.pClearValues = &clearColor;

    vkCmdBeginRenderPass(m_commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_graphicsPipeline);

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = viewW;
    viewport.height = viewH;
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(m_commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = m_swapchainExtent;
    vkCmdSetScissor(m_commandBuffer, 0, 1, &scissor);

    const SpritePushConstants pushConstants{viewProj};
    vkCmdPushConstants(m_commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pushConstants), &pushConstants);

    submitSceneSprites(lightingActive);
    if (lightingActive) {
        m_spriteBatch.flush(m_device, m_commandBuffer, m_pipelineLayout);

        vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_lightmapCompositePipeline);
        vkCmdBindDescriptorSets(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_lightmapCompositeLayout, 0, 1, &m_lightmapDescriptorSet, 0, nullptr);
        vkCmdDraw(m_commandBuffer, 3, 1, 0, 0);

        vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_graphicsPipeline);
        vkCmdPushConstants(m_commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pushConstants), &pushConstants);
        submitDeferredAdditiveParticles();
        submitOverlays();
        m_spriteBatch.flush(m_device, m_commandBuffer, m_pipelineLayout);
    } else {
        submitOverlays();
        m_spriteBatch.flush(m_device, m_commandBuffer, m_pipelineLayout);
    }

    if (m_onUiRender) {
        m_onUiRender(m_commandBuffer, m_swapchainExtent);
    }
    vkCmdEndRenderPass(m_commandBuffer);

    vkEndCommandBuffer(m_commandBuffer);
}

void VulkanRenderer::submitAndPresent(uint32_t imageIndex)
{
    if (imageIndex >= m_renderFinishedSemaphores.size()) {
        return;
    }
    const VkSemaphore renderFinished = m_renderFinishedSemaphores[imageIndex];

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &m_imageAvailable;
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &m_commandBuffer;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &renderFinished;

    if (vkQueueSubmit(m_graphicsQueue, 1, &submitInfo, m_inFlight) != VK_SUCCESS) {
        return;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &renderFinished;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &m_swapchain;
    presentInfo.pImageIndices = &imageIndex;

    const VkResult presentResult = vkQueuePresentKHR(m_presentQueue, &presentInfo);
    if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR) {
        m_needsResize = true;
    }
}

void VulkanRenderer::drawFrame()
{
    if (m_device == VK_NULL_HANDLE || m_swapchain == VK_NULL_HANDLE) {
        return;
    }

    if (m_needsResize) {
        if (!recreateSwapchain()) {
            return;
        }
        m_needsResize = false;
    }

    vkWaitForFences(m_device, 1, &m_inFlight, VK_TRUE, UINT64_MAX);
    if (m_onUiFlushReleases) {
        m_onUiFlushReleases();
    }
    ensureLightmapResources();

    uint32_t imageIndex = 0;
    const VkResult acquireResult = vkAcquireNextImageKHR(m_device, m_swapchain, UINT64_MAX, m_imageAvailable, VK_NULL_HANDLE, &imageIndex);

    if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR) {
        m_needsResize = !recreateSwapchain();
        return;
    }
    if (acquireResult == VK_SUBOPTIMAL_KHR) {
        m_needsResize = true;
    } else if (acquireResult != VK_SUCCESS) {
        return;
    }

    vkResetFences(m_device, 1, &m_inFlight);
    recordFrameCommands(imageIndex);
    submitAndPresent(imageIndex);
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
    destroyRenderFinishedSemaphores();
    if (m_imageAvailable != VK_NULL_HANDLE) {
        vkDestroySemaphore(m_device, m_imageAvailable, nullptr);
        m_imageAvailable = VK_NULL_HANDLE;
    }
    m_spriteBatch.shutdown(m_device);
    destroyBuffer(m_device, m_shadowVertexBuffer);
    destroyBuffer(m_device, m_lightVertexBuffer);
    destroyLightmapResources();
    if (m_lightmapSampler != VK_NULL_HANDLE) {
        vkDestroySampler(m_device, m_lightmapSampler, nullptr);
        m_lightmapSampler = VK_NULL_HANDLE;
    }
    m_lightmapDescriptorSet = VK_NULL_HANDLE;
    destroyTexture(m_device, m_whiteTexture);

    if (m_descriptorPool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr);
        m_descriptorPool = VK_NULL_HANDLE;
    }
    if (m_commandPool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(m_device, m_commandPool, nullptr);
        m_commandPool = VK_NULL_HANDLE;
        m_commandBuffer = VK_NULL_HANDLE;
    }

    destroySwapchain();

    for (VulkanSpritePipeline *entry : m_customPipelines) {
        if (m_device != VK_NULL_HANDLE && entry->pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, entry->pipeline, nullptr);
        }
        delete entry;
    }
    m_customPipelines.clear();
    m_failedShaderPaths.clear();

    if (m_lightmapCompositePipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_device, m_lightmapCompositePipeline, nullptr);
        m_lightmapCompositePipeline = VK_NULL_HANDLE;
    }
    if (m_lightmapCompositeLayout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(m_device, m_lightmapCompositeLayout, nullptr);
        m_lightmapCompositeLayout = VK_NULL_HANDLE;
    }
    if (m_additiveGraphicsPipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_device, m_additiveGraphicsPipeline, nullptr);
        m_additiveGraphicsPipeline = VK_NULL_HANDLE;
    }
    if (m_graphicsPipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(m_device, m_graphicsPipeline, nullptr);
        m_graphicsPipeline = VK_NULL_HANDLE;
    }
    if (m_pipelineLayout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
        m_pipelineLayout = VK_NULL_HANDLE;
    }
    if (m_descriptorSetLayout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(m_device, m_descriptorSetLayout, nullptr);
        m_descriptorSetLayout = VK_NULL_HANDLE;
    }
    if (m_renderPass != VK_NULL_HANDLE) {
        vkDestroyRenderPass(m_device, m_renderPass, nullptr);
        m_renderPass = VK_NULL_HANDLE;
    }

    if (m_device != VK_NULL_HANDLE) {
        vkDestroyDevice(m_device, nullptr);
        m_device = VK_NULL_HANDLE;
    }
    if (m_surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
    }
    if (m_debugMessenger != VK_NULL_HANDLE) {
        auto destroyFn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(m_instance, "vkDestroyDebugUtilsMessengerEXT"));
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
