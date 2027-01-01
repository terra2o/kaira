// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/ui_context.hpp"

#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/signal_dispatcher.hpp"
#include "kaira_default_theme_rcss.hpp"
#include "kaira_fallback_font.hpp"
#include "rmlui_file_interface.hpp"
#include "rmlui_input.hpp"
#include "rmlui_system_interface.hpp"
#include "rmlui_vulkan_backend.hpp"
#include "system_font.hpp"
#include "ui_context_internal.hpp"

#include <SDL3/SDL_log.h>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/StyleSheetContainer.h>
#include <RmlUi/Core/Variant.h>

#include <algorithm>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace kaira::runtime
{

namespace
{

constexpr int kMaxUiEventEmitDepth = 32;

int g_rmlRefCount = 0;
bool g_fallbackFontLoaded = false;
RmlSystemInterface *g_systemInterface = nullptr;
RmlFileInterface *g_fileInterface = nullptr;

bool loadBundledFallbackFont()
{
    const Rml::Span<const Rml::byte> bytes(ui_theme::kKairaFallbackFontBytes.data(), ui_theme::kKairaFallbackFontBytes.size());
    const bool loadedPrimary = Rml::LoadFontFace(bytes, "Cantarell", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, false);
    // register the generic alias as the fallback face so kaira_default.rcss resolves without duplicating the fallback entry
    const bool loadedAlias = Rml::LoadFontFace(bytes, "sans-serif", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Auto, true);
    if (!loadedPrimary || !loadedAlias) {
        SDL_Log("warning: failed to register bundled fallback UI font");
        return false;
    }
    return true;
}

class NullRenderInterface final : public Rml::RenderInterface
{
public:
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> /*vertices*/, Rml::Span<const int> /*indices*/) override
    {
        return Rml::CompiledGeometryHandle{1};
    }
    void RenderGeometry(Rml::CompiledGeometryHandle /*geometry*/, Rml::Vector2f /*translation*/, Rml::TextureHandle /*texture*/) override
    {
    }
    void ReleaseGeometry(Rml::CompiledGeometryHandle /*geometry*/) override
    {
    }
    Rml::TextureHandle LoadTexture(Rml::Vector2i & /*texture_dimensions*/, const Rml::String & /*source*/) override
    {
        return {};
    }
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> /*source*/, Rml::Vector2i /*source_dimensions*/) override
    {
        return Rml::TextureHandle{1};
    }
    void ReleaseTexture(Rml::TextureHandle /*texture*/) override
    {
    }
    void EnableScissorRegion(bool /*enable*/) override
    {
    }
    void SetScissorRegion(Rml::Rectanglei /*region*/) override
    {
    }
};

Rml::Variant toRmlVariant(const UiValue &value)
{
    return std::visit(
        [](const auto &v) -> Rml::Variant {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::monostate>) {
                return Rml::Variant{};
            } else if constexpr (std::is_same_v<T, bool>) {
                return Rml::Variant(v);
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return Rml::Variant(v);
            } else if constexpr (std::is_same_v<T, double>) {
                return Rml::Variant(v);
            } else {
                return Rml::Variant(Rml::String(v));
            }
        },
        value);
}

UiValue fromRmlVariant(const Rml::Variant &variant)
{
    switch (variant.GetType()) {
    case Rml::Variant::NONE:
        return std::monostate{};
    case Rml::Variant::BOOL:
        return variant.Get<bool>();
    case Rml::Variant::BYTE:
    case Rml::Variant::CHAR:
    case Rml::Variant::INT:
    case Rml::Variant::INT64:
    case Rml::Variant::UINT:
    case Rml::Variant::UINT64:
        return variant.Get<std::int64_t>();
    case Rml::Variant::FLOAT:
    case Rml::Variant::DOUBLE:
        return variant.Get<double>();
    case Rml::Variant::STRING:
        return std::string(variant.Get<Rml::String>());
    default: {
        Rml::String asString;
        if (variant.GetInto(asString)) {
            return std::string(asString);
        }
        return std::monostate{};
    }
    }
}

