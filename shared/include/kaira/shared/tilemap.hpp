// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <kaira/shared/components.hpp>
#include <kaira/shared/math.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace kaira::shared
{

/// per-cell orientation flags matching Tiled's GID flip bits
enum class TileFlipFlags : std::uint8_t
{
    None = 0,
    Horizontal = 1 << 0,
    Vertical = 1 << 1,
    Diagonal = 1 << 2,
};

/// single tile placement within a `TileLayer`
struct TileCell
{
    std::uint32_t localId = 0;      ///< 0-based tile index inside its tileset
    std::int32_t tilesetIndex = -1; ///< index into `TilemapData::tilesets`, or -1 when empty
    std::uint8_t flipFlags = 0;     ///< bitmask of `TileFlipFlags`
};

/// single frame in an animated tile sequence
struct TileAnimationFrame
{
    std::uint32_t localId = 0;     ///< tile index within the owning tileset
    std::uint32_t durationMs = 100; ///< frame display duration in milliseconds
};

/// axis-aligned or polygonal collision shape attached to a tile in a tileset
struct TileCollisionShape
{
    Vec2 position{0.0f, 0.0f}; ///< offset in pixels from the tile's top-left corner
    Vec2 size{0.0f, 0.0f};     ///< width and height in pixels for box/ellipse shapes
    bool isEllipse = false;    ///< true when the shape represents an ellipse/circle
    bool isPolyline = false;   ///< true for open polylines (false for closed polygons)
    std::vector<Vec2> polygon; ///< non-empty for polygon/polyline shapes (relative to `position`, in pixels)
};

/// resolved tileset metadata referenced by `TilemapData`
struct TilesetInfo
{
    std::string name;               ///< display name from Tiled
    std::string texturePath;        ///< project-relative path to the atlas image
    std::uint32_t tileWidth = 0;    ///< single tile width in pixels
    std::uint32_t tileHeight = 0;   ///< single tile height in pixels
    std::uint32_t columns = 0;      ///< number of tile columns in the atlas
    std::uint32_t tileCount = 0;    ///< total tiles in the tileset
    std::uint32_t spacing = 0;      ///< pixel gap between tiles in the atlas
    std::uint32_t margin = 0;       ///< outer pixel border around the atlas
    /// per-tile animation sequences keyed by `localId`
    std::vector<std::pair<std::uint32_t, std::vector<TileAnimationFrame>>> animations;
    /// per-tile collision shapes keyed by `localId`
    std::vector<std::pair<std::uint32_t, std::vector<TileCollisionShape>>> collisions;
};

/// grid of tile placements forming one layer of a `TilemapData`
struct TileLayer
{
    std::string name;            ///< layer name from Tiled
    std::uint32_t width = 0;     ///< width in tiles
    std::uint32_t height = 0;    ///< height in tiles
    Vec2 offset{0.0f, 0.0f};     ///< layer offset in map pixels
    float opacity = 1.0f;        ///< layer opacity multiplier (0..1)
    int sortOrder = 0;           ///< relative sorting offset added to `TilemapComponent::baseLayer`
    bool visible = true;         ///< whether the layer should be rendered
    std::vector<TileCell> cells; ///< row-major tile cells (`cells.size() == width * height`)
};

/// custom property read from a map, layer, or object
struct MapProperty
{
    std::string name;    ///< property key
    OverrideValue value; ///< typed property value
};

/// single object from a Tiled object layer
struct MapObject
{
    std::uint32_t id = 0;               ///< Tiled object id
    std::string name;                   ///< object display name
    std::string type;                   ///< Tiled class/type field
    Vec2 position{0.0f, 0.0f};          ///< top-left (or point) position in map pixels
    Vec2 size{0.0f, 0.0f};              ///< width and height in map pixels
    float rotation = 0.0f;              ///< clockwise rotation in radians
    bool isPoint = false;               ///< true for point markers
    bool isEllipse = false;             ///< true for ellipse/circle shapes
    bool isPolyline = false;            ///< true for open polylines (false for closed polygons)
    std::vector<Vec2> polygon;          ///< non-empty for polygon/polyline objects (relative to `position`)
    std::vector<MapProperty> properties; ///< custom properties attached to this object
};

/// collection of objects forming one object layer of a `TilemapData`
struct ObjectLayer
{
    std::string name;                   ///< layer name from Tiled
    bool visible = true;                ///< whether the layer is visible in Tiled
    bool isCollision = false;           ///< true when marked with `collision = true` or named Collision(s)
    std::vector<MapObject> objects;     ///< objects belonging to this layer
    std::vector<MapProperty> properties; ///< custom properties attached to this layer
};

/// engine-owned 2D tilemap representation decoupled from any external parser library
struct TilemapData
{
    std::uint32_t width = 0;      ///< map width in tiles
    std::uint32_t height = 0;     ///< map height in tiles
    std::uint32_t tileWidth = 0;  ///< base tile width in pixels
    std::uint32_t tileHeight = 0; ///< base tile height in pixels
    std::vector<TilesetInfo> tilesets;
    std::vector<TileLayer> tileLayers;
    std::vector<ObjectLayer> objectLayers;
    std::vector<MapProperty> properties;

    /// returns the effective pixels-per-unit scale (uses `tileWidth` when `configured <= 0`)
    [[nodiscard]] float resolvePixelsPerUnit(float configured) const
    {
        if (configured > 0.0f) {
            return configured;
        }
        return tileWidth > 0 ? static_cast<float>(tileWidth) : 16.0f;
    }
};

} // namespace kaira::shared
