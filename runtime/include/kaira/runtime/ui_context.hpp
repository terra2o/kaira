// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/shared/scene.hpp"

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace kaira::runtime
{

class ResourceManager;
class SignalDispatcher;
struct UiContextInternal;

/// reserved emitter entity id used when UI events are forwarded to `SignalDispatcher`
inline constexpr shared::EntityId kUiSignalEmitterId = std::numeric_limits<shared::EntityId>::max();

/// sentinel value returned when a UI event subscription fails
inline constexpr uint64_t kInvalidUiEventSubscriptionId = 0;

/// scalar value type exchanged between RmlUi data models, C++, `SignalDispatcher`, and Lua
using UiValue = std::variant<std::monostate, bool, std::int64_t, double, std::string>;

/// metadata and embedded RML source for a built-in Kaira UI template
struct BuiltinUiTemplate {
    std::string_view uri; ///< virtual URI referenced from `<link type="text/template" href="...">`
    std::string_view overridePath; ///< relative project path that overrides the built-in template
    std::string_view content; ///< embedded RML template source
};

/// returns all built-in Kaira UI templates available under `?kaira/templates/...`
[[nodiscard]] std::span<const BuiltinUiTemplate> builtinUiTemplates();

/// callback invoked when a named UI event fires
using UiEventCallback = std::function<void(std::string_view eventName, std::span<const UiValue> args)>;

/// opaque handle identifying a loaded UI document owned by `UiContext`
struct UiDocumentHandle {
    uint64_t id = 0; ///< non-zero identifier for a live loaded document

    [[nodiscard]] bool isValid() const
    {
        return id != 0;
    }

    bool operator==(const UiDocumentHandle &other) const = default;
};

/// backend-agnostic handle to the runtime's in-game UI context (pure C++20, no Qt/KF)
class UiContext
{
public:
    UiContext();
    ~UiContext();

    UiContext(const UiContext &) = delete;
    UiContext &operator=(const UiContext &) = delete;

    /// returns true when the UI context and render backend have been initialized
    [[nodiscard]] bool isInitialized() const;

    /// attaches an optional `ResourceManager` used to resolve relative UI document, font, and linked asset paths against `project.kaira` (caller must keep it
    /// alive while attached)
    void setResourceManager(ResourceManager *resources);

    /// enables or disables Kaira's built-in default RCSS theme for newly loaded documents (enabled by default)
    void setDefaultThemeEnabled(bool enabled);
    /// returns true when the built-in default RCSS theme is enabled
    [[nodiscard]] bool defaultThemeEnabled() const;
    /// overrides the base RCSS stylesheet applied underneath newly loaded documents (empty string restores the built-in default)
    void setBaseStyleSheet(const std::string &rcss);

    /// loads and shows a UI document from disk (relative paths resolve against `project.kaira` when a `ResourceManager` is attached); returns an invalid handle
    /// on failure
    UiDocumentHandle loadDocumentFromFile(const std::string &path);
    /// loads and shows a UI document from an in-memory RML string (relative `sourceUrl` resolves against `project.kaira` when attached); returns an invalid
    /// handle on failure
    UiDocumentHandle loadDocumentFromMemory(std::string_view rml, std::string_view sourceUrl = "memory.rml");
    /// closes and removes a previously loaded document
    bool unloadDocument(UiDocumentHandle handle);
    /// shows or hides a loaded document
    bool setDocumentVisible(UiDocumentHandle handle, bool visible);
    /// closes all loaded documents
    void clearDocuments();

    /// registers a font face from raw font file bytes (for example `FontResource::data`); the context copies and owns the bytes until UI shutdown
    bool loadFontFaceFromMemory(std::span<const uint8_t> data, std::string_view family, bool fallbackFace = false);
    /// registers a font face from a font file on disk (relative paths resolve against `project.kaira` when a `ResourceManager` is attached)
    bool loadFontFaceFromFile(const std::string &path, bool fallbackFace = false);
    /// discovers and registers a sans-serif font from the host system as an optional override or fallback
    bool loadSystemFallbackFont(bool fallbackFace = true);
    /// returns true when the built-in fallback font face has been registered in RmlUi
    [[nodiscard]] bool hasFallbackFont() const;

    /// creates a named data model for `data-model` RML bindings; returns false if uninitialized, empty, or already exists
    bool createDataModel(const std::string &name);
    /// removes a named data model and all of its dynamic variables and event bindings
    bool removeDataModel(const std::string &name);
    /// returns true when a data model with `name` exists
    [[nodiscard]] bool hasDataModel(const std::string &name) const;
    /// creates or updates a dynamic value on `modelName` and marks it dirty for RmlUi; returns false if the model does not exist.
    /// note: keys must be created before loading documents (`loadDocumentFromFile` / `loadDocumentFromMemory`) for RmlUi `data-model` bindings to observe them
    bool setDataModelValue(const std::string &modelName, const std::string &key, const UiValue &value);
    /// returns the current value stored for `key` on `modelName`, if present
    [[nodiscard]] std::optional<UiValue> getDataModelValue(const std::string &modelName, const std::string &key) const;
    /// binds a named RmlUi data-model event so firing it invokes `callback` (if provided), notifies UI event listeners, and forwards to `SignalDispatcher`
    bool bindDataModelEvent(const std::string &modelName, const std::string &eventName, UiEventCallback callback = {});
    /// removes all data models from the UI context
    void clearDataModels();

    /// attaches an optional `SignalDispatcher` to receive emitted UI events under `emitter`
    void setSignalDispatcher(SignalDispatcher *dispatcher, shared::EntityId emitter = kUiSignalEmitterId);
    /// subscribes a listener to a named UI event; returns `kInvalidUiEventSubscriptionId` on failure
    uint64_t subscribeEvent(const std::string &eventName, UiEventCallback callback);
    /// removes a previously registered named UI event subscription
    bool unsubscribeEvent(uint64_t subscriptionId);
    /// removes all named UI event subscriptions
    void clearEventListeners();
    /// invokes all listeners subscribed to `eventName` and forwards the event to the attached `SignalDispatcher`
    void emitEvent(const std::string &eventName, std::span<const UiValue> args = {});

private:
    friend struct UiContextInternal;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kaira::runtime
