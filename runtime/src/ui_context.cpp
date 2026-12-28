// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/ui_context.hpp"

#include "rmlui_input.hpp"
#include "rmlui_system_interface.hpp"
#include "rmlui_vulkan_backend.hpp"
#include "ui_context_internal.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace kaira::runtime
{

namespace
{

int g_rmlRefCount = 0;
RmlSystemInterface *g_systemInterface = nullptr;

} // namespace

struct UiContext::Impl {
    RmlVulkanRenderInterface renderInterface;
    RmlSystemInterface systemInterface;
    Rml::Context *context = nullptr;
    bool initialized = false;
    uint64_t nextDocumentId = 1;
    uint32_t nextContextId = 1;
    std::unordered_map<uint64_t, Rml::ElementDocument *> documents;
};

namespace
{
struct ActiveInterfaces {
    Rml::RenderInterface *render = nullptr;
    Rml::SystemInterface *system = nullptr;
};
std::vector<ActiveInterfaces> g_activeContexts;
} // namespace

UiContext::UiContext()
    : m_impl(std::make_unique<Impl>())
{
}

UiContext::~UiContext()
{
    UiContextInternal::shutdown(*this);
}

bool UiContext::isInitialized() const
{
    return m_impl->initialized;
}

UiDocumentHandle UiContext::loadDocumentFromFile(const std::string &path)
{
    if (!m_impl->initialized || m_impl->context == nullptr || path.empty()) {
        return {};
    }

    Rml::ElementDocument *doc = m_impl->context->LoadDocument(path);
    if (doc == nullptr) {
        return {};
    }

    doc->Show();
    const uint64_t id = m_impl->nextDocumentId++;
    m_impl->documents.emplace(id, doc);
    return UiDocumentHandle{id};
}

UiDocumentHandle UiContext::loadDocumentFromMemory(std::string_view rml, std::string_view sourceUrl)
{
    if (!m_impl->initialized || m_impl->context == nullptr || rml.empty()) {
        return {};
    }

    const Rml::String content(rml.data(), rml.size());
    const Rml::String url(sourceUrl.data(), sourceUrl.size());
    Rml::ElementDocument *doc = m_impl->context->LoadDocumentFromMemory(content, url);
    if (doc == nullptr) {
        return {};
    }

    doc->Show();
    const uint64_t id = m_impl->nextDocumentId++;
    m_impl->documents.emplace(id, doc);
    return UiDocumentHandle{id};
}

bool UiContext::unloadDocument(UiDocumentHandle handle)
{
    if (!handle.isValid() || m_impl->context == nullptr) {
        return false;
    }

    const auto it = m_impl->documents.find(handle.id);
    if (it == m_impl->documents.end()) {
        return false;
    }

    if (it->second != nullptr) {
        it->second->Close();
    }
    m_impl->documents.erase(it);
    return true;
}

bool UiContext::setDocumentVisible(UiDocumentHandle handle, bool visible)
{
    if (!handle.isValid() || m_impl->context == nullptr) {
        return false;
    }

    const auto it = m_impl->documents.find(handle.id);
    if (it == m_impl->documents.end() || it->second == nullptr) {
        return false;
    }

    if (visible) {
        it->second->Show();
    } else {
        it->second->Hide();
    }
    return true;
}

void UiContext::clearDocuments()
{
    if (m_impl->context == nullptr) {
        m_impl->documents.clear();
        return;
    }

    for (auto &[id, doc] : m_impl->documents) {
        if (doc != nullptr) {
            doc->Close();
        }
    }
    m_impl->documents.clear();
}

bool UiContext::loadFontFaceFromMemory(std::span<const uint8_t> data, std::string_view family, bool fallbackFace)
{
    if (!m_impl->initialized || data.empty() || family.empty()) {
        return false;
    }
    const Rml::String familyName(family.data(), family.size());
    return Rml::LoadFontFace(Rml::Span<const Rml::byte>(data.data(), data.size()),
                             familyName,
                             Rml::Style::FontStyle::Normal,
                             Rml::Style::FontWeight::Auto,
                             fallbackFace);
}

bool UiContext::loadFontFaceFromFile(const std::string &path, bool fallbackFace)
{
    if (!m_impl->initialized || path.empty()) {
        return false;
    }
    return Rml::LoadFontFace(path, fallbackFace);
}

bool UiContextInternal::init(UiContext &ui, const RmlVulkanContextInfo &info, uint32_t width, uint32_t height)
{
    if (ui.m_impl->initialized) {
        return true;
    }

    if (!ui.m_impl->renderInterface.init(info)) {
        return false;
    }

    if (g_rmlRefCount == 0) {
        g_systemInterface = &ui.m_impl->systemInterface;
        Rml::SetSystemInterface(g_systemInterface);
        Rml::SetRenderInterface(&ui.m_impl->renderInterface);
        if (!Rml::Initialise()) {
            Rml::SetRenderInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            g_systemInterface = nullptr;
            ui.m_impl->renderInterface.shutdown();
            return false;
        }
    } else {
        Rml::SetRenderInterface(&ui.m_impl->renderInterface);
    }
    ++g_rmlRefCount;

    const int safeWidth = static_cast<int>(std::max<uint32_t>(width, 1));
    const int safeHeight = static_cast<int>(std::max<uint32_t>(height, 1));
    const Rml::String contextName = "kaira_ui_" + std::to_string(ui.m_impl->nextContextId++);
    ui.m_impl->context = Rml::CreateContext(contextName, Rml::Vector2i(safeWidth, safeHeight), &ui.m_impl->renderInterface);
    if (ui.m_impl->context == nullptr) {
        --g_rmlRefCount;
        if (g_rmlRefCount == 0) {
            Rml::Shutdown();
            g_systemInterface = nullptr;
        }
        ui.m_impl->renderInterface.shutdown();
        return false;
    }

    ui.m_impl->initialized = true;
    g_activeContexts.push_back(ActiveInterfaces{&ui.m_impl->renderInterface, &ui.m_impl->systemInterface});
    return true;
}

bool UiContextInternal::recreatePipeline(UiContext &ui, VkRenderPass renderPass)
{
    if (!ui.m_impl->initialized) {
        return true;
    }
    return ui.m_impl->renderInterface.recreatePipeline(renderPass);
}

void UiContextInternal::shutdown(UiContext &ui)
{
    if (!ui.m_impl->initialized) {
        return;
    }

    ui.clearDocuments();

    if (ui.m_impl->context != nullptr) {
        Rml::RemoveContext(ui.m_impl->context->GetName());
        ui.m_impl->context = nullptr;
    }

    auto *closing = ui.m_impl.get();
    g_activeContexts.erase(std::remove_if(g_activeContexts.begin(),
                                          g_activeContexts.end(),
                                          [closing](const ActiveInterfaces &entry) {
                                              return entry.render == &closing->renderInterface;
                                          }),
                           g_activeContexts.end());

    if (Rml::GetRenderInterface() == &closing->renderInterface) {
        Rml::SetRenderInterface(g_activeContexts.empty() ? nullptr : g_activeContexts.back().render);
    }
    if (g_systemInterface == &closing->systemInterface) {
        g_systemInterface = g_activeContexts.empty() ? nullptr : static_cast<RmlSystemInterface *>(g_activeContexts.back().system);
        Rml::SetSystemInterface(g_systemInterface);
    }

    ui.m_impl->renderInterface.shutdown();

    if (g_rmlRefCount > 0) {
        --g_rmlRefCount;
        if (g_rmlRefCount == 0) {
            Rml::Shutdown();
            g_systemInterface = nullptr;
        }
    }

    ui.m_impl->initialized = false;
}

void UiContextInternal::resize(UiContext &ui, uint32_t width, uint32_t height)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr || width == 0 || height == 0) {
        return;
    }
    ui.m_impl->context->SetDimensions(Rml::Vector2i(static_cast<int>(width), static_cast<int>(height)));
}

