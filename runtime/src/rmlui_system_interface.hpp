// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <RmlUi/Core/SystemInterface.h>

#include <chrono>

namespace kaira::runtime
{

class ResourceManager;

/// bridges RmlUi time, logging, clipboard, and path resolution hooks to SDL3 and `ResourceManager`
class RmlSystemInterface final : public Rml::SystemInterface
{
public:
    RmlSystemInterface();

    void setResourceManager(ResourceManager *resources);

    double GetElapsedTime() override;
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override;
    void SetClipboardText(const Rml::String &text) override;
    void GetClipboardText(Rml::String &text) override;
    void JoinPath(Rml::String &translated_path, const Rml::String &document_path, const Rml::String &path) override;

private:
    std::chrono::steady_clock::time_point m_startTime;
    ResourceManager *m_resources = nullptr;
};

} // namespace kaira::runtime