SignalArg toSignalArg(const UiValue &value)
{
    return std::visit(
        [](const auto &v) -> SignalArg {
            return v;
        },
        value);
}

} // namespace

struct UiContext::Impl {
    struct DataModelEntry {
        Rml::DataModelHandle handle;
        std::unordered_map<std::string, UiValue> values;
        std::unordered_map<std::string, UiEventCallback> eventCallbacks;
    };

    struct EventListenerEntry {
        uint64_t id = kInvalidUiEventSubscriptionId;
        std::string eventName;
        UiEventCallback callback;
        bool active = true;
    };

    RmlVulkanRenderInterface renderInterface;
    std::unique_ptr<NullRenderInterface> headlessRenderInterface;
    Rml::RenderInterface *activeRenderInterface = nullptr;
    RmlSystemInterface systemInterface;
    RmlFileInterface fileInterface;
    Rml::Context *context = nullptr;
    bool initialized = false;
    bool headless = false;
    uint64_t nextDocumentId = 1;
    uint32_t nextContextId = 1;
    uint64_t nextEventSubscriptionId = 1;
    int emitDepth = 0;
    std::unordered_map<uint64_t, Rml::ElementDocument *> documents;
    std::unordered_map<std::string, DataModelEntry> dataModels;
    std::vector<EventListenerEntry> eventListeners;
    std::unordered_map<uint64_t, size_t> listenerIndexById;
    // keeps font byte buffers alive for RmlUi until shutdown
    std::vector<std::vector<uint8_t>> ownedFontBuffers;
    SignalDispatcher *signalDispatcher = nullptr;
    shared::EntityId signalEmitter = kUiSignalEmitterId;
    ResourceManager *resources = nullptr;
    bool defaultThemeEnabled = true;
    std::string customBaseStyleSheet;
    Rml::SharedPtr<Rml::StyleSheetContainer> cachedBaseSheet;
};

namespace
{

std::string resolveUiPath(const ResourceManager *resources, std::string_view path)
{
    if (path.empty()) {
        return {};
    }
    if (resources != nullptr) {
        return resources->resolveAssetPath(path);
    }
    return std::string(path);
}

void applyBaseStyleSheet(bool enabled, const std::string &customRcss, Rml::SharedPtr<Rml::StyleSheetContainer> &cachedSheet, Rml::ElementDocument *doc)
{
    if (!enabled || doc == nullptr) {
        return;
    }

    if (!cachedSheet) {
        const Rml::String source =
            customRcss.empty() ? Rml::String(ui_theme::kKairaDefaultThemeRcss.data(), ui_theme::kKairaDefaultThemeRcss.size()) : Rml::String(customRcss);
        cachedSheet = Rml::Factory::InstanceStyleSheetString(source);
    }
    if (!cachedSheet) {
        return;
    }

    const Rml::StyleSheetContainer *docSheet = doc->GetStyleSheetContainer();
    if (docSheet == nullptr) {
        doc->SetStyleSheetContainer(cachedSheet);
        return;
    }

    // document styles merge after the base sheet so author rules override theme defaults
    Rml::SharedPtr<Rml::StyleSheetContainer> combined = cachedSheet->CombineStyleSheetContainer(*docSheet);
    if (combined) {
        doc->SetStyleSheetContainer(std::move(combined));
    }
}

} // namespace

namespace
{
struct ActiveInterfaces {
    Rml::RenderInterface *render = nullptr;
    Rml::SystemInterface *system = nullptr;
    Rml::FileInterface *file = nullptr;
};
std::vector<ActiveInterfaces> g_activeContexts;
uint32_t g_nextContextId = 1;

/// temporarily binds one `UiContext`'s interfaces to RmlUi's global slots so multiple contexts in one process resolve paths and templates against their own
/// `ResourceManager`
class ScopedUiInterfaces
{
public:
    ScopedUiInterfaces(Rml::RenderInterface *render, Rml::SystemInterface *system, Rml::FileInterface *file)
        : m_prevRender(Rml::GetRenderInterface())
        , m_prevSystem(Rml::GetSystemInterface())
        , m_prevFile(Rml::GetFileInterface())
    {
        if (render != nullptr) {
            Rml::SetRenderInterface(render);
        }
        if (system != nullptr) {
            Rml::SetSystemInterface(system);
        }
        if (file != nullptr) {
            Rml::SetFileInterface(file);
        }
    }

