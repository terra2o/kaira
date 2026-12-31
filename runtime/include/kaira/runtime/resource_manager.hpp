// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include "kaira/runtime/asset_source.hpp"
#include "kaira/runtime/resource_cache.hpp"
#include "kaira/runtime/resource_handle.hpp"
#include "kaira/shared/components.hpp"
#include "kaira/shared/project.hpp"
#include "kaira/shared/tilemap.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kaira::runtime
{

class FontLoader;

/// metadata for a loaded texture resource
struct TextureResource {
    std::string path; ///< source path or cache key
    uint32_t width = 0; ///< image width in pixels
    uint32_t height = 0; ///< image height in pixels
    void *backend = nullptr; ///< opaque renderer-owned handle (e.g. `VulkanTexture*`)
};

/// loaded font resource validated by FreeType with raw file bytes retained for memory-based consumers (e.g. UI backends)
struct FontResource {
    std::string path; ///< resolved source path or cache key
    std::string familyName; ///< family name reported by FreeType for face 0
    std::string styleName; ///< style name reported by FreeType for face 0
    int32_t numFaces = 0; ///< total number of faces contained in the font file
    int32_t numGlyphs = 0; ///< number of glyphs in face 0
    int32_t unitsPerEm = 0; ///< font design units per em (0 for bitmap-only fonts)
    int32_t ascender = 0; ///< typographic ascender in font design units
    int32_t descender = 0; ///< typographic descender in font design units
    int32_t height = 0; ///< recommended line height in font design units
    std::vector<uint8_t> data; ///< raw font file bytes retained so consumers can create faces without re-reading disk
};

/// loaded audio clip resource validated by miniaudio with raw encoded bytes retained for memory-backed playback
struct AudioClipResource {
    std::string path; ///< resolved source path or cache key
    uint32_t sampleRate = 0; ///< sample rate in Hz reported by the decoder
    uint32_t channels = 0; ///< channel count reported by the decoder
    uint64_t frameCount = 0; ///< total PCM frame count (0 if unknown for the format)
    double durationSeconds = 0.0; ///< clip duration in seconds derived from frameCount / sampleRate
    std::vector<uint8_t> data; ///< raw encoded audio bytes retained for memory-backed playback or streaming
};

/// loaded SPIR-V shader resource validated from disk
struct ShaderResource {
    std::string path; ///< resolved source path or cache key
    uint32_t spirvVersion = 0; ///< SPIR-V version word from header
    uint32_t generator = 0; ///< SPIR-V generator magic word from header
    uint32_t bound = 0; ///< SPIR-V id bound from header
    uint64_t version = 1; ///< incremented on reload so renderer caches can detect changes
    std::vector<uint32_t> code; ///< validated SPIR-V bytecode words
    void *backend = nullptr; ///< opaque renderer-owned handle (e.g. `VulkanSpritePipeline*`)
};

/// loaded 2D tilemap resource parsed into engine-owned `shared::TilemapData`
struct TilemapResource {
    std::string path; ///< resolved source path or cache key
    shared::TilemapData data; ///< parsed tilesets, tile layers, objects, and properties
    uint64_t version = 1; ///< incremented on reload so physics/render caches can detect changes
};

/// backend hooks used by `ResourceManager` to create and destroy GPU textures
struct TextureBackend {
    /// loads a texture from `path` using `filter` and populates `outResource`; returns false on failure
    std::function<bool(const std::string &path, shared::TextureFilter filter, TextureResource &outResource, std::string *outError)> load;
    /// optional hook to load a texture from raw encoded bytes (used when reading from packed asset sources)
    std::function<bool(const uint8_t *data,
                       size_t size,
                       const std::string &sourceName,
                       shared::TextureFilter filter,
                       TextureResource &outResource,
                       std::string *outError)>
        loadFromMemory;
    /// releases renderer-owned data associated with `resource`
    std::function<void(TextureResource &resource)> destroy;
};

/// backend hooks used by `ResourceManager` to create and destroy GPU shader pipelines
struct ShaderBackend {
    /// creates renderer-owned state for `resource`; returns false on failure
    std::function<bool(ShaderResource &resource, std::string *outError)> create;
    /// releases renderer-owned state associated with `resource`
    std::function<void(ShaderResource &resource)> destroy;
};

/// centralized runtime cache for textures, fonts, audio clips, and shaders with explicit lifetime management
class ResourceManager
{
public:
    ResourceManager();
    ~ResourceManager();

    ResourceManager(const ResourceManager &) = delete;
    ResourceManager &operator=(const ResourceManager &) = delete;

    /// installs the texture backend callbacks (must outlive any loaded textures)
    void setTextureBackend(TextureBackend backend);
    /// installs the shader backend callbacks (must outlive any loaded shaders)
    void setShaderBackend(ShaderBackend backend);

    /// installs an explicit asset source (e.g. a `ZipAssetSource` for packed builds)
    void setAssetSource(std::shared_ptr<AssetSource> source);
    /// returns the active asset source, or nullptr if unset
    [[nodiscard]] std::shared_ptr<AssetSource> assetSource() const;
    /// returns true when the active asset source is archive-backed
    [[nodiscard]] bool isPacked() const;
    /// returns true when `path` exists in the active asset source (or on disk if absolute)
    [[nodiscard]] bool assetExists(std::string_view path) const;
    /// reads raw binary bytes for `path` through the active asset source
    bool readAssetBytes(std::string_view path, std::vector<uint8_t> &outData, std::string *outError = nullptr) const;
    /// reads UTF-8 text for `path` through the active asset source
    bool readAssetText(std::string_view path, std::string &outText, std::string *outError = nullptr) const;

    /// sets the base directory (typically the folder containing `project.kaira`) used to resolve relative asset paths
    void setProjectRoot(std::filesystem::path root);
    /// sets the default sampling filter applied when loading textures (clears cached textures on change)
    void setDefaultTextureFilter(shared::TextureFilter filter);
    /// returns the active default texture sampling filter
    [[nodiscard]] shared::TextureFilter defaultTextureFilter() const;
    /// returns the configured project root directory, or an empty path if unset
    [[nodiscard]] const std::filesystem::path &projectRoot() const;
    /// resolves `path` relative to `projectRoot()` when it is relative and a root is set
    [[nodiscard]] std::string resolveAssetPath(std::string_view path) const;

    /// loads (or returns the cached handle for) a texture at `path` with optional sampling filter override
    TextureHandle loadTexture(const std::string &path,
                              std::string *outError = nullptr,
                              shared::TextureFilterOverride filterOverride = shared::TextureFilterOverride::Inherit);
    /// loads and validates (or returns the cached handle for) a font at `path` via FreeType
    FontHandle loadFont(const std::string &path, std::string *outError = nullptr);
    /// loads and validates (or returns the cached handle for) an audio clip at `path` via miniaudio
    AudioClipHandle loadAudioClip(const std::string &path, std::string *outError = nullptr);
    /// loads (or returns the cached handle for) a shader at `path`
    ShaderHandle loadShader(const std::string &path, std::string *outError = nullptr);
    /// reloads a cached SPIR-V shader from disk in place (preserving its handle when already loaded)
    bool reloadShader(const std::string &path, std::string *outError = nullptr);
    /// loads (or returns the cached handle for) a Tiled `.tmx` tilemap at `path`
    TilemapHandle loadTilemap(const std::string &path, std::string *outError = nullptr);
    /// reloads a cached tilemap from disk in place (preserving its handle when already loaded)
    bool reloadTilemap(const std::string &path, std::string *outError = nullptr);
    /// reloads every currently cached tilemap from disk in place; returns true if at least one succeeded
    bool reloadAllTilemaps();

    /// returns the cached texture record, or nullptr if `handle` is invalid/stale
    [[nodiscard]] TextureResource *getTexture(TextureHandle handle);
    /// returns the cached texture record (const), or nullptr if `handle` is invalid/stale
    [[nodiscard]] const TextureResource *getTexture(TextureHandle handle) const;
    /// returns the cached font record, or nullptr if `handle` is invalid/stale
    [[nodiscard]] const FontResource *getFont(FontHandle handle) const;
    /// returns the cached audio clip record, or nullptr if `handle` is invalid/stale
    [[nodiscard]] const AudioClipResource *getAudioClip(AudioClipHandle handle) const;
    /// returns the cached shader record, or nullptr if `handle` is invalid/stale
    [[nodiscard]] const ShaderResource *getShader(ShaderHandle handle) const;
    /// returns the cached tilemap record, or nullptr if `handle` is invalid/stale
    [[nodiscard]] const TilemapResource *getTilemap(TilemapHandle handle) const;

    /// returns true when `handle` refers to a live cached texture
    [[nodiscard]] bool hasTexture(TextureHandle handle) const;
    /// returns true when `handle` refers to a live cached font
    [[nodiscard]] bool hasFont(FontHandle handle) const;
    /// returns true when `handle` refers to a live cached audio clip
    [[nodiscard]] bool hasAudioClip(AudioClipHandle handle) const;
    /// returns true when `handle` refers to a live cached shader
    [[nodiscard]] bool hasShader(ShaderHandle handle) const;
    /// returns true when `handle` refers to a live cached tilemap
    [[nodiscard]] bool hasTilemap(TilemapHandle handle) const;

    /// releases a cached texture and destroys its backend allocation if present
    bool unloadTexture(TextureHandle handle);
    /// releases a cached font
    bool unloadFont(FontHandle handle);
    /// releases a cached audio clip
    bool unloadAudioClip(AudioClipHandle handle);
    /// releases a cached shader
    bool unloadShader(ShaderHandle handle);
    /// releases a cached tilemap
    bool unloadTilemap(TilemapHandle handle);

    /// releases all cached resources across every category
    void clear();

private:
    std::filesystem::path m_projectRoot;
    std::shared_ptr<AssetSource> m_assetSource;
    shared::TextureFilter m_defaultTextureFilter = shared::TextureFilter::Linear;
    TextureBackend m_textureBackend;
    ShaderBackend m_shaderBackend;
    std::unique_ptr<FontLoader> m_fontLoader;
    ResourceCache<TextureResource, TextureTag> m_textures;
    ResourceCache<FontResource, FontTag> m_fonts;
    ResourceCache<AudioClipResource, AudioClipTag> m_audioClips;
    ResourceCache<ShaderResource, ShaderTag> m_shaders;
    ResourceCache<TilemapResource, TilemapTag> m_tilemaps;
};

} // namespace kaira::runtime
