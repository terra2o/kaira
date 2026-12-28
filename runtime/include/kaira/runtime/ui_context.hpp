// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace kaira::runtime
{

struct UiContextInternal;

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

    /// loads and shows a UI document from disk; returns an invalid handle on failure
    UiDocumentHandle loadDocumentFromFile(const std::string &path);
    /// loads and shows a UI document from an in-memory RML string; returns an invalid handle on failure
    UiDocumentHandle loadDocumentFromMemory(std::string_view rml, std::string_view sourceUrl = "memory.rml");
    /// closes and removes a previously loaded document
    bool unloadDocument(UiDocumentHandle handle);
    /// shows or hides a loaded document
    bool setDocumentVisible(UiDocumentHandle handle, bool visible);
    /// closes all loaded documents
    void clearDocuments();

    /// registers a font face from raw font file bytes (for example `FontResource::data`); caller must keep `data` alive until UI shutdown
    bool loadFontFaceFromMemory(std::span<const uint8_t> data, std::string_view family, bool fallbackFace = false);
    /// registers a font face from a font file on disk
    bool loadFontFaceFromFile(const std::string &path, bool fallbackFace = false);

private:
    friend struct UiContextInternal;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kaira::runtime
