// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace kaira::runtime
{

/// generational handle referencing a resource stored in a `ResourceCache`
template<typename Tag>
struct ResourceHandle {
    uint32_t index = 0;      ///< slot index in the cache pool
    uint32_t generation = 0; ///< slot generation; 0 denotes an invalid handle

    /// returns true when the handle refers to a potentially live slot
    [[nodiscard]] constexpr bool isValid() const noexcept
    {
        return generation != 0;
    }

    /// explicit boolean conversion matching `isValid()`
    [[nodiscard]] constexpr explicit operator bool() const noexcept
    {
        return isValid();
    }

    constexpr bool operator==(const ResourceHandle &) const noexcept = default;
};

struct TextureTag {
};
struct FontTag {
};
struct AudioClipTag {
};
struct ShaderTag {
};
struct TilemapTag {
};

/// handle to a cached 2D texture resource
using TextureHandle = ResourceHandle<TextureTag>;
/// handle to a cached font resource
using FontHandle = ResourceHandle<FontTag>;
/// handle to a cached audio clip resource
using AudioClipHandle = ResourceHandle<AudioClipTag>;
/// handle to a cached shader resource
using ShaderHandle = ResourceHandle<ShaderTag>;
/// handle to a cached tilemap resource
using TilemapHandle = ResourceHandle<TilemapTag>;

} // namespace kaira::runtime

template<typename Tag>
struct std::hash<kaira::runtime::ResourceHandle<Tag>> {
    size_t operator()(const kaira::runtime::ResourceHandle<Tag> &handle) const noexcept
    {
        const uint64_t packed = (static_cast<uint64_t>(handle.generation) << 32) | handle.index;
        return std::hash<uint64_t>{}(packed);
    }
};
