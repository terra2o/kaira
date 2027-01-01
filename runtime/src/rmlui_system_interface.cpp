// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "rmlui_system_interface.hpp"

#include "kaira/runtime/resource_manager.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <filesystem>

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

void RmlSystemInterface::setResourceManager(ResourceManager *resources)
{
    m_resources = resources;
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

void RmlSystemInterface::JoinPath(Rml::String &translated_path, const Rml::String &document_path, const Rml::String &path)
{
    if (path.empty()) {
        translated_path.clear();
        return;
    }

    // preserve virtual ?kaira/... URIs so template and icon loaders see them verbatim
    if (path.starts_with("?kaira/")) {
        translated_path = path;
        return;
    }

    const std::filesystem::path input(path);
    // keep literal filesystem absolute and root-relative '/' paths (RmlUi's default strips leading '/')
    if (input.is_absolute() || path.starts_with('/')) {
        translated_path = input.lexically_normal().generic_string();
        return;
    }

    std::filesystem::path joined = input;
    if (!document_path.empty()) {
        const std::filesystem::path baseDir = std::filesystem::path(document_path).parent_path();
        if (!baseDir.empty()) {
            joined = baseDir / input;
        }
    }

    const std::filesystem::path normalized = joined.lexically_normal();
    const std::string genericNormalized = normalized.generic_string();
    if (!normalized.is_absolute() && !genericNormalized.starts_with('/') && m_resources != nullptr) {
        const std::string resolved = m_resources->resolveAssetPath(genericNormalized);
        translated_path = std::filesystem::path(resolved).generic_string();
        return;
    }

    translated_path = genericNormalized;
}

} // namespace kaira::runtime
