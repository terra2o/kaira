// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/resource_manager.hpp"
#include "font_loader.hpp"
#include "kaira/runtime/tilemap_loader.hpp"
#include "shader_loader.hpp"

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

ResourceManager::ResourceManager() = default;

ResourceManager::~ResourceManager()
{
    clear();
}

void ResourceManager::setTextureBackend(TextureBackend backend)
{
    m_textureBackend = std::move(backend);
}

void ResourceManager::setShaderBackend(ShaderBackend backend)
{
    m_shaderBackend = std::move(backend);
}

void ResourceManager::setProjectRoot(std::filesystem::path root)
{
    m_projectRoot = root.empty() ? std::filesystem::path{} : std::move(root).lexically_normal();
}

void ResourceManager::setDefaultTextureFilter(shared::TextureFilter filter)
{
    if (m_defaultTextureFilter == filter) {
        return;
    }
    m_defaultTextureFilter = filter;
    m_textures.clear([this](TextureResource &resource) {
        if (m_textureBackend.destroy && resource.backend) {
            m_textureBackend.destroy(resource);
        }
        resource.backend = nullptr;
    });
}

shared::TextureFilter ResourceManager::defaultTextureFilter() const
{
    return m_defaultTextureFilter;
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

TextureHandle ResourceManager::loadTexture(const std::string &path, std::string *outError, shared::TextureFilterOverride filterOverride)
{
    if (path.empty()) {
        setError(outError, "texture path is empty");
        return {};
    }

    shared::TextureFilter resolvedFilter = m_defaultTextureFilter;
    if (filterOverride == shared::TextureFilterOverride::Nearest) {
        resolvedFilter = shared::TextureFilter::Nearest;
    } else if (filterOverride == shared::TextureFilterOverride::Linear) {
        resolvedFilter = shared::TextureFilter::Linear;
    }

    const std::string resolvedPath = resolveAssetPath(path);
    const std::string cacheKey = resolvedPath + (resolvedFilter == shared::TextureFilter::Nearest ? "#nearest" : "#linear");
    if (const TextureHandle cached = m_textures.find(cacheKey)) {
        return cached;
    }

    if (!m_textureBackend.load) {
        setError(outError, "no texture backend is registered");
        return {};
    }

    TextureResource resource;
    resource.path = resolvedPath;
    if (!m_textureBackend.load(resolvedPath, resolvedFilter, resource, outError)) {
        return {};
    }

    return m_textures.insert(cacheKey, std::move(resource));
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
    if (!m_fontLoader) {
        m_fontLoader = std::make_unique<FontLoader>();
    }
    if (!m_fontLoader->load(resolvedPath, resource, outError)) {
        return {};
    }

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
    if (!loadSpirvShader(resolvedPath, resource, outError)) {
        return {};
    }

    if (m_shaderBackend.create && !m_shaderBackend.create(resource, outError)) {
        return {};
    }

    return m_shaders.insert(resolvedPath, std::move(resource));
}

bool ResourceManager::reloadShader(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "shader path is empty");
        return false;
    }

    const std::string resolvedPath = resolveAssetPath(path);
    const ShaderHandle cached = m_shaders.find(resolvedPath);
    if (!cached) {
        return loadShader(path, outError).isValid();
    }

    ShaderResource fresh;
    if (!loadSpirvShader(resolvedPath, fresh, outError)) {
        return false;
    }

    ShaderResource *resource = m_shaders.get(cached);
    if (resource == nullptr) {
        return false;
    }

    fresh.version = resource->version + 1;
    if (m_shaderBackend.create && !m_shaderBackend.create(fresh, outError)) {
        return false;
    }

    if (m_shaderBackend.destroy && resource->backend) {
        m_shaderBackend.destroy(*resource);
    }
    resource->backend = nullptr;
    *resource = std::move(fresh);
    return true;
}

TilemapHandle ResourceManager::loadTilemap(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "tilemap path is empty");
        return {};
    }

    const std::string resolvedPath = resolveAssetPath(path);
    if (const TilemapHandle cached = m_tilemaps.find(resolvedPath)) {
        return cached;
    }

    TilemapResource resource;
    resource.path = resolvedPath;
    if (!loadTmxMap(resolvedPath, m_projectRoot, resource.data, outError)) {
        return {};
    }

    return m_tilemaps.insert(resolvedPath, std::move(resource));
}

bool ResourceManager::reloadTilemap(const std::string &path, std::string *outError)
{
    if (path.empty()) {
        setError(outError, "tilemap path is empty");
        return false;
    }

    const std::string resolvedPath = resolveAssetPath(path);
    const TilemapHandle cached = m_tilemaps.find(resolvedPath);
    if (!cached) {
        return loadTilemap(path, outError).isValid();
    }

    shared::TilemapData fresh;
    if (!loadTmxMap(resolvedPath, m_projectRoot, fresh, outError)) {
        return false;
    }

    TilemapResource *resource = m_tilemaps.get(cached);
    if (resource == nullptr) {
        return false;
    }
    resource->data = std::move(fresh);
    ++resource->version;
    return true;
}

bool ResourceManager::reloadAllTilemaps()
{
    bool reloadedAny = false;
    m_tilemaps.forEach([this, &reloadedAny](TilemapResource &resource) {
        shared::TilemapData fresh;
        if (loadTmxMap(resource.path, m_projectRoot, fresh, nullptr)) {
            resource.data = std::move(fresh);
            ++resource.version;
            reloadedAny = true;
        }
    });
    return reloadedAny;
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

const TilemapResource *ResourceManager::getTilemap(TilemapHandle handle) const
{
    return m_tilemaps.get(handle);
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

bool ResourceManager::hasTilemap(TilemapHandle handle) const
{
    return m_tilemaps.isAlive(handle);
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
    return m_shaders.release(handle, [this](ShaderResource &resource) {
        if (m_shaderBackend.destroy && resource.backend) {
            m_shaderBackend.destroy(resource);
        }
        resource.backend = nullptr;
    });
}

bool ResourceManager::unloadTilemap(TilemapHandle handle)
{
    return m_tilemaps.release(handle);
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
    m_shaders.clear([this](ShaderResource &resource) {
        if (m_shaderBackend.destroy && resource.backend) {
            m_shaderBackend.destroy(resource);
        }
        resource.backend = nullptr;
    });
    m_tilemaps.clear();
}

} // namespace kaira::runtime
