// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "rmlui_system_interface.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

namespace kaira::runtime
{

namespace
{

const char *logLevelLabel(Rml::Log::Type type)
{
    switch (type) {
    case Rml::Log::LT_ERROR:
    case Rml::Log::LT_ASSERT:
        return "error";
    case Rml::Log::LT_WARNING:
        return "warn";
    case Rml::Log::LT_INFO:
        return "info";
    case Rml::Log::LT_DEBUG:
        return "debug";
    default:
        return "log";
    }
}

} // namespace

RmlSystemInterface::RmlSystemInterface()
    : m_startTime(std::chrono::steady_clock::now())
{
}

double RmlSystemInterface::GetElapsedTime()
{
    const auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(now - m_startTime).count();
}

bool RmlSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String &message)
{
    SDL_Log("[rmlui:%s] %s", logLevelLabel(type), message.c_str());
    return true;
}

void RmlSystemInterface::SetClipboardText(const Rml::String &text)
{
    SDL_SetClipboardText(text.c_str());
}

void RmlSystemInterface::GetClipboardText(Rml::String &text)
{
    char *raw = SDL_GetClipboardText();
    if (!raw) {
        text.clear();
        return;
    }
    text.assign(raw);
    SDL_free(raw);
}

} // namespace kaira::runtime
