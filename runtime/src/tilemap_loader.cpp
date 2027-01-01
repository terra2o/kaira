// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/tilemap_loader.hpp"

#include "kaira/runtime/asset_source.hpp"

#include <tmxlite/LayerGroup.hpp>
#include <tmxlite/Map.hpp>
#include <tmxlite/ObjectGroup.hpp>
#include <tmxlite/Property.hpp>
#include <tmxlite/TileLayer.hpp>
#include <tmxlite/Tileset.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kaira::runtime
{

namespace
{

constexpr float kPi = 3.14159265358979323846f;

void setError(std::string *outError, const std::string &message)
{
    if (outError != nullptr) {
        *outError = message;
    }
}

std::string toLowerAscii(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string normalizeAssetPath(const std::string &rawPath, const std::filesystem::path &projectRoot)
{
    if (rawPath.empty()) {
        return {};
    }

    const std::filesystem::path input = std::filesystem::path(rawPath).lexically_normal();
    if (!projectRoot.empty() && input.is_absolute()) {
        std::error_code ec;
        std::filesystem::path canonInput = std::filesystem::weakly_canonical(input, ec);
        if (ec) {
            canonInput = input;
            ec.clear();
        }
        std::filesystem::path canonRoot = std::filesystem::weakly_canonical(projectRoot, ec);
        if (ec) {
            canonRoot = projectRoot.lexically_normal();
            ec.clear();
        }
        const std::filesystem::path rel = std::filesystem::relative(canonInput, canonRoot, ec);
        if (!ec && !rel.empty()) {
            return rel.generic_string();
        }
    }
    return input.generic_string();
}

std::optional<shared::MapProperty> convertProperty(const tmx::Property &prop)
{
    shared::MapProperty out;
    out.name = prop.getName();

    switch (prop.getType()) {
    case tmx::Property::Type::Boolean:
        out.value = prop.getBoolValue();
        return out;
    case tmx::Property::Type::Int:
        out.value = prop.getIntValue();
        return out;
    case tmx::Property::Type::Float:
        out.value = prop.getFloatValue();
        return out;
    case tmx::Property::Type::String:
        out.value = prop.getStringValue();
        return out;
    case tmx::Property::Type::File:
        out.value = prop.getFileValue();
        return out;
    case tmx::Property::Type::Colour: {
        const auto c = prop.getColourValue();
        out.value = shared::Vec4{
            static_cast<float>(c.r) / 255.0f,
            static_cast<float>(c.g) / 255.0f,
            static_cast<float>(c.b) / 255.0f,
            static_cast<float>(c.a) / 255.0f,
        };
        return out;
    }
    case tmx::Property::Type::Object:
        out.value = prop.getObjectValue();
        return out;
    case tmx::Property::Type::Class:
    case tmx::Property::Type::Undef:
        return std::nullopt;
    }
    return std::nullopt;
}

std::vector<shared::MapProperty> convertProperties(const std::vector<tmx::Property> &props)
{
    std::vector<shared::MapProperty> out;
    out.reserve(props.size());
    for (const auto &prop : props) {
        if (auto converted = convertProperty(prop)) {
            out.push_back(std::move(*converted));
        }
    }
    return out;
}

std::uint8_t convertFlipFlags(std::uint8_t tmxFlags)
{
    std::uint8_t flags = 0;
    if ((tmxFlags & tmx::TileLayer::FlipFlag::Horizontal) != 0) {
        flags |= static_cast<std::uint8_t>(shared::TileFlipFlags::Horizontal);
    }
    if ((tmxFlags & tmx::TileLayer::FlipFlag::Vertical) != 0) {
        flags |= static_cast<std::uint8_t>(shared::TileFlipFlags::Vertical);
    }
    if ((tmxFlags & tmx::TileLayer::FlipFlag::Diagonal) != 0) {
        flags |= static_cast<std::uint8_t>(shared::TileFlipFlags::Diagonal);
    }
    return flags;
}

std::int32_t findTilesetIndexForGid(const std::vector<tmx::Tileset> &tilesets, std::uint32_t gid, std::uint32_t &outLocalId)
{
    if (gid == 0) {
        outLocalId = 0;
        return -1;
    }

    // find the tileset with the highest firstGID <= gid
    std::int32_t bestIndex = -1;
    std::uint32_t bestFirstGid = 0;
    for (std::size_t i = 0; i < tilesets.size(); ++i) {
        const std::uint32_t firstGid = tilesets[i].getFirstGID();
        if (gid >= firstGid && firstGid >= bestFirstGid) {
            bestIndex = static_cast<std::int32_t>(i);
            bestFirstGid = firstGid;
        }
    }

    if (bestIndex < 0) {
        outLocalId = 0;
        return -1;
    }

    outLocalId = gid - bestFirstGid;
    return bestIndex;
}

shared::TileCollisionShape convertTileCollisionObject(const tmx::Object &obj)
{
    shared::TileCollisionShape shape;
    const auto pos = obj.getPosition();
    const auto aabb = obj.getAABB();
    shape.position = {pos.x, pos.y};
    shape.size = {aabb.width, aabb.height};
    shape.isEllipse = (obj.getShape() == tmx::Object::Shape::Ellipse);
    shape.isPolyline = (obj.getShape() == tmx::Object::Shape::Polyline);

    if (obj.getShape() == tmx::Object::Shape::Polygon || obj.getShape() == tmx::Object::Shape::Polyline) {
        const auto &pts = obj.getPoints();
        shape.polygon.reserve(pts.size());
        for (const auto &pt : pts) {
            shape.polygon.emplace_back(pt.x, pt.y);
        }
    }

    return shape;
}

shared::TilesetInfo convertTileset(const tmx::Tileset &ts, const std::filesystem::path &projectRoot)
{
    shared::TilesetInfo info;
    info.name = ts.getName();
    info.texturePath = normalizeAssetPath(ts.getImagePath(), projectRoot);
    info.tileWidth = ts.getTileSize().x;
    info.tileHeight = ts.getTileSize().y;
    info.columns = ts.getColumnCount();
    info.tileCount = ts.getTileCount();
    info.spacing = ts.getSpacing();
    info.margin = ts.getMargin();

    for (const auto &tile : ts.getTiles()) {
        if (!tile.animation.frames.empty()) {
            std::vector<shared::TileAnimationFrame> frames;
            frames.reserve(tile.animation.frames.size());
            for (const auto &f : tile.animation.frames) {
                frames.push_back(shared::TileAnimationFrame{f.tileID, f.duration});
            }
            info.animations.emplace_back(tile.ID, std::move(frames));
        }

        if (!tile.objectGroup.getObjects().empty()) {
            std::vector<shared::TileCollisionShape> shapes;
            shapes.reserve(tile.objectGroup.getObjects().size());
            for (const auto &obj : tile.objectGroup.getObjects()) {
                shapes.push_back(convertTileCollisionObject(obj));
            }
            info.collisions.emplace_back(tile.ID, std::move(shapes));
        }
    }

    return info;
}

bool isCollisionObjectLayer(const std::string &layerName, const std::vector<shared::MapProperty> &props)
{
    for (const auto &prop : props) {
        if (toLowerAscii(prop.name) == "collision") {
            if (const auto *flag = std::get_if<bool>(&prop.value)) {
                return *flag;
            }
        }
    }

    const std::string lower = toLowerAscii(layerName);
    return lower == "collision" || lower == "collisions";
}

bool isOccluderObjectLayer(const std::string &layerName, const std::vector<shared::MapProperty> &props)
{
    for (const auto &prop : props) {
        if (toLowerAscii(prop.name) == "occluder") {
            if (const auto *flag = std::get_if<bool>(&prop.value)) {
                return *flag;
            }
        }
    }

    const std::string lower = toLowerAscii(layerName);
    return lower == "occluder" || lower == "occluders";
}

shared::MapObject convertMapObject(const tmx::Object &obj)
{
    shared::MapObject out;
    out.id = obj.getUID();
    out.name = obj.getName();
    out.type = obj.getClass();
    const auto pos = obj.getPosition();
    const auto aabb = obj.getAABB();
    out.position = {pos.x, pos.y};
    out.size = {aabb.width, aabb.height};
    out.rotation = obj.getRotation() * (kPi / 180.0f);
    out.isPoint = (obj.getShape() == tmx::Object::Shape::Point);
    out.isEllipse = (obj.getShape() == tmx::Object::Shape::Ellipse);
    out.isPolyline = (obj.getShape() == tmx::Object::Shape::Polyline);

    if (obj.getShape() == tmx::Object::Shape::Polygon || obj.getShape() == tmx::Object::Shape::Polyline) {
        const auto &pts = obj.getPoints();
        out.polygon.reserve(pts.size());
        for (const auto &pt : pts) {
            out.polygon.emplace_back(pt.x, pt.y);
        }
    }

    out.properties = convertProperties(obj.getProperties());
    return out;
}

void collectLayer(const tmx::Layer &layer, const std::vector<tmx::Tileset> &tilesets, int &nextSortOrder, shared::TilemapData &outData)
{
    switch (layer.getType()) {
    case tmx::Layer::Type::Tile: {
        const auto &tileLayer = layer.getLayerAs<tmx::TileLayer>();
        shared::TileLayer outLayer;
        outLayer.name = tileLayer.getName();
        outLayer.width = tileLayer.getSize().x;
        outLayer.height = tileLayer.getSize().y;
        outLayer.offset = {static_cast<float>(tileLayer.getOffset().x), static_cast<float>(tileLayer.getOffset().y)};
        outLayer.opacity = tileLayer.getOpacity();
        outLayer.visible = tileLayer.getVisible();
        outLayer.sortOrder = nextSortOrder++;

        const auto &srcTiles = tileLayer.getTiles();
        outLayer.cells.reserve(srcTiles.size());
        for (const auto &t : srcTiles) {
            shared::TileCell cell;
            std::uint32_t localId = 0;
            cell.tilesetIndex = findTilesetIndexForGid(tilesets, t.ID, localId);
            cell.localId = localId;
            cell.flipFlags = convertFlipFlags(t.flipFlags);
            outLayer.cells.push_back(cell);
        }

        outData.tileLayers.push_back(std::move(outLayer));
        break;
    }
    case tmx::Layer::Type::Object: {
        const auto &objGroup = layer.getLayerAs<tmx::ObjectGroup>();
        shared::ObjectLayer outLayer;
        outLayer.name = objGroup.getName();
        outLayer.visible = objGroup.getVisible();
        outLayer.properties = convertProperties(objGroup.getProperties());
        outLayer.isCollision = isCollisionObjectLayer(outLayer.name, outLayer.properties);
        outLayer.isOccluder = isOccluderObjectLayer(outLayer.name, outLayer.properties);

        const auto &objs = objGroup.getObjects();
        outLayer.objects.reserve(objs.size());
        for (const auto &obj : objs) {
            outLayer.objects.push_back(convertMapObject(obj));
        }

        outData.objectLayers.push_back(std::move(outLayer));
        break;
    }
    case tmx::Layer::Type::Group: {
        const auto &group = layer.getLayerAs<tmx::LayerGroup>();
        for (const auto &child : group.getLayers()) {
            collectLayer(*child, tilesets, nextSortOrder, outData);
        }
        break;
    }
    case tmx::Layer::Type::Image:
        break;
    }
}

} // namespace

bool convertLoadedMap(const tmx::Map &map,
                      const std::string &sourceName,
                      const std::filesystem::path &projectRoot,
                      shared::TilemapData &outData,
                      std::string *outError)
{
    if (map.getOrientation() != tmx::Orientation::Orthogonal) {
        setError(outError, "only orthogonal TMX maps are currently supported: " + sourceName);
        return false;
    }

    shared::TilemapData data;
    data.width = map.getTileCount().x;
    data.height = map.getTileCount().y;
    data.tileWidth = map.getTileSize().x;
    data.tileHeight = map.getTileSize().y;
    data.properties = convertProperties(map.getProperties());

    const auto &tilesets = map.getTilesets();
    data.tilesets.reserve(tilesets.size());
    for (const auto &ts : tilesets) {
        data.tilesets.push_back(convertTileset(ts, projectRoot));
    }

    int nextSortOrder = 0;
    for (const auto &layer : map.getLayers()) {
        collectLayer(*layer, tilesets, nextSortOrder, data);
    }

    outData = std::move(data);
    return true;
}

bool loadTmxMap(const std::filesystem::path &tmxPath, const std::filesystem::path &projectRoot, shared::TilemapData &outData, std::string *outError)
{
    if (tmxPath.empty()) {
        setError(outError, "tilemap path is empty");
        return false;
    }

    tmx::Map map;
    if (!map.load(tmxPath.string())) {
        setError(outError, "failed to load TMX map: " + tmxPath.string());
        return false;
    }

    return convertLoadedMap(map, tmxPath.string(), projectRoot, outData, outError);
}

std::string resolveRelativeSourcePath(const std::filesystem::path &baseDir, const std::string &relativeRef)
{
    if (relativeRef.empty()) {
        return {};
    }
    const std::filesystem::path combined = (baseDir.empty() ? std::filesystem::path(relativeRef) : (baseDir / relativeRef)).lexically_normal();
    return combined.generic_string();
}

std::string makeRelativeToDir(const std::filesystem::path &baseDir, const std::string &assetPath)
{
    if (assetPath.empty()) {
        return {};
    }
    if (baseDir.empty()) {
        return assetPath;
    }
    std::error_code ec;
    const std::filesystem::path rel = std::filesystem::relative(assetPath, baseDir, ec);
    if (!ec && !rel.empty()) {
        return rel.generic_string();
    }
    return assetPath;
}

bool extractXmlAttribute(std::string_view tag, std::string_view attrName, std::string &outValue)
{
    std::size_t pos = 0;
    while (pos < tag.size()) {
        const std::size_t found = tag.find(attrName, pos);
        if (found == std::string_view::npos) {
            return false;
        }
        const bool boundaryBefore = (found == 0) || std::isspace(static_cast<unsigned char>(tag[found - 1]));
        std::size_t cursor = found + attrName.size();
        while (cursor < tag.size() && std::isspace(static_cast<unsigned char>(tag[cursor]))) {
            ++cursor;
        }
        if (!boundaryBefore || cursor >= tag.size() || tag[cursor] != '=') {
            pos = found + attrName.size();
            continue;
        }
        ++cursor;
        while (cursor < tag.size() && std::isspace(static_cast<unsigned char>(tag[cursor]))) {
            ++cursor;
        }
        if (cursor >= tag.size() || (tag[cursor] != '"' && tag[cursor] != '\'')) {
            pos = cursor;
            continue;
        }
        const char quote = tag[cursor++];
        const std::size_t endQuote = tag.find(quote, cursor);
        if (endQuote == std::string_view::npos) {
            return false;
        }
        outValue.assign(tag.substr(cursor, endQuote - cursor));
        return true;
    }
    return false;
}

std::string rewriteTsxImageSources(const std::string &tsxXml, const std::filesystem::path &tsxDir, const std::filesystem::path &tmxDir)
{
    std::string out;
    out.reserve(tsxXml.size());
    std::size_t pos = 0;

    while (pos < tsxXml.size()) {
        const std::size_t imgStart = tsxXml.find("<image", pos);
        if (imgStart == std::string::npos) {
            out.append(tsxXml, pos, std::string::npos);
            break;
        }
        out.append(tsxXml, pos, imgStart - pos);
        const bool validTag = (imgStart + 6 < tsxXml.size())
            && (std::isspace(static_cast<unsigned char>(tsxXml[imgStart + 6])) || tsxXml[imgStart + 6] == '/' || tsxXml[imgStart + 6] == '>');
        const std::size_t tagEnd = tsxXml.find('>', imgStart);
        if (!validTag || tagEnd == std::string::npos) {
            out.append(tsxXml, imgStart, 6);
            pos = imgStart + 6;
            continue;
        }

        const std::string tag = tsxXml.substr(imgStart, tagEnd - imgStart + 1);
        std::string sourceAttr;
        if (!extractXmlAttribute(tag, "source", sourceAttr) || sourceAttr.empty()) {
            out.append(tag);
            pos = tagEnd + 1;
            continue;
        }

        const std::string assetPath = resolveRelativeSourcePath(tsxDir, sourceAttr);
        const std::string rewritten = makeRelativeToDir(tmxDir, assetPath);

        const std::string doubleQuoted = "source=\"" + sourceAttr + "\"";
        const std::string singleQuoted = "source='" + sourceAttr + "'";
        std::string updatedTag = tag;
        if (const std::size_t dqPos = updatedTag.find(doubleQuoted); dqPos != std::string::npos) {
            updatedTag.replace(dqPos, doubleQuoted.size(), "source=\"" + rewritten + "\"");
        } else if (const std::size_t sqPos = updatedTag.find(singleQuoted); sqPos != std::string::npos) {
            updatedTag.replace(sqPos, singleQuoted.size(), "source='" + rewritten + "'");
        }

        out.append(updatedTag);
        pos = tagEnd + 1;
    }

    return out;
}

bool inlineExternalTilesets(const AssetSource &source,
                            const std::string &tmxXml,
                            const std::filesystem::path &tmxDir,
                            std::string &outXml,
                            std::string *outError)
{
    std::string out;
    out.reserve(tmxXml.size());
    std::size_t pos = 0;

    while (pos < tmxXml.size()) {
        const std::size_t tagStart = tmxXml.find("<tileset", pos);
        if (tagStart == std::string::npos) {
            out.append(tmxXml, pos, std::string::npos);
            break;
        }
        out.append(tmxXml, pos, tagStart - pos);
        const bool validTag = (tagStart + 8 < tmxXml.size())
            && (std::isspace(static_cast<unsigned char>(tmxXml[tagStart + 8])) || tmxXml[tagStart + 8] == '/' || tmxXml[tagStart + 8] == '>');
        const std::size_t tagEnd = tmxXml.find('>', tagStart);
        if (!validTag || tagEnd == std::string::npos) {
            out.append(tmxXml, tagStart, 8);
            pos = tagStart + 8;
            continue;
        }

        const std::string tag = tmxXml.substr(tagStart, tagEnd - tagStart + 1);
        std::string tsxRef;
        if (!extractXmlAttribute(tag, "source", tsxRef) || tsxRef.empty()) {
            out.append(tag);
            pos = tagEnd + 1;
            continue;
        }

        std::string firstGid;
        extractXmlAttribute(tag, "firstgid", firstGid);

        // consume optional empty </tileset> closing tag when not self-closing
        std::size_t nextPos = tagEnd + 1;
        const bool selfClosing = (tag.size() >= 2 && tag[tag.size() - 2] == '/');
        if (!selfClosing) {
            const std::size_t closePos = tmxXml.find("</tileset>", nextPos);
            if (closePos != std::string::npos) {
                nextPos = closePos + 10;
            }
        }

        const std::string tsxAssetPath = resolveRelativeSourcePath(tmxDir, tsxRef);
        std::string tsxText;
        std::string readErr;
        if (!source.readTextFile(tsxAssetPath, tsxText, &readErr)) {
            setError(outError, "failed to load external TSX tileset '" + tsxAssetPath + "': " + readErr);
            return false;
        }

        // strip leading xml declaration so the inlined element stays valid
        std::size_t tsxStart = tsxText.find("<tileset");
        if (tsxStart == std::string::npos) {
            setError(outError, "external TSX tileset has no <tileset> element: " + tsxAssetPath);
            return false;
        }
        std::string tsxFragment = tsxText.substr(tsxStart);
        if (!firstGid.empty()) {
            const std::size_t firstTagEnd = tsxFragment.find('>');
            if (firstTagEnd != std::string::npos) {
                const std::string_view openTag(tsxFragment.data(), firstTagEnd + 1);
                std::string existingGid;
                if (!extractXmlAttribute(openTag, "firstgid", existingGid)) {
                    tsxFragment.insert(8, " firstgid=\"" + firstGid + "\"");
                }
            }
        }

        const std::filesystem::path tsxDir = std::filesystem::path(tsxAssetPath).parent_path();
        out.append(rewriteTsxImageSources(tsxFragment, tsxDir, tmxDir));
        pos = nextPos;
    }

    outXml = std::move(out);
    return true;
}

bool loadTmxMapFromStringImpl(const std::string &xmlText,
                              const std::filesystem::path &workingDir,
                              const std::filesystem::path &projectRoot,
                              const std::string &sourceName,
                              shared::TilemapData &outData,
                              std::string *outError)
{
    if (xmlText.empty()) {
        setError(outError, "tilemap data is empty: " + sourceName);
        return false;
    }

    tmx::Map map;
    if (!map.loadFromString(xmlText, workingDir.string())) {
        setError(outError, "failed to parse TMX map: " + sourceName);
        return false;
    }

    return convertLoadedMap(map, sourceName, projectRoot, outData, outError);
}

bool loadTmxMapFromString(const std::string &xmlText,
                          const std::filesystem::path &workingDir,
                          const std::filesystem::path &projectRoot,
                          const std::string &sourceName,
                          shared::TilemapData &outData,
                          std::string *outError)
{
    return loadTmxMapFromStringImpl(xmlText, workingDir, projectRoot, sourceName, outData, outError);
}

bool loadTmxMapFromSource(const AssetSource &source,
                          const std::string &mapPath,
                          const std::filesystem::path &projectRoot,
                          shared::TilemapData &outData,
                          std::string *outError)
{
    if (mapPath.empty()) {
        setError(outError, "tilemap path is empty");
        return false;
    }

    std::string xmlText;
    if (!source.readTextFile(mapPath, xmlText, outError)) {
        return false;
    }

    const std::filesystem::path mapDir = std::filesystem::path(mapPath).lexically_normal().parent_path();
    std::string inlinedXml;
    if (!inlineExternalTilesets(source, xmlText, mapDir, inlinedXml, outError)) {
        return false;
    }

    return loadTmxMapFromStringImpl(inlinedXml, mapDir, projectRoot, mapPath, outData, outError);
}

} // namespace kaira::runtime
