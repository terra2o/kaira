// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/resource_manager.hpp"

namespace kaira::runtime
{

namespace
{

void setError(std::string *outError, const std::string &message)
{
    if (outError) {
        *outError = message;
    }
}

} // namespace

ResourceManager::~ResourceManager()
{
    clear();
}

void ResourceManager::setTextureBackend(TextureBackend backend)
{
    m_textureBackend = std::move(backend);
}

void ResourceManager::setProjectRoot(std::filesystem::path root)
{
    m_projectRoot = root.empty() ? std::filesystem::path{} : std::move(root).lexically_normal();
}

const std::filesystem::path &ResourceManager::projectRoot() const
{
    return m_projectRoot;
}

std::string ResourceManager::resolveAssetPath(std::string_view path) const
{
    if (path.empty()) {
        return {};
    }

    const std::filesystem::path input(path);
    if (input.is_absolute()) {
        return input.lexically_normal().string();
    }

    if (!m_projectRoot.empty()) {
        return (m_projectRoot / input).lexically_normal().string();
    }

    return std::string(path);
}

TextureHandle ResourceManager::loadTexture(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "texture path is empty");
        return {};
    }

    const std::string resolvedPath = resolveAssetPath(path);
    if (const TextureHandle cached = m_textures.find(resolvedPath)) {
        return cached;
    }

    if (!m_textureBackend.load) {
        setError(outError, "no texture backend is registered");
        return {};
    }

    TextureResource resource;
    resource.path = resolvedPath;
    if (!m_textureBackend.load(resolvedPath, resource, outError)) {
        return {};
    }

    return m_textures.insert(resolvedPath, std::move(resource));
}

FontHandle ResourceManager::loadFont(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "font path is empty");
        return {};
    }

    const std::string resolvedPath = resolveAssetPath(path);
    if (const FontHandle cached = m_fonts.find(resolvedPath)) {
        return cached;
    }

    FontResource resource;
    resource.path = resolvedPath;
    return m_fonts.insert(resolvedPath, std::move(resource));
}

AudioClipHandle ResourceManager::loadAudioClip(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "audio clip path is empty");
        return {};
    }

    const std::string resolvedPath = resolveAssetPath(path);
    if (const AudioClipHandle cached = m_audioClips.find(resolvedPath)) {
        return cached;
    }

    AudioClipResource resource;
    resource.path = resolvedPath;
    return m_audioClips.insert(resolvedPath, std::move(resource));
}

ShaderHandle ResourceManager::loadShader(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "shader path is empty");
        return {};
    }

    const std::string resolvedPath = resolveAssetPath(path);
    if (const ShaderHandle cached = m_shaders.find(resolvedPath)) {
        return cached;
    }

    ShaderResource resource;
    resource.path = resolvedPath;
    return m_shaders.insert(resolvedPath, std::move(resource));
}

TextureResource *ResourceManager::getTexture(TextureHandle handle)
{
    return m_textures.get(handle);
}

const TextureResource *ResourceManager::getTexture(TextureHandle handle) const
{
    return m_textures.get(handle);
}

const FontResource *ResourceManager::getFont(FontHandle handle) const
{
    return m_fonts.get(handle);
}

const AudioClipResource *ResourceManager::getAudioClip(AudioClipHandle handle) const
{
    return m_audioClips.get(handle);
}

const ShaderResource *ResourceManager::getShader(ShaderHandle handle) const
{
    return m_shaders.get(handle);
}

bool ResourceManager::hasTexture(TextureHandle handle) const
{
    return m_textures.isAlive(handle);
}

bool ResourceManager::hasFont(FontHandle handle) const
{
    return m_fonts.isAlive(handle);
}

bool ResourceManager::hasAudioClip(AudioClipHandle handle) const
{
    return m_audioClips.isAlive(handle);
}

bool ResourceManager::hasShader(ShaderHandle handle) const
{
    return m_shaders.isAlive(handle);
}

bool ResourceManager::unloadTexture(TextureHandle handle)
{
    return m_textures.release(handle, [this](TextureResource &resource) {
        if (m_textureBackend.destroy && resource.backend) {
            m_textureBackend.destroy(resource);
        }
        resource.backend = nullptr;
    });
}

bool ResourceManager::unloadFont(FontHandle handle)
{
    return m_fonts.release(handle);
}

bool ResourceManager::unloadAudioClip(AudioClipHandle handle)
{
    return m_audioClips.release(handle);
}

bool ResourceManager::unloadShader(ShaderHandle handle)
{
    return m_shaders.release(handle);
}

void ResourceManager::clear()
{
    m_textures.clear([this](TextureResource &resource) {
        if (m_textureBackend.destroy && resource.backend) {
            m_textureBackend.destroy(resource);
        }
        resource.backend = nullptr;
    });
    m_fonts.clear();
    m_audioClips.clear();
    m_shaders.clear();
}

} // namespace kaira::runtime