void UiContextInternal::setDpRatio(UiContext &ui, float dpRatio)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    ui.m_impl->context->SetDensityIndependentPixelRatio(std::max(dpRatio, 0.25f));
}

void UiContextInternal::update(UiContext &ui)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    ui.m_impl->context->Update();
}

void UiContextInternal::render(UiContext &ui, VkCommandBuffer commandBuffer, VkExtent2D extent)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    ui.m_impl->renderInterface.beginFrame(commandBuffer, extent);
    ui.m_impl->context->Render();
    ui.m_impl->renderInterface.endFrame();
}

void UiContextInternal::flushDeferredReleases(UiContext &ui)
{
    if (!ui.m_impl->initialized) {
        return;
    }
    ui.m_impl->renderInterface.flushDeferredReleases();
}

void UiContextInternal::onKey(UiContext &ui, KeyCode key, bool down, int modifiers)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    const Rml::Input::KeyIdentifier id = toRmlKeyIdentifier(key);
    if (id == Rml::Input::KI_UNKNOWN) {
        return;
    }
    if (down) {
        ui.m_impl->context->ProcessKeyDown(id, modifiers);
    } else {
        ui.m_impl->context->ProcessKeyUp(id, modifiers);
    }
}

void UiContextInternal::onTextInput(UiContext &ui, std::string_view utf8Text)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr || utf8Text.empty()) {
        return;
    }
    ui.m_impl->context->ProcessTextInput(Rml::String(utf8Text.data(), utf8Text.size()));
}

void UiContextInternal::onMouseMove(UiContext &ui, float x, float y, int modifiers)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    ui.m_impl->context->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), modifiers);
}

void UiContextInternal::onMouseButton(UiContext &ui, MouseButton button, bool down, float x, float y, int modifiers)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    const int rmlButton = toRmlMouseButton(button);
    if (rmlButton < 0) {
        return;
    }
    ui.m_impl->context->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), modifiers);
    if (down) {
        ui.m_impl->context->ProcessMouseButtonDown(rmlButton, modifiers);
    } else {
        ui.m_impl->context->ProcessMouseButtonUp(rmlButton, modifiers);
    }
}

void UiContextInternal::onMouseWheel(UiContext &ui, float deltaX, float deltaY, int modifiers)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    // RmlUi expects negative y to scroll down
    ui.m_impl->context->ProcessMouseWheel(Rml::Vector2f(deltaX, -deltaY), modifiers);
}

void UiContextInternal::onFocusLost(UiContext &ui)
{
    if (!ui.m_impl->initialized || ui.m_impl->context == nullptr) {
        return;
    }
    ui.m_impl->context->ProcessMouseLeave();
}

} // namespace kaira::runtime
