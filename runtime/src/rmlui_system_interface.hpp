// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <RmlUi/Core/SystemInterface.h>

#include <chrono>

namespace kaira::runtime
{

/// bridges RmlUi time, logging, and clipboard hooks to SDL3 and monotonic time
class RmlSystemInterface final : public Rml::SystemInterface
{
public:
    RmlSystemInterface();

    double GetElapsedTime() override;
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override;
    void SetClipboardText(const Rml::String &text) override;
    void GetClipboardText(Rml::String &text) override;

private:
    std::chrono::steady_clock::time_point m_startTime;
};

} // namespace kaira::runtime