    ~ScopedUiInterfaces()
    {
        Rml::SetRenderInterface(m_prevRender);
        Rml::SetSystemInterface(m_prevSystem);
        Rml::SetFileInterface(m_prevFile);
    }

    ScopedUiInterfaces(const ScopedUiInterfaces &) = delete;
    ScopedUiInterfaces &operator=(const ScopedUiInterfaces &) = delete;

private:
    Rml::RenderInterface *m_prevRender = nullptr;
    Rml::SystemInterface *m_prevSystem = nullptr;
    Rml::FileInterface *m_prevFile = nullptr;
};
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

void UiContext::setResourceManager(ResourceManager *resources)
{
    m_impl->resources = resources;
    m_impl->systemInterface.setResourceManager(resources);
    m_impl->fileInterface.setResourceManager(resources);
    if (m_impl->initialized) {
        // drop cached templates so project-level overrides under kaira/templates/ take effect
        Rml::Factory::ClearTemplateCache();
    }
}

void UiContext::setDefaultThemeEnabled(bool enabled)
{
    m_impl->defaultThemeEnabled = enabled;
}

bool UiContext::defaultThemeEnabled() const
{
    return m_impl->defaultThemeEnabled;
}

void UiContext::setBaseStyleSheet(const std::string &rcss)
{
    if (m_impl->customBaseStyleSheet == rcss) {
        return;
    }
    m_impl->customBaseStyleSheet = rcss;
    m_impl->cachedBaseSheet.reset();
}

UiDocumentHandle UiContext::loadDocumentFromFile(const std::string &path)
{
    if (!m_impl->initialized || m_impl->context == nullptr || path.empty()) {
        return {};
    }

    ScopedUiInterfaces guard(m_impl->activeRenderInterface, &m_impl->systemInterface, &m_impl->fileInterface);
    const std::string resolvedPath = resolveUiPath(m_impl->resources, path);
    Rml::ElementDocument *doc = m_impl->context->LoadDocument(resolvedPath);
    if (doc == nullptr) {
        return {};
    }

    applyBaseStyleSheet(m_impl->defaultThemeEnabled, m_impl->customBaseStyleSheet, m_impl->cachedBaseSheet, doc);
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

    ScopedUiInterfaces guard(m_impl->activeRenderInterface, &m_impl->systemInterface, &m_impl->fileInterface);
    const Rml::String content(rml.data(), rml.size());
    const std::string resolvedUrl = sourceUrl.empty() ? std::string{} : resolveUiPath(m_impl->resources, sourceUrl);
    const Rml::String url(resolvedUrl.data(), resolvedUrl.size());
    Rml::ElementDocument *doc = m_impl->context->LoadDocumentFromMemory(content, url);
    if (doc == nullptr) {
        return {};
    }

    applyBaseStyleSheet(m_impl->defaultThemeEnabled, m_impl->customBaseStyleSheet, m_impl->cachedBaseSheet, doc);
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
    ScopedUiInterfaces guard(m_impl->activeRenderInterface, &m_impl->systemInterface, &m_impl->fileInterface);
    const Rml::String familyName(family.data(), family.size());
    std::vector<uint8_t> ownedBytes(data.begin(), data.end());
    const bool loaded = Rml::LoadFontFace(Rml::Span<const Rml::byte>(ownedBytes.data(), ownedBytes.size()),
                                          familyName,
                                          Rml::Style::FontStyle::Normal,
                                          Rml::Style::FontWeight::Auto,
                                          fallbackFace);
    if (loaded) {
        m_impl->ownedFontBuffers.push_back(std::move(ownedBytes));
    }
    return loaded;
}

bool UiContext::loadFontFaceFromFile(const std::string &path, bool fallbackFace)
{
    if (!m_impl->initialized || path.empty()) {
        return false;
    }
    ScopedUiInterfaces guard(m_impl->activeRenderInterface, &m_impl->systemInterface, &m_impl->fileInterface);
    const std::string resolvedPath = resolveUiPath(m_impl->resources, path);
    return Rml::LoadFontFace(resolvedPath, fallbackFace);
}

bool UiContext::loadSystemFallbackFont(bool fallbackFace)
{
    if (!m_impl->initialized) {
        return false;
    }
    const std::string systemFont = findSystemSansFont();
    if (systemFont.empty()) {
        return false;
    }
    ScopedUiInterfaces guard(m_impl->activeRenderInterface, &m_impl->systemInterface, &m_impl->fileInterface);
    return Rml::LoadFontFace(systemFont, fallbackFace);
}

bool UiContext::hasFallbackFont() const
{
    return m_impl->initialized && g_fallbackFontLoaded;
}

bool UiContext::createDataModel(const std::string &name)
{
    if (!m_impl->initialized || m_impl->context == nullptr || name.empty()) {
        return false;
    }
    if (m_impl->dataModels.contains(name)) {
        return false;
    }

    Rml::DataModelConstructor constructor = m_impl->context->CreateDataModel(name);
    if (!constructor) {
        return false;
    }

    Impl::DataModelEntry entry;
    entry.handle = constructor.GetModelHandle();
    m_impl->dataModels.emplace(name, std::move(entry));
    return true;
}

bool UiContext::removeDataModel(const std::string &name)
{
    if (!m_impl->initialized || m_impl->context == nullptr || name.empty()) {
        return false;
    }

    const auto it = m_impl->dataModels.find(name);
    if (it == m_impl->dataModels.end()) {
        return false;
    }

    const bool removed = m_impl->context->RemoveDataModel(name);
    m_impl->dataModels.erase(it);
    return removed;
}

bool UiContext::hasDataModel(const std::string &name) const
{
    return m_impl->dataModels.contains(name);
}

bool UiContext::setDataModelValue(const std::string &modelName, const std::string &key, const UiValue &value)
{
    if (!m_impl->initialized || m_impl->context == nullptr || modelName.empty() || key.empty()) {
        return false;
    }

    auto modelIt = m_impl->dataModels.find(modelName);
    if (modelIt == m_impl->dataModels.end()) {
        return false;
    }

    auto &entry = modelIt->second;
    const bool isNewKey = !entry.values.contains(key);
    if (isNewKey) {
        Rml::DataModelConstructor constructor = m_impl->context->GetDataModel(modelName);
        if (!constructor) {
            return false;
        }
        const bool bound = constructor.BindFunc(
            key,
            [this, modelName, key](Rml::Variant &outVariant) {
                const auto mIt = m_impl->dataModels.find(modelName);
                if (mIt == m_impl->dataModels.end()) {
                    return;
                }
                const auto vIt = mIt->second.values.find(key);
                if (vIt == mIt->second.values.end()) {
                    return;
                }
                outVariant = toRmlVariant(vIt->second);
            },
            [this, modelName, key](const Rml::Variant &inVariant) {
                const auto mIt = m_impl->dataModels.find(modelName);
                if (mIt == m_impl->dataModels.end()) {
                    return;
                }
                mIt->second.values[key] = fromRmlVariant(inVariant);
                mIt->second.handle.DirtyVariable(key);
            });
        if (!bound) {
            return false;
        }
    }

    entry.values[key] = value;
    entry.handle.DirtyVariable(key);
    return true;
}

std::optional<UiValue> UiContext::getDataModelValue(const std::string &modelName, const std::string &key) const
{
    const auto modelIt = m_impl->dataModels.find(modelName);
    if (modelIt == m_impl->dataModels.end()) {
        return std::nullopt;
    }
    const auto valueIt = modelIt->second.values.find(key);
    if (valueIt == modelIt->second.values.end()) {
        return std::nullopt;
    }
    return valueIt->second;
}

bool UiContext::bindDataModelEvent(const std::string &modelName, const std::string &eventName, UiEventCallback callback)
{
    if (!m_impl->initialized || m_impl->context == nullptr || modelName.empty() || eventName.empty()) {
        return false;
    }

    auto modelIt = m_impl->dataModels.find(modelName);
    if (modelIt == m_impl->dataModels.end()) {
        return false;
    }

    auto &entry = modelIt->second;
    if (entry.eventCallbacks.contains(eventName)) {
        entry.eventCallbacks[eventName] = std::move(callback);
        return true;
    }

    Rml::DataModelConstructor constructor = m_impl->context->GetDataModel(modelName);
    if (!constructor) {
        return false;
    }

    const bool bound = constructor.BindEventCallback(eventName, [this, modelName, eventName](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &args) {
        std::vector<UiValue> converted;
        converted.reserve(args.size());
        for (const Rml::Variant &arg : args) {
            converted.push_back(fromRmlVariant(arg));
        }

        UiEventCallback localCallback;
        if (const auto mIt = m_impl->dataModels.find(modelName); mIt != m_impl->dataModels.end()) {
            if (const auto cIt = mIt->second.eventCallbacks.find(eventName); cIt != mIt->second.eventCallbacks.end()) {
                localCallback = cIt->second;
            }
        }
        if (localCallback) {
            localCallback(eventName, converted);
        }

        emitEvent(eventName, converted);
    });
    if (!bound) {
        return false;
    }

    entry.eventCallbacks.emplace(eventName, std::move(callback));
    return true;
}

void UiContext::clearDataModels()
{
    if (m_impl->context != nullptr) {
        for (const auto &[name, entry] : m_impl->dataModels) {
            (void)entry;
            m_impl->context->RemoveDataModel(name);
        }
    }
    m_impl->dataModels.clear();
}

void UiContext::setSignalDispatcher(SignalDispatcher *dispatcher, shared::EntityId emitter)
{
    m_impl->signalDispatcher = dispatcher;
    m_impl->signalEmitter = (emitter == shared::kInvalidEntityId) ? kUiSignalEmitterId : emitter;
}

uint64_t UiContext::subscribeEvent(const std::string &eventName, UiEventCallback callback)
{
    if (eventName.empty() || !callback) {
        return kInvalidUiEventSubscriptionId;
    }

    const uint64_t id = m_impl->nextEventSubscriptionId++;
    const size_t index = m_impl->eventListeners.size();
    m_impl->eventListeners.push_back(Impl::EventListenerEntry{
        .id = id,
        .eventName = eventName,
        .callback = std::move(callback),
        .active = true,
    });
    m_impl->listenerIndexById.emplace(id, index);
    return id;
}

bool UiContext::unsubscribeEvent(uint64_t subscriptionId)
{
    const auto it = m_impl->listenerIndexById.find(subscriptionId);
    if (it == m_impl->listenerIndexById.end()) {
        return false;
    }

    const size_t index = it->second;
    m_impl->listenerIndexById.erase(it);
    auto &entry = m_impl->eventListeners[index];
    entry.active = false;
    entry.callback = {};

    if (m_impl->emitDepth == 0) {
        const size_t lastIndex = m_impl->eventListeners.size() - 1;
        if (index != lastIndex) {
            m_impl->eventListeners[index] = std::move(m_impl->eventListeners[lastIndex]);
            m_impl->listenerIndexById[m_impl->eventListeners[index].id] = index;
        }
        m_impl->eventListeners.pop_back();
    }
    return true;
}

void UiContext::clearEventListeners()
{
    m_impl->listenerIndexById.clear();
    if (m_impl->emitDepth == 0) {
        m_impl->eventListeners.clear();
        return;
    }
    for (auto &entry : m_impl->eventListeners) {
        entry.active = false;
        entry.callback = {};
    }
}

void UiContext::emitEvent(const std::string &eventName, std::span<const UiValue> args)
{
    if (eventName.empty() || m_impl->emitDepth >= kMaxUiEventEmitDepth) {
        return;
    }

    std::vector<uint64_t> snapshot;
    for (const auto &entry : m_impl->eventListeners) {
        if (entry.active && entry.eventName == eventName) {
            snapshot.push_back(entry.id);
        }
    }

    ++m_impl->emitDepth;
    for (const uint64_t id : snapshot) {
        const auto idxIt = m_impl->listenerIndexById.find(id);
        if (idxIt == m_impl->listenerIndexById.end()) {
            continue;
        }
        auto &entry = m_impl->eventListeners[idxIt->second];
        if (entry.active && entry.callback) {
            UiEventCallback cb = entry.callback;
            cb(eventName, args);
        }
    }

    if (m_impl->signalDispatcher != nullptr && m_impl->signalEmitter != shared::kInvalidEntityId) {
        std::vector<SignalArg> signalArgs;
        signalArgs.reserve(args.size());
        for (const UiValue &arg : args) {
            signalArgs.push_back(toSignalArg(arg));
        }
        m_impl->signalDispatcher->emitSignal(m_impl->signalEmitter, eventName, signalArgs);
    }
    --m_impl->emitDepth;

    if (m_impl->emitDepth == 0) {
        size_t i = 0;
        while (i < m_impl->eventListeners.size()) {
            if (m_impl->eventListeners[i].active) {
                ++i;
                continue;
            }
            const size_t lastIndex = m_impl->eventListeners.size() - 1;
            if (i != lastIndex) {
                m_impl->eventListeners[i] = std::move(m_impl->eventListeners[lastIndex]);
                m_impl->listenerIndexById[m_impl->eventListeners[i].id] = i;
            }
            m_impl->eventListeners.pop_back();
        }
    }
}

namespace
{

bool createContextWithInterface(UiContext &ui,
                                Rml::RenderInterface *renderInterface,
                                uint32_t width,
                                uint32_t height,
                                bool headless,
                                RmlSystemInterface &sysInterface,
                                RmlFileInterface &fileInterface,
                                Rml::Context *&outContext,
                                uint32_t &nextContextId)
{
    if (g_rmlRefCount == 0) {
        g_systemInterface = &sysInterface;
        g_fileInterface = &fileInterface;
        Rml::SetSystemInterface(g_systemInterface);
        Rml::SetFileInterface(g_fileInterface);
        Rml::SetRenderInterface(renderInterface);
        if (!Rml::Initialise()) {
            Rml::SetRenderInterface(nullptr);
            Rml::SetFileInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            g_fileInterface = nullptr;
            g_systemInterface = nullptr;
            return false;
        }
        g_fallbackFontLoaded = loadBundledFallbackFont();
    } else {
        Rml::SetRenderInterface(renderInterface);
    }
    ++g_rmlRefCount;

    const int safeWidth = static_cast<int>(std::max<uint32_t>(width, 1));
    const int safeHeight = static_cast<int>(std::max<uint32_t>(height, 1));
    const Rml::String contextName = "kaira_ui_" + std::to_string(g_nextContextId++);
    (void)nextContextId;
    outContext = Rml::CreateContext(contextName, Rml::Vector2i(safeWidth, safeHeight), renderInterface);
    if (outContext == nullptr) {
        --g_rmlRefCount;
        if (g_rmlRefCount == 0) {
            Rml::Shutdown();
            g_fallbackFontLoaded = false;
            g_fileInterface = nullptr;
            g_systemInterface = nullptr;
        }
        return false;
    }

    (void)ui;
    (void)headless;
    g_activeContexts.push_back(ActiveInterfaces{renderInterface, &sysInterface, &fileInterface});
    return true;
}

} // namespace

bool UiContextInternal::init(UiContext &ui, const RmlVulkanContextInfo &info, uint32_t width, uint32_t height)
{
    if (ui.m_impl->initialized) {
        return true;
    }

    if (!ui.m_impl->renderInterface.init(info)) {
        return false;
    }

    if (!createContextWithInterface(ui,
                                    &ui.m_impl->renderInterface,
                                    width,
                                    height,
                                    false,
                                    ui.m_impl->systemInterface,
                                    ui.m_impl->fileInterface,
                                    ui.m_impl->context,
                                    ui.m_impl->nextContextId)) {
        ui.m_impl->renderInterface.shutdown();
        return false;
    }

    ui.m_impl->activeRenderInterface = &ui.m_impl->renderInterface;
    ui.m_impl->headless = false;
    ui.m_impl->initialized = true;
    return true;
}

bool UiContextInternal::initHeadless(UiContext &ui, uint32_t width, uint32_t height)
{
    if (ui.m_impl->initialized) {
        return true;
    }

    ui.m_impl->headlessRenderInterface = std::make_unique<NullRenderInterface>();
    if (!createContextWithInterface(ui,
                                    ui.m_impl->headlessRenderInterface.get(),
                                    width,
                                    height,
                                    true,
                                    ui.m_impl->systemInterface,
                                    ui.m_impl->fileInterface,
                                    ui.m_impl->context,
                                    ui.m_impl->nextContextId)) {
        ui.m_impl->ownedFontBuffers.clear();
        ui.m_impl->headlessRenderInterface.reset();
        return false;
    }

    ui.m_impl->activeRenderInterface = ui.m_impl->headlessRenderInterface.get();
    ui.m_impl->headless = true;
    ui.m_impl->initialized = true;
    return true;
}

Rml::Context *UiContextInternal::rawContext(UiContext &ui)
{
    return ui.m_impl->context;
}

bool UiContextInternal::recreatePipeline(UiContext &ui, VkRenderPass renderPass)
{
    if (!ui.m_impl->initialized || ui.m_impl->headless) {
        return true;
    }
    return ui.m_impl->renderInterface.recreatePipeline(renderPass);
}

void UiContextInternal::shutdown(UiContext &ui)
{
    if (!ui.m_impl->initialized) {
        return;
    }

    ui.clearEventListeners();
    ui.clearDocuments();
    ui.clearDataModels();
    ui.m_impl->cachedBaseSheet.reset();

    if (ui.m_impl->context != nullptr) {
        Rml::RemoveContext(ui.m_impl->context->GetName());
        ui.m_impl->context = nullptr;
    }

    auto *closing = ui.m_impl.get();
    g_activeContexts.erase(std::remove_if(g_activeContexts.begin(),
                                          g_activeContexts.end(),
                                          [closing](const ActiveInterfaces &entry) {
                                              return entry.render == closing->activeRenderInterface;
                                          }),
                           g_activeContexts.end());

    if (Rml::GetRenderInterface() == closing->activeRenderInterface) {
        Rml::SetRenderInterface(g_activeContexts.empty() ? nullptr : g_activeContexts.back().render);
    }
    if (g_systemInterface == &closing->systemInterface) {
        g_systemInterface = g_activeContexts.empty() ? nullptr : static_cast<RmlSystemInterface *>(g_activeContexts.back().system);
        Rml::SetSystemInterface(g_systemInterface);
    }
    if (g_fileInterface == &closing->fileInterface) {
        g_fileInterface = g_activeContexts.empty() ? nullptr : static_cast<RmlFileInterface *>(g_activeContexts.back().file);
        Rml::SetFileInterface(g_fileInterface);
    }

    if (!ui.m_impl->headless) {
        ui.m_impl->renderInterface.shutdown();
    }

    if (g_rmlRefCount > 0) {
        --g_rmlRefCount;
        if (g_rmlRefCount == 0) {
            Rml::Shutdown();
            g_fallbackFontLoaded = false;
            g_fileInterface = nullptr;
            g_systemInterface = nullptr;
        }
    }

    ui.m_impl->ownedFontBuffers.clear();
    ui.m_impl->headlessRenderInterface.reset();
    ui.m_impl->activeRenderInterface = nullptr;
    ui.m_impl->headless = false;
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
    if (!ui.m_impl->initialized || ui.m_impl->headless || ui.m_impl->context == nullptr) {
        return;
    }
    ui.m_impl->renderInterface.beginFrame(commandBuffer, extent);
    ui.m_impl->context->Render();
    ui.m_impl->renderInterface.endFrame();
}

void UiContextInternal::flushDeferredReleases(UiContext &ui)
{
    if (!ui.m_impl->initialized || ui.m_impl->headless) {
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
