// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/input.hpp"
#include "kaira/runtime/ui_context.hpp"
#include "rmlui_vulkan_backend.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string_view>

namespace Rml
{
class Context;
}

namespace kaira::runtime
{

/// internal lifecycle and event forwarding hooks for `UiContext`
struct UiContextInternal {
    static bool init(UiContext &ui, const RmlVulkanContextInfo &info, uint32_t width, uint32_t height);
    /// initializes a headless RmlUi context without Vulkan for unit tests
    static bool initHeadless(UiContext &ui, uint32_t width, uint32_t height);
    static Rml::Context *rawContext(UiContext &ui);
    static bool recreatePipeline(UiContext &ui, VkRenderPass renderPass);
    static void shutdown(UiContext &ui);
    static void resize(UiContext &ui, uint32_t width, uint32_t height);
    static void setDpRatio(UiContext &ui, float dpRatio);
    static void update(UiContext &ui);
    static void render(UiContext &ui, VkCommandBuffer commandBuffer, VkExtent2D extent);
    static void flushDeferredReleases(UiContext &ui);

    static void onKey(UiContext &ui, KeyCode key, bool down, int modifiers);
    static void onTextInput(UiContext &ui, std::string_view utf8Text);
    static void onMouseMove(UiContext &ui, float x, float y, int modifiers);
    static void onMouseButton(UiContext &ui, MouseButton button, bool down, float x, float y, int modifiers);
    static void onMouseWheel(UiContext &ui, float deltaX, float deltaY, int modifiers);
    static void onFocusLost(UiContext &ui);
};

} // namespace kaira::runtime
