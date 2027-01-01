// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "kaira/runtime/physics_world.hpp"

#include "kaira/runtime/resource_manager.hpp"
#include "kaira/runtime/runtime_scene.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace kaira::runtime
{

namespace
{

b2Vec2 toB2(shared::Vec2 v)
{
    return b2Vec2{v.x, v.y};
}

shared::Vec2 fromB2(b2Vec2 v)
{
    return shared::Vec2{v.x, v.y};
}

b2BodyType toB2BodyType(BodyType2D type)
{
    switch (type) {
    case BodyType2D::Static:
        return b2_staticBody;
    case BodyType2D::Kinematic:
        return b2_kinematicBody;
    case BodyType2D::Dynamic:
        return b2_dynamicBody;
    }
    return b2_staticBody;
}

void *encodeEntityId(shared::EntityId id)
{
    return reinterpret_cast<void *>(static_cast<std::uintptr_t>(id));
}

shared::EntityId decodeEntityId(void *userData)
{
    return static_cast<shared::EntityId>(reinterpret_cast<std::uintptr_t>(userData));
}

shared::Transform2D decomposeTransform2D(const shared::Mat3 &matrix)
{
    shared::Transform2D out;
    out.position = {matrix[2][0], matrix[2][1]};
    out.scale.x = std::hypot(matrix[0][0], matrix[0][1]);
    out.scale.y = std::hypot(matrix[1][0], matrix[1][1]);
    out.rotation = std::atan2(matrix[0][1], matrix[0][0]);
    return out;
}

shared::Transform2D resolveEntityWorldTransform(const entt::registry &registry, entt::entity entity, const shared::Transform2D &fallbackLocal)
{
    if (const auto *worldComp = registry.try_get<WorldTransformComponent>(entity)) {
        return decomposeTransform2D(worldComp->world);
    }
    return fallbackLocal;
}

b2ShapeId attachColliderShape(b2BodyId bodyId,
                              shared::EntityId entityId,
                              const shared::Transform2D &transform,
                              const shared::Collider2DComponent &collider,
                              const PhysicsMaterial2D &material)
{
    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.density = material.density;
    shapeDef.material.friction = material.friction;
    shapeDef.material.restitution = material.restitution;
    shapeDef.filter.categoryBits = material.collisionLayer;
    shapeDef.filter.maskBits = material.collisionMask;
    shapeDef.isSensor = collider.isTrigger;
    shapeDef.enableContactEvents = true;
    shapeDef.enableSensorEvents = true;
    shapeDef.userData = encodeEntityId(entityId);

    const float scaleX = std::fabs(transform.scale.x);
    const float scaleY = std::fabs(transform.scale.y);

    if (collider.shape == shared::Collider2DShape::Circle) {
        const float maxScale = scaleX > scaleY ? scaleX : scaleY;
        const b2Circle circle{toB2(collider.offset), collider.radius * maxScale};
        return b2CreateCircleShape(bodyId, &shapeDef, &circle);
    } else {
        const float halfW = collider.size.x * 0.5f * scaleX;
        const float halfH = collider.size.y * 0.5f * scaleY;
        const b2Polygon box = b2MakeOffsetBox(halfW, halfH, toB2(collider.offset), b2Rot_identity);
        return b2CreatePolygonShape(bodyId, &shapeDef, &box);
    }
}

shared::Vec2 applyTileFlipToPoint(shared::Vec2 pt, float tileW, float tileH, std::uint8_t flipFlags)
{
    const bool flipH = (flipFlags & static_cast<std::uint8_t>(shared::TileFlipFlags::Horizontal)) != 0;
    const bool flipV = (flipFlags & static_cast<std::uint8_t>(shared::TileFlipFlags::Vertical)) != 0;
    const bool flipD = (flipFlags & static_cast<std::uint8_t>(shared::TileFlipFlags::Diagonal)) != 0;

    if (flipD) {
        std::swap(pt.x, pt.y);
        std::swap(tileW, tileH);
    }
    if (flipH) {
        pt.x = tileW - pt.x;
    }
    if (flipV) {
        pt.y = tileH - pt.y;
    }
    return pt;
}

b2Vec2 rotateOffset(b2Vec2 offset, float radians)
{
    if (radians == 0.0f) {
        return offset;
    }
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return {offset.x * c - offset.y * s, offset.x * s + offset.y * c};
}

bool attachLocalBox(b2BodyId bodyId, const b2ShapeDef &shapeDef, float xLeft, float yTop, float width, float height, float rotationRadians = 0.0f)
{
    if (width <= 1e-4f || height <= 1e-4f) {
        return false;
    }
    const float halfW = width * 0.5f;
    const float halfH = height * 0.5f;
    // tiled rectangles pivot around their top-left corner (xLeft, yTop)
    const b2Vec2 localCenterOffset = rotateOffset({halfW, -halfH}, rotationRadians);
    const b2Vec2 center{xLeft + localCenterOffset.x, yTop + localCenterOffset.y};
    const b2Polygon box = b2MakeOffsetBox(halfW, halfH, center, b2MakeRot(rotationRadians));
    b2CreatePolygonShape(bodyId, &shapeDef, &box);
    return true;
}

struct AxisAlignedBox2D {
    float xLeft = 0.0f;
    float xRight = 0.0f;
    float yBottom = 0.0f;
    float yTop = 0.0f;
};

constexpr float kBoxMergeEpsilon = 1e-4f;

std::int64_t quantizeCoord(float value)
{
    return std::llround(static_cast<double>(value) / static_cast<double>(kBoxMergeEpsilon));
}

bool nearlyEqual(float a, float b)
{
    return std::fabs(a - b) <= kBoxMergeEpsilon;
}

// merges adjacent axis-aligned tile rectangles into larger boxes to eliminate internal seams
std::vector<AxisAlignedBox2D> mergeAxisAlignedBoxes(std::vector<AxisAlignedBox2D> boxes)
{
    if (boxes.size() < 2) {
        return boxes;
    }

    // pass 1: merge contiguous horizontal runs sharing [yBottom, yTop]
    std::sort(boxes.begin(), boxes.end(), [](const AxisAlignedBox2D &a, const AxisAlignedBox2D &b) {
        const auto ayb = quantizeCoord(a.yBottom);
        const auto byb = quantizeCoord(b.yBottom);
        if (ayb != byb) {
            return ayb < byb;
        }
        const auto ayt = quantizeCoord(a.yTop);
        const auto byt = quantizeCoord(b.yTop);
        if (ayt != byt) {
            return ayt < byt;
        }
        return a.xLeft < b.xLeft;
    });

    std::vector<AxisAlignedBox2D> horizontal;
    horizontal.reserve(boxes.size());
    horizontal.push_back(boxes[0]);
    for (std::size_t i = 1; i < boxes.size(); ++i) {
        AxisAlignedBox2D &current = horizontal.back();
        const AxisAlignedBox2D &next = boxes[i];
        const bool sameRow = nearlyEqual(current.yBottom, next.yBottom) && nearlyEqual(current.yTop, next.yTop);
        if (sameRow && nearlyEqual(current.xRight, next.xLeft)) {
            current.xRight = next.xRight;
        } else {
            horizontal.push_back(next);
        }
    }

    if (horizontal.size() < 2) {
        return horizontal;
    }

    // pass 2: merge stacked spans sharing [xLeft, xRight]
    std::sort(horizontal.begin(), horizontal.end(), [](const AxisAlignedBox2D &a, const AxisAlignedBox2D &b) {
        const auto axl = quantizeCoord(a.xLeft);
        const auto bxl = quantizeCoord(b.xLeft);
        if (axl != bxl) {
            return axl < bxl;
        }
        const auto axr = quantizeCoord(a.xRight);
        const auto bxr = quantizeCoord(b.xRight);
        if (axr != bxr) {
            return axr < bxr;
        }
        return a.yBottom < b.yBottom;
    });

    std::vector<AxisAlignedBox2D> merged;
    merged.reserve(horizontal.size());
    merged.push_back(horizontal[0]);
    for (std::size_t i = 1; i < horizontal.size(); ++i) {
        AxisAlignedBox2D &current = merged.back();
        const AxisAlignedBox2D &next = horizontal[i];
        const bool sameCol = nearlyEqual(current.xLeft, next.xLeft) && nearlyEqual(current.xRight, next.xRight);
        if (sameCol && nearlyEqual(current.yTop, next.yBottom)) {
            current.yTop = next.yTop;
        } else {
            merged.push_back(next);
        }
    }

    return merged;
}

std::vector<float> collectUniqueSortedCoords(const std::vector<AxisAlignedBox2D> &boxes, bool xAxis)
{
    std::vector<std::pair<std::int64_t, float>> keyed;
    keyed.reserve(boxes.size() * 2);
    for (const auto &box : boxes) {
        const float v0 = xAxis ? box.xLeft : box.yBottom;
        const float v1 = xAxis ? box.xRight : box.yTop;
        keyed.emplace_back(quantizeCoord(v0), v0);
        keyed.emplace_back(quantizeCoord(v1), v1);
    }
    std::sort(keyed.begin(), keyed.end(), [](const auto &a, const auto &b) {
        return a.first < b.first;
    });

    std::vector<float> unique;
    unique.reserve(keyed.size());
    std::int64_t lastKey = 0;
    for (std::size_t i = 0; i < keyed.size(); ++i) {
        if (i == 0 || keyed[i].first != lastKey) {
            unique.push_back(keyed[i].second);
            lastKey = keyed[i].first;
        }
    }
    return unique;
}

std::size_t findCoordIndex(const std::vector<float> &coords, float value)
{
    const std::int64_t target = quantizeCoord(value);
    auto it = std::lower_bound(coords.begin(), coords.end(), target, [](float elem, std::int64_t key) {
        return quantizeCoord(elem) < key;
    });
    if (it == coords.end()) {
        return coords.size() - 1;
    }
    return static_cast<std::size_t>(it - coords.begin());
}

struct GridPoint {
    std::size_t x = 0;
    std::size_t y = 0;
    bool operator==(const GridPoint &) const = default;
};

struct GridPointHash {
    std::size_t operator()(const GridPoint &p) const noexcept
    {
        return (std::hash<std::size_t>{}(p.x) * 1315423911u) ^ std::hash<std::size_t>{}(p.y);
    }
};

struct GridEdge {
    GridPoint start;
    GridPoint end;
    bool used = false;
};

int edgeDirection(const GridEdge &edge)
{
    if (edge.end.x > edge.start.x) {
        return 0; // east (+x)
    }
    if (edge.end.y > edge.start.y) {
        return 1; // north (+y)
    }
    if (edge.end.x < edge.start.x) {
        return 2; // west (-x)
    }
    return 3; // south (-y)
}

// extracts closed CCW outer boundary loops (with CW loops for interior holes) from axis-aligned rects
std::vector<std::vector<b2Vec2>> extractOuterBoundaryLoops(const std::vector<AxisAlignedBox2D> &boxes)
{
    if (boxes.empty()) {
        return {};
    }

    const std::vector<float> xs = collectUniqueSortedCoords(boxes, true);
    const std::vector<float> ys = collectUniqueSortedCoords(boxes, false);
    if (xs.size() < 2 || ys.size() < 2) {
        return {};
    }

    const std::size_t gridW = xs.size() - 1;
    const std::size_t gridH = ys.size() - 1;
    std::vector<std::uint8_t> occupied(gridW * gridH, 0);

    auto isOccupied = [&](std::size_t ix, std::size_t iy) -> bool {
        return ix < gridW && iy < gridH && occupied[iy * gridW + ix] != 0;
    };

    for (const auto &box : boxes) {
        const std::size_t x0 = findCoordIndex(xs, box.xLeft);
        const std::size_t x1 = findCoordIndex(xs, box.xRight);
        const std::size_t y0 = findCoordIndex(ys, box.yBottom);
        const std::size_t y1 = findCoordIndex(ys, box.yTop);
        for (std::size_t iy = y0; iy < y1; ++iy) {
            for (std::size_t ix = x0; ix < x1; ++ix) {
                occupied[iy * gridW + ix] = 1;
            }
        }
    }

    // directed edges keep solid interior on the left and empty space on the right, matching Box2D v3 chain normals
    std::vector<GridEdge> edges;
    std::unordered_map<GridPoint, std::vector<std::size_t>, GridPointHash> outgoing;
    auto addEdge = [&](GridPoint start, GridPoint end) {
        const std::size_t idx = edges.size();
        edges.push_back(GridEdge{start, end, false});
        outgoing[start].push_back(idx);
    };

    for (std::size_t iy = 0; iy < gridH; ++iy) {
        for (std::size_t ix = 0; ix < gridW; ++ix) {
            if (!isOccupied(ix, iy)) {
                continue;
            }
            if (iy == 0 || !isOccupied(ix, iy - 1)) {
                addEdge({ix, iy}, {ix + 1, iy});
            }
            if (ix + 1 >= gridW || !isOccupied(ix + 1, iy)) {
                addEdge({ix + 1, iy}, {ix + 1, iy + 1});
            }
            if (iy + 1 >= gridH || !isOccupied(ix, iy + 1)) {
                addEdge({ix + 1, iy + 1}, {ix, iy + 1});
            }
            if (ix == 0 || !isOccupied(ix - 1, iy)) {
                addEdge({ix, iy + 1}, {ix, iy});
            }
        }
    }

    std::vector<std::vector<b2Vec2>> loops;
    for (std::size_t startIdx = 0; startIdx < edges.size(); ++startIdx) {
        if (edges[startIdx].used) {
            continue;
        }

        std::vector<GridPoint> gridLoop;
        std::size_t currentIdx = startIdx;
        while (!edges[currentIdx].used) {
            edges[currentIdx].used = true;
            const GridPoint from = edges[currentIdx].start;
            const GridPoint to = edges[currentIdx].end;
            gridLoop.push_back(from);

            const auto outIt = outgoing.find(to);
            if (outIt == outgoing.end()) {
                break;
            }

            // prefer right turn at diagonal corners so touching regions do not cross each other
            const int inDir = edgeDirection(edges[currentIdx]);
            const int desiredOrder[3] = {(inDir + 3) % 4, inDir, (inDir + 1) % 4};
            std::size_t nextIdx = edges.size();
            for (const int wantDir : desiredOrder) {
                for (const std::size_t candidateIdx : outIt->second) {
                    if (!edges[candidateIdx].used && edgeDirection(edges[candidateIdx]) == wantDir) {
                        nextIdx = candidateIdx;
                        break;
                    }
                }
                if (nextIdx < edges.size()) {
                    break;
                }
            }
            if (nextIdx == edges.size()) {
                break;
            }
            currentIdx = nextIdx;
        }

        if (gridLoop.size() < 4) {
            continue;
        }

        // drop collinear intermediate vertices along straight floors and walls
        std::vector<b2Vec2> simplified;
        simplified.reserve(gridLoop.size());
        const std::size_t n = gridLoop.size();
        for (std::size_t i = 0; i < n; ++i) {
            const GridPoint prev = gridLoop[(i + n - 1) % n];
            const GridPoint curr = gridLoop[i];
            const GridPoint next = gridLoop[(i + 1) % n];
            const bool collinearX = (prev.x == curr.x && curr.x == next.x);
            const bool collinearY = (prev.y == curr.y && curr.y == next.y);
            if (collinearX || collinearY) {
                continue;
            }
            simplified.push_back({xs[curr.x], ys[curr.y]});
        }

        if (simplified.size() >= 4) {
            loops.push_back(std::move(simplified));
        }
    }

    return loops;
}

bool isVerticalWallSegment(b2Vec2 start, b2Vec2 end, float bodyRotationRadians)
{
    const b2Vec2 delta = rotateOffset({end.x - start.x, end.y - start.y}, bodyRotationRadians);
    const float length = std::hypot(delta.x, delta.y);
    if (length <= kBoxMergeEpsilon) {
        return false;
    }
    // match isGrounded()'s 60-degree slope cutoff (cos 60 deg = 0.5)
    constexpr float kMaxFloorNormalCos = 0.5f;
    const float absNormalY = std::fabs(delta.x) / length;
    return absNormalY < kMaxFloorNormalCos;
}

std::vector<b2SurfaceMaterial> buildChainSegmentMaterials(const std::vector<b2Vec2> &loop, const b2SurfaceMaterial &baseMaterial, float bodyRotationRadians)
{
    std::vector<b2SurfaceMaterial> materials;
    materials.reserve(loop.size());

    b2SurfaceMaterial wallMaterial = baseMaterial;
    wallMaterial.friction = 0.0f;

    const std::size_t count = loop.size();
    for (std::size_t i = 0; i < count; ++i) {
        const b2Vec2 start = loop[i];
        const b2Vec2 end = loop[(i + 1) % count];
        materials.push_back(isVerticalWallSegment(start, end, bodyRotationRadians) ? wallMaterial : baseMaterial);
    }
    return materials;
}

void collectAxisAlignedBox(std::vector<AxisAlignedBox2D> &boxes, float xLeft, float yTop, float width, float height)
{
    if (width <= kBoxMergeEpsilon || height <= kBoxMergeEpsilon) {
        return;
    }
    boxes.push_back(AxisAlignedBox2D{
        .xLeft = xLeft,
        .xRight = xLeft + width,
        .yBottom = yTop - height,
        .yTop = yTop,
    });
}

bool attachLocalPolygon(b2BodyId bodyId, const b2ShapeDef &shapeDef, const std::vector<b2Vec2> &verts, bool isPolyline)
{
    const std::size_t count = verts.size();
    if (count < 2) {
        return false;
    }

    if (!isPolyline && count >= 3 && count <= B2_MAX_POLYGON_VERTICES) {
        const b2Hull hull = b2ComputeHull(verts.data(), static_cast<int>(count));
        if (hull.count == static_cast<int>(count)) {
            const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
            b2CreatePolygonShape(bodyId, &shapeDef, &poly);
            return true;
        }
    }

    if (count >= 4) {
        b2ChainDef chainDef = b2DefaultChainDef();
        chainDef.points = verts.data();
        chainDef.count = static_cast<int>(count);
        chainDef.materials = &shapeDef.material;
        chainDef.materialCount = 1;
        chainDef.filter = shapeDef.filter;
        chainDef.isLoop = !isPolyline;
        chainDef.enableSensorEvents = shapeDef.enableSensorEvents;
        chainDef.userData = shapeDef.userData;
        const b2ChainId chainId = b2CreateChain(bodyId, &chainDef);
        return b2Chain_IsValid(chainId);
    }

    bool created = false;
    const std::size_t segCount = isPolyline ? (count - 1) : count;
    for (std::size_t i = 0; i < segCount; ++i) {
        const b2Segment seg{verts[i], verts[(i + 1) % count]};
        b2CreateSegmentShape(bodyId, &shapeDef, &seg);
        created = true;
    }
    return created;
}

bool attachObjectPolygon(b2BodyId bodyId,
                         const b2ShapeDef &shapeDef,
                         const std::vector<shared::Vec2> &points,
                         shared::Vec2 originPx,
                         float rotationRadians,
                         bool isPolyline,
                         float invPpu,
                         float scaleX,
                         float scaleY)
{
    if (points.size() < 2) {
        return false;
    }

    const float originX = originPx.x * invPpu * scaleX;
    const float originY = -originPx.y * invPpu * scaleY;
    std::vector<b2Vec2> verts;
    verts.reserve(points.size());
    for (const auto &pt : points) {
        const b2Vec2 local = rotateOffset({pt.x * invPpu * scaleX, -pt.y * invPpu * scaleY}, rotationRadians);
        verts.push_back({originX + local.x, originY + local.y});
    }
    return attachLocalPolygon(bodyId, shapeDef, verts, isPolyline);
}

const std::vector<shared::TileCollisionShape> *findTileCollisions(const shared::TilesetInfo &tileset, std::uint32_t localId)
{
    for (const auto &[id, shapes] : tileset.collisions) {
        if (id == localId) {
            return &shapes;
        }
    }
    return nullptr;
}

struct OverlapContext {
    std::vector<shared::EntityId> *results = nullptr;
};

struct GroundCheckContext {
    b2BodyId selfBody = b2_nullBodyId;
    float minNormalY = 0.5f;
    bool grounded = false;
};

bool computeSolidBodyAabb(b2BodyId bodyId, b2AABB &outAabb)
{
    const int shapeCount = b2Body_GetShapeCount(bodyId);
    if (shapeCount <= 0) {
        return false;
    }

    std::vector<b2ShapeId> shapes(static_cast<std::size_t>(shapeCount));
    const int retrieved = b2Body_GetShapes(bodyId, shapes.data(), shapeCount);

    bool hasSolid = false;
    for (int i = 0; i < retrieved; ++i) {
        if (!b2Shape_IsValid(shapes[i]) || b2Shape_IsSensor(shapes[i])) {
            continue;
        }
        const b2AABB shapeAabb = b2Shape_GetAABB(shapes[i]);
        if (!hasSolid) {
            outAabb = shapeAabb;
            hasSolid = true;
            continue;
        }
        outAabb.lowerBound.x = std::min(outAabb.lowerBound.x, shapeAabb.lowerBound.x);
        outAabb.lowerBound.y = std::min(outAabb.lowerBound.y, shapeAabb.lowerBound.y);
        outAabb.upperBound.x = std::max(outAabb.upperBound.x, shapeAabb.upperBound.x);
        outAabb.upperBound.y = std::max(outAabb.upperBound.y, shapeAabb.upperBound.y);
    }
    return hasSolid;
}

float groundCheckCallback(b2ShapeId shapeId, b2Vec2, b2Vec2 normal, float, void *context)
{
    if (!b2Shape_IsValid(shapeId) || context == nullptr) {
        return -1.0f;
    }
    auto *ctx = static_cast<GroundCheckContext *>(context);
    if (B2_ID_EQUALS(b2Shape_GetBody(shapeId), ctx->selfBody) || b2Shape_IsSensor(shapeId)) {
        return -1.0f;
    }
    if (normal.y >= ctx->minNormalY) {
        ctx->grounded = true;
        return 0.0f;
    }
    return -1.0f;
}

bool overlapCallback(b2ShapeId shapeId, void *context)
{
    if (!b2Shape_IsValid(shapeId) || context == nullptr) {
        return true;
    }
    auto *ctx = static_cast<OverlapContext *>(context);
    const shared::EntityId id = decodeEntityId(b2Shape_GetUserData(shapeId));
    if (id != shared::kInvalidEntityId) {
        ctx->results->push_back(id);
    }
    return true;
}

} // namespace

struct PhysicsWorld2D::Impl {
    b2WorldId worldId = b2_nullWorldId;
    std::unordered_map<shared::EntityId, b2BodyId> entityBodies;
    std::unordered_set<shared::EntityId> tilemapBodies;
    std::unordered_map<std::uint64_t, shared::Vec4> shapeDebugColors;

    void recordShapeDebugColor(b2ShapeId shapeId, const shared::Collider2DComponent &collider)
    {
        if (collider.hasDebugColor && b2Shape_IsValid(shapeId)) {
            shapeDebugColors[b2StoreShapeId(shapeId)] = collider.debugColor;
        }
    }

    ContactCallback contactBegin;
    ContactCallback contactEnd;
    ContactCallback sensorBegin;
    ContactCallback sensorEnd;

    void dispatchEvents() const
    {
        if (b2World_IsValid(worldId) == false) {
            return;
        }

        if (contactBegin || contactEnd) {
            const b2ContactEvents events = b2World_GetContactEvents(worldId);
            if (contactBegin) {
                for (int i = 0; i < events.beginCount; ++i) {
                    const b2ContactBeginTouchEvent &ev = events.beginEvents[i];
                    if (!b2Shape_IsValid(ev.shapeIdA) || !b2Shape_IsValid(ev.shapeIdB)) {
                        continue;
                    }
                    CollisionEvent2D out;
                    out.entityA = decodeEntityId(b2Shape_GetUserData(ev.shapeIdA));
                    out.entityB = decodeEntityId(b2Shape_GetUserData(ev.shapeIdB));
                    out.normal = fromB2(ev.manifold.normal);
                    if (ev.manifold.pointCount > 0) {
                        out.point = fromB2(ev.manifold.points[0].point);
                    }
                    out.isSensor = false;
                    out.isBegin = true;
                    contactBegin(out);
                }
            }
            if (contactEnd) {
                for (int i = 0; i < events.endCount; ++i) {
                    const b2ContactEndTouchEvent &ev = events.endEvents[i];
                    if (!b2Shape_IsValid(ev.shapeIdA) || !b2Shape_IsValid(ev.shapeIdB)) {
                        continue;
                    }
                    CollisionEvent2D out;
                    out.entityA = decodeEntityId(b2Shape_GetUserData(ev.shapeIdA));
                    out.entityB = decodeEntityId(b2Shape_GetUserData(ev.shapeIdB));
                    out.isSensor = false;
                    out.isBegin = false;
                    contactEnd(out);
                }
            }
        }

        if (sensorBegin || sensorEnd) {
            const b2SensorEvents events = b2World_GetSensorEvents(worldId);
            if (sensorBegin) {
                for (int i = 0; i < events.beginCount; ++i) {
                    const b2SensorBeginTouchEvent &ev = events.beginEvents[i];
                    if (!b2Shape_IsValid(ev.sensorShapeId) || !b2Shape_IsValid(ev.visitorShapeId)) {
                        continue;
                    }
                    CollisionEvent2D out;
                    out.entityA = decodeEntityId(b2Shape_GetUserData(ev.sensorShapeId));
                    out.entityB = decodeEntityId(b2Shape_GetUserData(ev.visitorShapeId));
                    out.isSensor = true;
                    out.isBegin = true;
                    sensorBegin(out);
                }
            }
            if (sensorEnd) {
                for (int i = 0; i < events.endCount; ++i) {
                    const b2SensorEndTouchEvent &ev = events.endEvents[i];
                    if (!b2Shape_IsValid(ev.sensorShapeId) || !b2Shape_IsValid(ev.visitorShapeId)) {
                        continue;
                    }
                    CollisionEvent2D out;
                    out.entityA = decodeEntityId(b2Shape_GetUserData(ev.sensorShapeId));
                    out.entityB = decodeEntityId(b2Shape_GetUserData(ev.visitorShapeId));
                    out.isSensor = true;
                    out.isBegin = false;
                    sensorEnd(out);
                }
            }
        }
    }
};

PhysicsWorld2D::PhysicsWorld2D()
    : m_impl(std::make_unique<Impl>())
{
}

PhysicsWorld2D::~PhysicsWorld2D()
{
    shutdown();
}

bool PhysicsWorld2D::init(shared::Vec2 gravity)
{
    shutdown();

    b2WorldDef worldDef = b2DefaultWorldDef();
    worldDef.gravity = toB2(gravity);
    m_impl->worldId = b2CreateWorld(&worldDef);
    return b2World_IsValid(m_impl->worldId);
}

void PhysicsWorld2D::shutdown()
{
    if (!m_impl) {
        return;
    }
    m_impl->entityBodies.clear();
    if (b2World_IsValid(m_impl->worldId)) {
        b2DestroyWorld(m_impl->worldId);
        m_impl->worldId = b2_nullWorldId;
    }
}

bool PhysicsWorld2D::isInitialized() const
{
    return m_impl && b2World_IsValid(m_impl->worldId);
}

void PhysicsWorld2D::setGravity(shared::Vec2 gravity)
{
    if (isInitialized()) {
        b2World_SetGravity(m_impl->worldId, toB2(gravity));
    }
}

shared::Vec2 PhysicsWorld2D::gravity() const
{
    if (!isInitialized()) {
        return shared::Vec2{0.0f, 0.0f};
    }
    return fromB2(b2World_GetGravity(m_impl->worldId));
}

void PhysicsWorld2D::step(float deltaTime, int subStepCount)
{
    if (!isInitialized() || deltaTime <= 0.0f) {
        return;
    }
    b2World_Step(m_impl->worldId, deltaTime, subStepCount);
    m_impl->dispatchEvents();
}

bool PhysicsWorld2D::createBodyForEntity(shared::EntityId entityId,
                                         const shared::Transform2D &transform,
                                         const shared::Collider2DComponent &collider,
                                         BodyType2D bodyType,
                                         const PhysicsMaterial2D &material)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = toB2BodyType(bodyType);
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    const b2ShapeId shapeId = attachColliderShape(bodyId, entityId, transform, collider, material);
    m_impl->recordShapeDebugColor(shapeId, collider);

    m_impl->entityBodies.emplace(entityId, bodyId);
    return true;
}

bool PhysicsWorld2D::createBodyForEntity(shared::EntityId entityId,
                                         const shared::Transform2D &transform,
                                         const shared::Area2DComponent &area,
                                         const shared::Collider2DComponent *collider)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_staticBody;
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    if (collider != nullptr) {
        PhysicsMaterial2D material;
        material.density = 0.0f;
        material.friction = 0.0f;
        material.restitution = 0.0f;
        material.collisionLayer = area.collisionLayer;
        material.collisionMask = area.monitoring ? area.collisionMask : 0u;
        shared::Collider2DComponent sensorCollider = *collider;
        sensorCollider.isTrigger = true;
        const b2ShapeId shapeId = attachColliderShape(bodyId, entityId, transform, sensorCollider, material);
        m_impl->recordShapeDebugColor(shapeId, sensorCollider);
    }

    m_impl->entityBodies.emplace(entityId, bodyId);
    return true;
}

bool PhysicsWorld2D::createBodyForEntity(shared::EntityId entityId,
                                         const shared::Transform2D &transform,
                                         const shared::CharacterBody2DComponent &characterBody,
                                         const shared::Collider2DComponent *collider)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_kinematicBody;
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.fixedRotation = true;
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    if (collider != nullptr) {
        PhysicsMaterial2D material;
        material.density = 0.0f;
        material.friction = 0.0f;
        material.restitution = 0.0f;
        material.collisionLayer = characterBody.collisionLayer;
        material.collisionMask = characterBody.collisionMask;
        const b2ShapeId shapeId = attachColliderShape(bodyId, entityId, transform, *collider, material);
        m_impl->recordShapeDebugColor(shapeId, *collider);
    }

    m_impl->entityBodies.emplace(entityId, bodyId);
    return true;
}

bool PhysicsWorld2D::createBodyForEntity(shared::EntityId entityId,
                                         const shared::Transform2D &transform,
                                         const shared::StaticBody2DComponent &staticBody,
                                         const shared::Collider2DComponent *collider)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_staticBody;
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    if (collider != nullptr) {
        PhysicsMaterial2D material;
        material.density = 0.0f;
        material.friction = staticBody.friction;
        material.restitution = staticBody.restitution;
        material.collisionLayer = staticBody.collisionLayer;
        material.collisionMask = staticBody.collisionMask;
        const b2ShapeId shapeId = attachColliderShape(bodyId, entityId, transform, *collider, material);
        m_impl->recordShapeDebugColor(shapeId, *collider);
    }

    m_impl->entityBodies.emplace(entityId, bodyId);
    return true;
}

bool PhysicsWorld2D::createBodyForEntity(shared::EntityId entityId,
                                         const shared::Transform2D &transform,
                                         const shared::AnimatableBody2DComponent &animatableBody,
                                         const shared::Collider2DComponent *collider)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_kinematicBody;
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    if (collider != nullptr) {
        PhysicsMaterial2D material;
        material.density = 0.0f;
        material.friction = animatableBody.friction;
        material.restitution = animatableBody.restitution;
        material.collisionLayer = animatableBody.collisionLayer;
        material.collisionMask = animatableBody.collisionMask;
        const b2ShapeId shapeId = attachColliderShape(bodyId, entityId, transform, *collider, material);
        m_impl->recordShapeDebugColor(shapeId, *collider);
    }

    m_impl->entityBodies.emplace(entityId, bodyId);
    return true;
}

bool PhysicsWorld2D::createBodyForEntity(shared::EntityId entityId,
                                         const shared::Transform2D &transform,
                                         const shared::RigidBody2DComponent &rigidBody,
                                         const shared::Collider2DComponent *collider)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_dynamicBody;
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.gravityScale = rigidBody.gravityScale;
    bodyDef.linearDamping = rigidBody.linearDamping;
    bodyDef.angularDamping = rigidBody.angularDamping;
    bodyDef.fixedRotation = rigidBody.fixedRotation;
    bodyDef.enableSleep = rigidBody.canSleep;
    bodyDef.isBullet = rigidBody.continuousCollision;
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    if (collider != nullptr) {
        PhysicsMaterial2D material;
        material.density = rigidBody.mass > 0.0f ? rigidBody.mass : 1.0f;
        material.friction = rigidBody.friction;
        material.restitution = rigidBody.restitution;
        material.collisionLayer = rigidBody.collisionLayer;
        material.collisionMask = rigidBody.collisionMask;
        const b2ShapeId shapeId = attachColliderShape(bodyId, entityId, transform, *collider, material);
        m_impl->recordShapeDebugColor(shapeId, *collider);
        if (rigidBody.inertia > 0.0f) {
            b2MassData massData = b2Body_GetMassData(bodyId);
            massData.rotationalInertia = rigidBody.inertia;
            b2Body_SetMassData(bodyId, massData);
        }
    }

    m_impl->entityBodies.emplace(entityId, bodyId);
    return true;
}

void PhysicsWorld2D::destroyBodyForEntity(shared::EntityId entityId)
{
    if (!isInitialized()) {
        return;
    }
    const auto it = m_impl->entityBodies.find(entityId);
    if (it == m_impl->entityBodies.end()) {
        return;
    }
    if (b2Body_IsValid(it->second)) {
        const int shapeCount = b2Body_GetShapeCount(it->second);
        if (shapeCount > 0) {
            std::vector<b2ShapeId> shapes(static_cast<std::size_t>(shapeCount));
            const int copied = b2Body_GetShapes(it->second, shapes.data(), shapeCount);
            for (int i = 0; i < copied; ++i) {
                m_impl->shapeDebugColors.erase(b2StoreShapeId(shapes[static_cast<std::size_t>(i)]));
            }
        }
        b2DestroyBody(it->second);
    }
    m_impl->entityBodies.erase(it);
    m_impl->tilemapBodies.erase(entityId);
}

bool PhysicsWorld2D::hasBody(shared::EntityId entityId) const
{
    return m_impl && m_impl->entityBodies.contains(entityId);
}

void PhysicsWorld2D::clearBodies()
{
    if (!isInitialized()) {
        return;
    }
    for (const auto &[id, bodyId] : m_impl->entityBodies) {
        if (b2Body_IsValid(bodyId)) {
            b2DestroyBody(bodyId);
        }
    }
    m_impl->entityBodies.clear();
    m_impl->tilemapBodies.clear();
    m_impl->shapeDebugColors.clear();
}

bool PhysicsWorld2D::createTilemapBody(shared::EntityId entityId, const shared::Transform2D &transform, const shared::TilemapData &tilemap, float pixelsPerUnit)
{
    if (!isInitialized() || entityId == shared::kInvalidEntityId) {
        return false;
    }

    destroyBodyForEntity(entityId);

    const float ppu = tilemap.resolvePixelsPerUnit(pixelsPerUnit);
    if (ppu <= 0.0f) {
        return false;
    }
    const float invPpu = 1.0f / ppu;
    const float scaleX = std::fabs(transform.scale.x);
    const float scaleY = std::fabs(transform.scale.y);

    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type = b2_staticBody;
    bodyDef.position = toB2(transform.position);
    bodyDef.rotation = b2MakeRot(transform.rotation);
    bodyDef.userData = encodeEntityId(entityId);

    const b2BodyId bodyId = b2CreateBody(m_impl->worldId, &bodyDef);
    if (!b2Body_IsValid(bodyId)) {
        return false;
    }

    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.density = 0.0f;
    shapeDef.material.friction = 0.6f;
    shapeDef.material.restitution = 0.0f;
    shapeDef.enableContactEvents = true;
    shapeDef.enableSensorEvents = true;
    shapeDef.userData = encodeEntityId(entityId);

    bool createdAny = false;
    std::vector<AxisAlignedBox2D> pendingBoxes;

    for (const auto &objLayer : tilemap.objectLayers) {
        if (!objLayer.isCollision) {
            continue;
        }
        for (const auto &obj : objLayer.objects) {
            if (obj.isPoint) {
                continue;
            }
            if (!obj.polygon.empty()) {
                createdAny |= attachObjectPolygon(bodyId, shapeDef, obj.polygon, obj.position, -obj.rotation, obj.isPolyline, invPpu, scaleX, scaleY);
                continue;
            }
            const float xLeft = obj.position.x * invPpu * scaleX;
            const float yTop = -obj.position.y * invPpu * scaleY;
            const float width = obj.size.x * invPpu * scaleX;
            const float height = obj.size.y * invPpu * scaleY;
            if (obj.isEllipse && width > 1e-4f && height > 1e-4f) {
                const float radius = 0.5f * std::min(width, height);
                const b2Circle circle{{xLeft + width * 0.5f, yTop - height * 0.5f}, radius};
                b2CreateCircleShape(bodyId, &shapeDef, &circle);
                createdAny = true;
            } else if (std::fabs(obj.rotation) <= kBoxMergeEpsilon) {
                collectAxisAlignedBox(pendingBoxes, xLeft, yTop, width, height);
            } else {
                createdAny |= attachLocalBox(bodyId, shapeDef, xLeft, yTop, width, height, -obj.rotation);
            }
        }
    }

    const float tileW = static_cast<float>(tilemap.tileWidth);
    const float tileH = static_cast<float>(tilemap.tileHeight);
    for (const auto &layer : tilemap.tileLayers) {
        if (layer.width == 0 || layer.height == 0) {
            continue;
        }
        for (std::uint32_t ty = 0; ty < layer.height; ++ty) {
            for (std::uint32_t tx = 0; tx < layer.width; ++tx) {
                const auto &cell = layer.cells[static_cast<std::size_t>(ty) * layer.width + tx];
                if (cell.tilesetIndex < 0 || static_cast<std::size_t>(cell.tilesetIndex) >= tilemap.tilesets.size()) {
                    continue;
                }
                const auto &ts = tilemap.tilesets[static_cast<std::size_t>(cell.tilesetIndex)];
                const auto *shapes = findTileCollisions(ts, cell.localId);
                if (shapes == nullptr) {
                    continue;
                }
                const float tileOriginX = layer.offset.x + static_cast<float>(tx) * tileW;
                const float tileOriginY = layer.offset.y + static_cast<float>(ty) * tileH;
                const float tsTileW = static_cast<float>(ts.tileWidth);
                const float tsTileH = static_cast<float>(ts.tileHeight);
                for (const auto &shape : *shapes) {
                    if (!shape.polygon.empty()) {
                        std::vector<b2Vec2> verts;
                        verts.reserve(shape.polygon.size());
                        for (const auto &pt : shape.polygon) {
                            const shared::Vec2 localPx{shape.position.x + pt.x, shape.position.y + pt.y};
                            const shared::Vec2 flipped = applyTileFlipToPoint(localPx, tsTileW, tsTileH, cell.flipFlags);
                            verts.push_back({
                                (tileOriginX + flipped.x) * invPpu * scaleX,
                                -(tileOriginY + flipped.y) * invPpu * scaleY,
                            });
                        }
                        createdAny |= attachLocalPolygon(bodyId, shapeDef, verts, shape.isPolyline);
                        continue;
                    }
                    const shared::Vec2 p0 = applyTileFlipToPoint(shape.position, tsTileW, tsTileH, cell.flipFlags);
                    const shared::Vec2 p1 =
                        applyTileFlipToPoint({shape.position.x + shape.size.x, shape.position.y + shape.size.y}, tsTileW, tsTileH, cell.flipFlags);
                    const float xLeft = (tileOriginX + std::min(p0.x, p1.x)) * invPpu * scaleX;
                    const float yTop = -(tileOriginY + std::min(p0.y, p1.y)) * invPpu * scaleY;
                    const float width = std::fabs(p1.x - p0.x) * invPpu * scaleX;
                    const float height = std::fabs(p1.y - p0.y) * invPpu * scaleY;
                    if (shape.isEllipse && width > 1e-4f && height > 1e-4f) {
                        const float radius = 0.5f * std::min(width, height);
                        const b2Circle circle{{xLeft + width * 0.5f, yTop - height * 0.5f}, radius};
                        b2CreateCircleShape(bodyId, &shapeDef, &circle);
                        createdAny = true;
                    } else {
                        collectAxisAlignedBox(pendingBoxes, xLeft, yTop, width, height);
                    }
                }
            }
        }
    }

    const std::vector<AxisAlignedBox2D> mergedBoxes = mergeAxisAlignedBoxes(std::move(pendingBoxes));
    const std::vector<std::vector<b2Vec2>> boundaryLoops = extractOuterBoundaryLoops(mergedBoxes);
    if (!boundaryLoops.empty()) {
        for (const auto &loop : boundaryLoops) {
            const std::vector<b2SurfaceMaterial> segmentMaterials = buildChainSegmentMaterials(loop, shapeDef.material, transform.rotation);
            b2ChainDef chainDef = b2DefaultChainDef();
            chainDef.points = loop.data();
            chainDef.count = static_cast<int>(loop.size());
            chainDef.materials = segmentMaterials.data();
            chainDef.materialCount = static_cast<int>(segmentMaterials.size());
            chainDef.filter = shapeDef.filter;
            chainDef.isLoop = true;
            chainDef.enableSensorEvents = shapeDef.enableSensorEvents;
            chainDef.userData = shapeDef.userData;
            const b2ChainId chainId = b2CreateChain(bodyId, &chainDef);
            createdAny |= b2Chain_IsValid(chainId);
        }
    } else {
        for (const auto &box : mergedBoxes) {
            createdAny |= attachLocalBox(bodyId, shapeDef, box.xLeft, box.yTop, box.xRight - box.xLeft, box.yTop - box.yBottom);
        }
    }

    if (!createdAny) {
        b2DestroyBody(bodyId);
        return false;
    }

    m_impl->entityBodies.emplace(entityId, bodyId);
    m_impl->tilemapBodies.insert(entityId);
    return true;
}

namespace
{

template<typename BodyComp, typename SharedBodyComp>
void createBodyIfPresent(PhysicsWorld2D &world,
                         const entt::registry &registry,
                         entt::entity entity,
                         shared::EntityId id,
                         const shared::Transform2D &localTransform,
                         const BodyComp &bodyComp,
                         const SharedBodyComp &sharedBody,
                         bool forceSensor = false)
{
    const shared::Transform2D worldTransform = resolveEntityWorldTransform(registry, entity, localTransform);
    if (const auto *colliderComp = registry.try_get<Collider2DComponent>(entity)) {
        const shared::Collider2DComponent sharedCollider{
            .shape = colliderComp->shape,
            .offset = colliderComp->offset,
            .size = colliderComp->size,
            .radius = colliderComp->radius,
            .isTrigger = forceSensor ? true : colliderComp->isTrigger,
            .hasDebugColor = colliderComp->hasDebugColor,
            .debugColor = colliderComp->debugColor,
        };
        world.createBodyForEntity(id, worldTransform, sharedBody, &sharedCollider);
    } else {
        world.createBodyForEntity(id, worldTransform, sharedBody, nullptr);
    }
}

void syncEntityBodies(PhysicsWorld2D &world,
                      const RuntimeScene &scene,
                      std::span<const entt::entity> entities,
                      std::unordered_map<shared::EntityId, b2BodyId> &entityBodies,
                      const std::function<void(b2ShapeId, const shared::Collider2DComponent &)> &recordDebugColor,
                      ResourceManager *resources)
{
    const auto &registry = scene.registry();

    // pass 1: create body entities
    for (const entt::entity entity : entities) {
        if (entity == entt::null || !registry.valid(entity)) {
            continue;
        }
        const auto *idComp = registry.try_get<IdComponent>(entity);
        const auto *transformComp = registry.try_get<TransformComponent>(entity);
        if (!idComp || !transformComp) {
            continue;
        }

        if (const auto *areaComp = registry.try_get<Area2DComponent>(entity)) {
            const shared::Area2DComponent sharedArea{
                .monitoring = areaComp->monitoring,
                .monitorable = areaComp->monitorable,
                .collisionLayer = areaComp->collisionLayer,
                .collisionMask = areaComp->collisionMask,
            };
            createBodyIfPresent(world, registry, entity, idComp->id, transformComp->local, *areaComp, sharedArea, true);
        } else if (const auto *charComp = registry.try_get<CharacterBody2DComponent>(entity)) {
            const shared::CharacterBody2DComponent sharedBody{
                .motionMode = charComp->motionMode,
                .upDirection = charComp->upDirection,
                .floorMaxAngle = charComp->floorMaxAngle,
                .floorSnapLength = charComp->floorSnapLength,
                .floorStopOnSlope = charComp->floorStopOnSlope,
                .slideOnCeiling = charComp->slideOnCeiling,
                .wallMinSlideAngle = charComp->wallMinSlideAngle,
                .safeMargin = charComp->safeMargin,
                .collisionLayer = charComp->collisionLayer,
                .collisionMask = charComp->collisionMask,
            };
            createBodyIfPresent(world, registry, entity, idComp->id, transformComp->local, *charComp, sharedBody);
        } else if (const auto *staticComp = registry.try_get<StaticBody2DComponent>(entity)) {
            const shared::StaticBody2DComponent sharedBody{
                .friction = staticComp->friction,
                .restitution = staticComp->restitution,
                .constantLinearVelocity = staticComp->constantLinearVelocity,
                .constantAngularVelocity = staticComp->constantAngularVelocity,
                .collisionLayer = staticComp->collisionLayer,
                .collisionMask = staticComp->collisionMask,
            };
            createBodyIfPresent(world, registry, entity, idComp->id, transformComp->local, *staticComp, sharedBody);
        } else if (const auto *animComp = registry.try_get<AnimatableBody2DComponent>(entity)) {
            const shared::AnimatableBody2DComponent sharedBody{
                .friction = animComp->friction,
                .restitution = animComp->restitution,
                .syncToPhysics = animComp->syncToPhysics,
                .collisionLayer = animComp->collisionLayer,
                .collisionMask = animComp->collisionMask,
            };
            createBodyIfPresent(world, registry, entity, idComp->id, transformComp->local, *animComp, sharedBody);
        } else if (const auto *rigidComp = registry.try_get<RigidBody2DComponent>(entity)) {
            const shared::RigidBody2DComponent sharedBody{
                .gravityScale = rigidComp->gravityScale,
                .mass = rigidComp->mass,
                .linearDamping = rigidComp->linearDamping,
                .angularDamping = rigidComp->angularDamping,
                .friction = rigidComp->friction,
                .restitution = rigidComp->restitution,
                .fixedRotation = rigidComp->fixedRotation,
                .canSleep = rigidComp->canSleep,
                .continuousCollision = rigidComp->continuousCollision,
                .inertia = rigidComp->inertia,
                .collisionLayer = rigidComp->collisionLayer,
                .collisionMask = rigidComp->collisionMask,
            };
            createBodyIfPresent(world, registry, entity, idComp->id, transformComp->local, *rigidComp, sharedBody);
        }
    }

    // pass 2: attach standalone child colliders to their direct parent body
    for (const entt::entity entity : entities) {
        if (entity == entt::null || !registry.valid(entity)) {
            continue;
        }
        if (registry.any_of<Area2DComponent, CharacterBody2DComponent, StaticBody2DComponent, AnimatableBody2DComponent, RigidBody2DComponent>(entity)) {
            continue;
        }
        const auto *idComp = registry.try_get<IdComponent>(entity);
        const auto *transformComp = registry.try_get<TransformComponent>(entity);
        const auto *colliderComp = registry.try_get<Collider2DComponent>(entity);
        if (!idComp || !transformComp || !colliderComp) {
            continue;
        }

        const auto *hierarchy = registry.try_get<HierarchyComponent>(entity);
        if (hierarchy == nullptr || hierarchy->parent == shared::kInvalidEntityId) {
            continue;
        }
        const entt::entity parentEntity = scene.findEntity(hierarchy->parent);
        if (parentEntity == entt::null) {
            continue;
        }
        const auto bodyIt = entityBodies.find(hierarchy->parent);
        if (bodyIt == entityBodies.end() || !b2Body_IsValid(bodyIt->second)) {
            continue;
        }

        PhysicsMaterial2D material;
        bool hasParentBody = false;
        bool forceSensor = false;
        if (const auto *parentArea = registry.try_get<Area2DComponent>(parentEntity)) {
            material.density = 0.0f;
            material.friction = 0.0f;
            material.restitution = 0.0f;
            material.collisionLayer = parentArea->collisionLayer;
            material.collisionMask = parentArea->monitoring ? parentArea->collisionMask : 0u;
            forceSensor = true;
            hasParentBody = true;
        } else if (const auto *parentChar = registry.try_get<CharacterBody2DComponent>(parentEntity)) {
            material.density = 0.0f;
            material.friction = 0.0f;
            material.restitution = 0.0f;
            material.collisionLayer = parentChar->collisionLayer;
            material.collisionMask = parentChar->collisionMask;
            hasParentBody = true;
        } else if (const auto *parentBody = registry.try_get<RigidBody2DComponent>(parentEntity)) {
            material.density = parentBody->mass > 0.0f ? parentBody->mass : 1.0f;
            material.friction = parentBody->friction;
            material.restitution = parentBody->restitution;
            material.collisionLayer = parentBody->collisionLayer;
            material.collisionMask = parentBody->collisionMask;
            hasParentBody = true;
        } else if (const auto *parentStatic = registry.try_get<StaticBody2DComponent>(parentEntity)) {
            material.density = 0.0f;
            material.friction = parentStatic->friction;
            material.restitution = parentStatic->restitution;
            material.collisionLayer = parentStatic->collisionLayer;
            material.collisionMask = parentStatic->collisionMask;
            hasParentBody = true;
        } else if (const auto *parentAnim = registry.try_get<AnimatableBody2DComponent>(parentEntity)) {
            material.density = 0.0f;
            material.friction = parentAnim->friction;
            material.restitution = parentAnim->restitution;
            material.collisionLayer = parentAnim->collisionLayer;
            material.collisionMask = parentAnim->collisionMask;
            hasParentBody = true;
        }

        if (hasParentBody) {
            const shared::Collider2DComponent sharedCollider{
                .shape = colliderComp->shape,
                .offset = colliderComp->offset + transformComp->local.position,
                .size = colliderComp->size,
                .radius = colliderComp->radius,
                .isTrigger = forceSensor ? true : colliderComp->isTrigger,
                .hasDebugColor = colliderComp->hasDebugColor,
                .debugColor = colliderComp->debugColor,
            };
            const b2ShapeId shapeId = attachColliderShape(bodyIt->second, idComp->id, transformComp->local, sharedCollider, material);
            recordDebugColor(shapeId, sharedCollider);
        }
    }

    if (resources != nullptr) {
        for (const entt::entity entity : entities) {
            if (entity == entt::null || !registry.valid(entity)) {
                continue;
            }
            const auto *tilemapComp = registry.try_get<TilemapComponent>(entity);
            if (!tilemapComp || !tilemapComp->generateCollision || tilemapComp->mapPath.empty()) {
                continue;
            }
            const auto *idComp = registry.try_get<IdComponent>(entity);
            const auto *transformComp = registry.try_get<TransformComponent>(entity);
            if (!idComp || !transformComp) {
                continue;
            }
            const TilemapHandle handle = resources->loadTilemap(tilemapComp->mapPath);
            const TilemapResource *res = resources->getTilemap(handle);
            if (res == nullptr) {
                continue;
            }
            const shared::Transform2D worldTransform = resolveEntityWorldTransform(registry, entity, transformComp->local);
            world.createTilemapBody(idComp->id, worldTransform, res->data, tilemapComp->pixelsPerUnit);
        }
    }
}

} // namespace

void PhysicsWorld2D::syncFromScene(const RuntimeScene &scene, ResourceManager *resources)
{
    if (!isInitialized()) {
        return;
    }
    clearBodies();

    std::vector<entt::entity> entities;
    const auto view = scene.registry().view<IdComponent, TransformComponent>();
    for (const entt::entity entity : view) {
        entities.push_back(entity);
    }

    syncEntityBodies(
        *this,
        scene,
        entities,
        m_impl->entityBodies,
        [this](b2ShapeId shapeId, const shared::Collider2DComponent &collider) {
            m_impl->recordShapeDebugColor(shapeId, collider);
        },
        resources);
}

void PhysicsWorld2D::syncEntitiesFromScene(const RuntimeScene &scene, std::span<const shared::EntityId> entityIds, ResourceManager *resources)
{
    if (!isInitialized() || entityIds.empty()) {
        return;
    }

    std::vector<entt::entity> entities;
    entities.reserve(entityIds.size());
    for (const shared::EntityId id : entityIds) {
        const entt::entity entity = scene.findEntity(id);
        if (entity != entt::null) {
            entities.push_back(entity);
        }
    }

    syncEntityBodies(
        *this,
        scene,
        entities,
        m_impl->entityBodies,
        [this](b2ShapeId shapeId, const shared::Collider2DComponent &collider) {
            m_impl->recordShapeDebugColor(shapeId, collider);
        },
        resources);
}

void PhysicsWorld2D::syncAnimatableBodies(const RuntimeScene &scene)
{
    if (!isInitialized()) {
        return;
    }
    const auto &registry = scene.registry();
    const auto animView = registry.view<IdComponent, TransformComponent, AnimatableBody2DComponent>();
    for (const entt::entity entity : animView) {
        const auto &bodyComp = animView.get<AnimatableBody2DComponent>(entity);
        if (!bodyComp.syncToPhysics) {
            continue;
        }
        const auto &idComp = animView.get<IdComponent>(entity);
        const auto it = m_impl->entityBodies.find(idComp.id);
        if (it == m_impl->entityBodies.end() || !b2Body_IsValid(it->second)) {
            continue;
        }
        const auto &transformComp = animView.get<TransformComponent>(entity);
        const shared::Transform2D worldTransform = resolveEntityWorldTransform(registry, entity, transformComp.local);
        b2Body_SetTransform(it->second, toB2(worldTransform.position), b2MakeRot(worldTransform.rotation));
    }

    // area sensors are driven by scripts/animations rather than the solver, so keep their Box2D transforms in sync
    const auto areaView = registry.view<IdComponent, TransformComponent, Area2DComponent>();
    for (const entt::entity entity : areaView) {
        const auto &idComp = areaView.get<IdComponent>(entity);
        const auto it = m_impl->entityBodies.find(idComp.id);
        if (it == m_impl->entityBodies.end() || !b2Body_IsValid(it->second)) {
            continue;
        }
        const auto &transformComp = areaView.get<TransformComponent>(entity);
        const shared::Transform2D worldTransform = resolveEntityWorldTransform(registry, entity, transformComp.local);
        b2Body_SetTransform(it->second, toB2(worldTransform.position), b2MakeRot(worldTransform.rotation));
    }
}

void PhysicsWorld2D::syncToScene(RuntimeScene &scene) const
{
    if (!isInitialized()) {
        return;
    }
    auto &registry = scene.registry();
    for (const auto &[entityId, bodyId] : m_impl->entityBodies) {
        if (!b2Body_IsValid(bodyId) || b2Body_GetType(bodyId) == b2_staticBody) {
            continue;
        }
        const entt::entity entity = scene.findEntity(entityId);
        if (entity == entt::null) {
            continue;
        }
        // animatable, character, and area bodies are driven by scripts/animation, not written back by the solver
        if (registry.any_of<AnimatableBody2DComponent, CharacterBody2DComponent, Area2DComponent>(entity)) {
            continue;
        }
        auto *transform = registry.try_get<TransformComponent>(entity);
        if (!transform) {
            continue;
        }
        const shared::Vec2 worldPos = fromB2(b2Body_GetPosition(bodyId));
        const float worldRot = b2Rot_GetAngle(b2Body_GetRotation(bodyId));

        if (const auto *hierarchy = registry.try_get<HierarchyComponent>(entity); hierarchy != nullptr && hierarchy->parent != shared::kInvalidEntityId) {
            const entt::entity parentEntity = scene.findEntity(hierarchy->parent);
            const auto *parentWorldComp = parentEntity != entt::null ? registry.try_get<WorldTransformComponent>(parentEntity) : nullptr;
            if (parentWorldComp != nullptr && std::fabs(glm::determinant(parentWorldComp->world)) > 1e-6f) {
                const shared::Mat3 parentInv = glm::inverse(parentWorldComp->world);
                const glm::vec3 localPos = parentInv * glm::vec3(worldPos.x, worldPos.y, 1.0f);
                const float parentRot = std::atan2(parentWorldComp->world[0][1], parentWorldComp->world[0][0]);
                transform->local.position = {localPos.x, localPos.y};
                transform->local.rotation = worldRot - parentRot;
                continue;
            }
        }

        transform->local.position = worldPos;
        transform->local.rotation = worldRot;
    }
}

void PhysicsWorld2D::setBodyTransform(shared::EntityId entityId, shared::Vec2 position, float rotation)
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        b2Body_SetTransform(it->second, toB2(position), b2MakeRot(rotation));
    }
}

void PhysicsWorld2D::setLinearVelocity(shared::EntityId entityId, shared::Vec2 velocity)
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        b2Body_SetLinearVelocity(it->second, toB2(velocity));
    }
}

shared::Vec2 PhysicsWorld2D::linearVelocity(shared::EntityId entityId) const
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        return fromB2(b2Body_GetLinearVelocity(it->second));
    }
    return shared::Vec2{0.0f, 0.0f};
}

void PhysicsWorld2D::setAngularVelocity(shared::EntityId entityId, float angularVelocity)
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        b2Body_SetAngularVelocity(it->second, angularVelocity);
    }
}

float PhysicsWorld2D::angularVelocity(shared::EntityId entityId) const
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        return b2Body_GetAngularVelocity(it->second);
    }
    return 0.0f;
}

void PhysicsWorld2D::applyForce(shared::EntityId entityId, shared::Vec2 force, bool wake)
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        b2Body_ApplyForceToCenter(it->second, toB2(force), wake);
    }
}

void PhysicsWorld2D::applyImpulse(shared::EntityId entityId, shared::Vec2 impulse, bool wake)
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        b2Body_ApplyLinearImpulseToCenter(it->second, toB2(impulse), wake);
    }
}

void PhysicsWorld2D::applyTorque(shared::EntityId entityId, float torque, bool wake)
{
    const auto it = m_impl->entityBodies.find(entityId);
    if (it != m_impl->entityBodies.end() && b2Body_IsValid(it->second)) {
        b2Body_ApplyTorque(it->second, torque, wake);
    }
}

CharacterMoveResult2D
PhysicsWorld2D::moveAndSlide(shared::EntityId entityId, shared::Vec2 velocity, float deltaTime, const shared::CharacterBody2DComponent &config, int maxSlides)
{
    CharacterMoveResult2D result;
    result.velocity = velocity;

    if (!isInitialized() || deltaTime <= 0.0f) {
        return result;
    }

    const auto bodyIt = m_impl->entityBodies.find(entityId);
    if (bodyIt == m_impl->entityBodies.end() || !b2Body_IsValid(bodyIt->second)) {
        return result;
    }

    const b2BodyId bodyId = bodyIt->second;
    const b2Transform startXf = b2Body_GetTransform(bodyId);
    result.position = fromB2(startXf.p);

    const int shapeCount = b2Body_GetShapeCount(bodyId);
    if (shapeCount <= 0) {
        result.position = result.position + velocity * deltaTime;
        b2Body_SetTransform(bodyId, toB2(result.position), startXf.q);
        b2Body_SetLinearVelocity(bodyId, toB2(velocity));
        return result;
    }

    b2ShapeId selfShape = b2_nullShapeId;
    b2Body_GetShapes(bodyId, &selfShape, 1);
    if (!b2Shape_IsValid(selfShape)) {
        result.position = result.position + velocity * deltaTime;
        b2Body_SetTransform(bodyId, toB2(result.position), startXf.q);
        b2Body_SetLinearVelocity(bodyId, toB2(velocity));
        return result;
    }

    const b2ShapeType shapeType = b2Shape_GetType(selfShape);
    if (shapeType != b2_circleShape && shapeType != b2_polygonShape) {
        result.position = result.position + velocity * deltaTime;
        b2Body_SetTransform(bodyId, toB2(result.position), startXf.q);
        b2Body_SetLinearVelocity(bodyId, toB2(velocity));
        return result;
    }

    const b2Filter selfFilter = b2Shape_GetFilter(selfShape);
    b2QueryFilter queryFilter = b2DefaultQueryFilter();
    queryFilter.categoryBits = selfFilter.categoryBits;
    queryFilter.maskBits = selfFilter.maskBits;

    struct CastContext {
        b2BodyId selfBody;
        b2ShapeId selfShape;
        b2Transform selfXf;
        const std::function<b2Manifold(b2ShapeId, b2Transform, b2ShapeId, b2Transform)> *manifoldFn = nullptr;
        bool hit = false;
        float fraction = 1.0f;
        b2Vec2 normal{0.0f, 0.0f};
    };

    const std::function<b2Manifold(b2ShapeId, b2Transform, b2ShapeId, b2Transform)> computeManifold =
        [](b2ShapeId otherShape, b2Transform otherXf, b2ShapeId selfShapeArg, b2Transform selfXfArg) -> b2Manifold {
        const b2ShapeType selfType = b2Shape_GetType(selfShapeArg);
        const b2ShapeType otherType = b2Shape_GetType(otherShape);
        b2Manifold manifold{};
        if (selfType == b2_polygonShape && otherType == b2_polygonShape) {
            const b2Polygon otherPoly = b2Shape_GetPolygon(otherShape);
            const b2Polygon selfPoly = b2Shape_GetPolygon(selfShapeArg);
            manifold = b2CollidePolygons(&otherPoly, otherXf, &selfPoly, selfXfArg);
        } else if (selfType == b2_polygonShape && otherType == b2_chainSegmentShape) {
            const b2ChainSegment otherSeg = b2Shape_GetChainSegment(otherShape);
            const b2Polygon selfPoly = b2Shape_GetPolygon(selfShapeArg);
            b2SimplexCache cache = b2_emptySimplexCache;
            manifold = b2CollideChainSegmentAndPolygon(&otherSeg, otherXf, &selfPoly, selfXfArg, &cache);
        } else if (selfType == b2_circleShape && otherType == b2_polygonShape) {
            const b2Polygon otherPoly = b2Shape_GetPolygon(otherShape);
            const b2Circle selfCircle = b2Shape_GetCircle(selfShapeArg);
            manifold = b2CollidePolygonAndCircle(&otherPoly, otherXf, &selfCircle, selfXfArg);
        } else if (selfType == b2_circleShape && otherType == b2_chainSegmentShape) {
            const b2ChainSegment otherSeg = b2Shape_GetChainSegment(otherShape);
            const b2Circle selfCircle = b2Shape_GetCircle(selfShapeArg);
            manifold = b2CollideChainSegmentAndCircle(&otherSeg, otherXf, &selfCircle, selfXfArg);
        } else if (selfType == b2_circleShape && otherType == b2_circleShape) {
            const b2Circle otherCircle = b2Shape_GetCircle(otherShape);
            const b2Circle selfCircle = b2Shape_GetCircle(selfShapeArg);
            manifold = b2CollideCircles(&otherCircle, otherXf, &selfCircle, selfXfArg);
        }
        return manifold;
    };

    const auto castCallback = [](b2ShapeId shapeId, b2Vec2, b2Vec2 normal, float fraction, void *context) -> float {
        auto *ctx = static_cast<CastContext *>(context);
        if (!b2Shape_IsValid(shapeId) || b2Shape_IsSensor(shapeId)) {
            return -1.0f;
        }
        const b2BodyId hitBody = b2Shape_GetBody(shapeId);
        if (B2_ID_EQUALS(hitBody, ctx->selfBody)) {
            return -1.0f;
        }
        // when starting in contact, Box2D reports fraction=0 and a zero normal; compute the real normal from a manifold
        if (b2LengthSquared(normal) < 1e-6f) {
            const b2Transform otherXf = b2Body_GetTransform(hitBody);
            const b2Manifold manifold = (*ctx->manifoldFn)(shapeId, otherXf, ctx->selfShape, ctx->selfXf);
            if (manifold.pointCount == 0 || b2LengthSquared(manifold.normal) < 1e-6f) {
                return -1.0f;
            }
            normal = manifold.normal;
        }
        if (fraction < ctx->fraction) {
            ctx->hit = true;
            ctx->fraction = fraction;
            ctx->normal = normal;
        }
        return fraction;
    };

    shared::Vec2 up = config.upDirection;
    const float upLen = std::hypot(up.x, up.y);
    if (upLen > 1e-6f) {
        up = up / upLen;
    } else {
        up = {0.0f, 1.0f};
    }
    const float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float floorCos = std::cos(config.floorMaxAngle * kDegToRad);
    const float margin = std::max(0.0f, config.safeMargin);

    shared::Vec2 currentPos = result.position;
    shared::Vec2 remainingMotion = velocity * deltaTime;
    shared::Vec2 currentVel = velocity;

    // depenetrate before casting so moving animatable platforms that stepped into the character push it out cleanly
    const auto computeLocalAABB = [&]() -> b2AABB {
        const b2Transform xf{toB2(currentPos), startXf.q};
        if (shapeType == b2_circleShape) {
            const b2Circle localCircle = b2Shape_GetCircle(selfShape);
            return b2ComputeCircleAABB(&localCircle, xf);
        }
        const b2Polygon localPoly = b2Shape_GetPolygon(selfShape);
        return b2ComputePolygonAABB(&localPoly, xf);
    };

    struct OverlapDepenContext {
        b2BodyId selfBody;
        b2ShapeId selfShape;
        b2Transform selfXf;
        const decltype(computeManifold) *manifoldFn;
        bool hasOverlap = false;
        float deepestDepth = 0.0f;
        b2Vec2 pushNormal{0.0f, 0.0f};
    };

    const auto depenCallback = [](b2ShapeId shapeId, void *context) -> bool {
        auto *ctx = static_cast<OverlapDepenContext *>(context);
        if (!b2Shape_IsValid(shapeId) || b2Shape_IsSensor(shapeId)) {
            return true;
        }
        const b2BodyId hitBody = b2Shape_GetBody(shapeId);
        if (B2_ID_EQUALS(hitBody, ctx->selfBody)) {
            return true;
        }
        const b2Transform otherXf = b2Body_GetTransform(hitBody);
        const b2Manifold manifold = (*ctx->manifoldFn)(shapeId, otherXf, ctx->selfShape, ctx->selfXf);
        if (manifold.pointCount == 0 || b2LengthSquared(manifold.normal) < 1e-6f) {
            return true;
        }
        float minSep = 0.0f;
        for (int p = 0; p < manifold.pointCount; ++p) {
            minSep = std::min(minSep, manifold.points[p].separation);
        }
        if (minSep < 0.0f) {
            const float depth = -minSep;
            if (depth > ctx->deepestDepth) {
                ctx->hasOverlap = true;
                ctx->deepestDepth = depth;
                ctx->pushNormal = manifold.normal;
            }
        }
        return true;
    };

    constexpr int kMaxDepenIterations = 4;
    for (int d = 0; d < kMaxDepenIterations; ++d) {
        OverlapDepenContext depenCtx;
        depenCtx.selfBody = bodyId;
        depenCtx.selfShape = selfShape;
        depenCtx.selfXf = {toB2(currentPos), startXf.q};
        depenCtx.manifoldFn = &computeManifold;
        b2World_OverlapAABB(m_impl->worldId, computeLocalAABB(), queryFilter, depenCallback, &depenCtx);
        if (!depenCtx.hasOverlap) {
            break;
        }
        const shared::Vec2 normal = fromB2(depenCtx.pushNormal);
        currentPos = currentPos + normal * (depenCtx.deepestDepth + margin);
        if (config.motionMode == shared::CharacterBody2DMotionMode::Grounded) {
            const float upDot = normal.x * up.x + normal.y * up.y;
            if (upDot >= floorCos) {
                result.onFloor = true;
                result.floorNormal = normal;
                const float upVel = currentVel.x * up.x + currentVel.y * up.y;
                if (upVel < 0.0f) {
                    currentVel = currentVel - up * upVel;
                    remainingMotion = remainingMotion - up * (remainingMotion.x * up.x + remainingMotion.y * up.y);
                }
            }
        }
    }

    const int iterations = std::max(1, maxSlides);
    for (int i = 0; i < iterations; ++i) {
        const float motionLen = std::hypot(remainingMotion.x, remainingMotion.y);
        if (motionLen < 1e-6f) {
            break;
        }

        const b2Transform stepXf{toB2(currentPos), startXf.q};
        b2ShapeProxy proxy{};
        if (shapeType == b2_circleShape) {
            const b2Circle localCircle = b2Shape_GetCircle(selfShape);
            const b2Vec2 worldCenter = b2TransformPoint(stepXf, localCircle.center);
            proxy = b2MakeProxy(&worldCenter, 1, localCircle.radius);
        } else {
            const b2Polygon localPoly = b2Shape_GetPolygon(selfShape);
            std::array<b2Vec2, B2_MAX_POLYGON_VERTICES> worldVerts{};
            for (int v = 0; v < localPoly.count; ++v) {
                worldVerts[static_cast<std::size_t>(v)] = b2TransformPoint(stepXf, localPoly.vertices[v]);
            }
            proxy = b2MakeProxy(worldVerts.data(), localPoly.count, localPoly.radius);
        }

        CastContext ctx;
        ctx.selfBody = bodyId;
        ctx.selfShape = selfShape;
        ctx.selfXf = stepXf;
        ctx.manifoldFn = &computeManifold;
        b2World_CastShape(m_impl->worldId, &proxy, toB2(remainingMotion), queryFilter, castCallback, &ctx);

        if (!ctx.hit) {
            currentPos = currentPos + remainingMotion;
            break;
        }

        const shared::Vec2 normal = fromB2(ctx.normal);
        // advance to the contact point and separate along the surface normal so glancing hits still slide horizontally
        currentPos = currentPos + remainingMotion * ctx.fraction + normal * margin;

        if (config.motionMode == shared::CharacterBody2DMotionMode::Floating) {
            result.onWall = true;
            result.wallNormal = normal;
        } else {
            const float upDot = normal.x * up.x + normal.y * up.y;
            if (upDot >= floorCos) {
                result.onFloor = true;
                result.floorNormal = normal;
            } else if (-upDot >= floorCos) {
                result.onCeiling = true;
                result.ceilingNormal = normal;
            } else {
                result.onWall = true;
                result.wallNormal = normal;
            }
        }

        const float leftover = 1.0f - ctx.fraction;
        shared::Vec2 leftoverMotion = remainingMotion * leftover;

        const bool blockCeilingSlide =
            !config.slideOnCeiling && config.motionMode == shared::CharacterBody2DMotionMode::Grounded && (-(normal.x * up.x + normal.y * up.y) >= floorCos);
        if (blockCeilingSlide) {
            const float upVel = currentVel.x * up.x + currentVel.y * up.y;
            if (upVel > 0.0f) {
                currentVel = currentVel - up * upVel;
            }
            break;
        }

        const float mDot = leftoverMotion.x * normal.x + leftoverMotion.y * normal.y;
        if (mDot < 0.0f) {
            leftoverMotion = leftoverMotion - normal * mDot;
        }
        const float upVelBefore = currentVel.x * up.x + currentVel.y * up.y;
        const float vDot = currentVel.x * normal.x + currentVel.y * normal.y;
        if (vDot < 0.0f) {
            currentVel = currentVel - normal * vDot;
        }
        // prevent horizontal movement against a rounded tile corner at a cliff edge from launching the player upward
        if (config.motionMode == shared::CharacterBody2DMotionMode::Grounded && upVelBefore <= 0.0f) {
            const float upDot = normal.x * up.x + normal.y * up.y;
            const float upVelAfter = currentVel.x * up.x + currentVel.y * up.y;
            if (upDot >= floorCos && upVelAfter > 0.0f) {
                currentVel = currentVel - up * upVelAfter;
            }
        }

        remainingMotion = leftoverMotion;
    }

    result.position = currentPos;
    result.velocity = currentVel;

    // probe just below the character so safeMargin separation does not cause onFloor to flicker
    if (config.motionMode == shared::CharacterBody2DMotionMode::Grounded && !result.onFloor) {
        const float upVel = currentVel.x * up.x + currentVel.y * up.y;
        if (upVel <= 1e-4f) {
            const float probeDist = std::max(margin * 2.0f, 0.02f);
            const shared::Vec2 probeMotion = up * (-probeDist);
            const b2Transform probeXf{toB2(currentPos), startXf.q};
            b2ShapeProxy probeProxy{};
            if (shapeType == b2_circleShape) {
                const b2Circle localCircle = b2Shape_GetCircle(selfShape);
                const b2Vec2 worldCenter = b2TransformPoint(probeXf, localCircle.center);
                probeProxy = b2MakeProxy(&worldCenter, 1, localCircle.radius);
            } else {
                const b2Polygon localPoly = b2Shape_GetPolygon(selfShape);
                std::array<b2Vec2, B2_MAX_POLYGON_VERTICES> worldVerts{};
                for (int v = 0; v < localPoly.count; ++v) {
                    worldVerts[static_cast<std::size_t>(v)] = b2TransformPoint(probeXf, localPoly.vertices[v]);
                }
                probeProxy = b2MakeProxy(worldVerts.data(), localPoly.count, localPoly.radius);
            }

            CastContext probeCtx;
            probeCtx.selfBody = bodyId;
            probeCtx.selfShape = selfShape;
            probeCtx.selfXf = probeXf;
            probeCtx.manifoldFn = &computeManifold;
            b2World_CastShape(m_impl->worldId, &probeProxy, toB2(probeMotion), queryFilter, castCallback, &probeCtx);
            if (probeCtx.hit) {
                const shared::Vec2 normal = fromB2(probeCtx.normal);
                const float upDot = normal.x * up.x + normal.y * up.y;
                if (upDot >= floorCos) {
                    result.onFloor = true;
                    result.floorNormal = normal;
                }
            }
        }
    }

    b2Body_SetTransform(bodyId, toB2(currentPos), startXf.q);
    // keep the kinematic body velocity zeroed so b2World_Step does not double-move it
    b2Body_SetLinearVelocity(bodyId, b2Vec2_zero);
    return result;
}

RaycastHit2D PhysicsWorld2D::raycastClosest(shared::Vec2 origin, shared::Vec2 translation) const
{
    RaycastHit2D result;
    if (!isInitialized()) {
        return result;
    }

    const b2QueryFilter filter = b2DefaultQueryFilter();
    const b2RayResult hit = b2World_CastRayClosest(m_impl->worldId, toB2(origin), toB2(translation), filter);
    if (!hit.hit || !b2Shape_IsValid(hit.shapeId)) {
        return result;
    }

    result.hit = true;
    result.entity = decodeEntityId(b2Shape_GetUserData(hit.shapeId));
    result.point = fromB2(hit.point);
    result.normal = fromB2(hit.normal);
    result.fraction = hit.fraction;
    return result;
}

bool PhysicsWorld2D::isGrounded(shared::EntityId entityId, float extraDistance, float maxSlopeDegrees) const
{
    if (!isInitialized()) {
        return false;
    }
    const auto it = m_impl->entityBodies.find(entityId);
    if (it == m_impl->entityBodies.end() || !b2Body_IsValid(it->second)) {
        return false;
    }

    b2AABB aabb{};
    if (!computeSolidBodyAabb(it->second, aabb)) {
        return false;
    }

    constexpr float kPi = 3.14159265358979323846f;
    const float clampedSlope = std::clamp(maxSlopeDegrees, 0.0f, 89.9f);
    const float clampedExtra = std::max(0.0f, extraDistance);
    const float width = aabb.upperBound.x - aabb.lowerBound.x;
    const float height = aabb.upperBound.y - aabb.lowerBound.y;
    const float xInset = std::min(0.05f, width * 0.25f);
    const float yInset = std::min(0.05f, height * 0.25f);
    const float rayStartY = aabb.lowerBound.y + yInset;
    const b2Vec2 rayTranslation{0.0f, -(yInset + clampedExtra)};

    const float sampleXs[3] = {
        aabb.lowerBound.x + xInset,
        (aabb.lowerBound.x + aabb.upperBound.x) * 0.5f,
        aabb.upperBound.x - xInset,
    };

    const b2QueryFilter filter = b2DefaultQueryFilter();
    GroundCheckContext ctx;
    ctx.selfBody = it->second;
    ctx.minNormalY = std::cos(clampedSlope * (kPi / 180.0f));

    for (const float x : sampleXs) {
        b2World_CastRay(m_impl->worldId, {x, rayStartY}, rayTranslation, filter, groundCheckCallback, &ctx);
        if (ctx.grounded) {
            return true;
        }
    }
    return false;
}

std::vector<shared::EntityId> PhysicsWorld2D::overlapAabb(shared::Vec2 minCorner, shared::Vec2 maxCorner) const
{
    std::vector<shared::EntityId> results;
    if (!isInitialized()) {
        return results;
    }

    const b2AABB aabb{toB2(minCorner), toB2(maxCorner)};
    const b2QueryFilter filter = b2DefaultQueryFilter();
    OverlapContext ctx{&results};
    b2World_OverlapAABB(m_impl->worldId, aabb, filter, overlapCallback, &ctx);
    return results;
}

namespace
{

shared::Vec4 resolveShapeDebugColor(b2BodyId bodyId, b2ShapeId shapeId, bool isTilemap, const CollisionDebugOptions &options)
{
    if (b2Shape_IsSensor(shapeId)) {
        return options.triggerColor;
    }
    if (isTilemap) {
        return options.tilemapColor;
    }
    switch (b2Body_GetType(bodyId)) {
    case b2_dynamicBody:
        return options.dynamicBodyColor;
    case b2_kinematicBody:
        return options.kinematicBodyColor;
    case b2_staticBody:
    default:
        return options.staticBodyColor;
    }
}

shared::Vec4 withFillAlpha(shared::Vec4 color, float fillAlpha)
{
    color.a *= std::clamp(fillAlpha, 0.0f, 1.0f);
    return color;
}

void emitDebugPolygon(const CollisionDebugDrawSink &sink,
                      const CollisionDebugOptions &options,
                      const b2Transform &transform,
                      const b2Polygon &polygon,
                      const shared::Vec4 &outlineColor)
{
    if (polygon.count < 3) {
        return;
    }
    std::array<shared::Vec2, B2_MAX_POLYGON_VERTICES> worldVerts{};
    for (int i = 0; i < polygon.count; ++i) {
        worldVerts[static_cast<std::size_t>(i)] = fromB2(b2TransformPoint(transform, polygon.vertices[i]));
    }
    const std::span<const shared::Vec2> verts(worldVerts.data(), static_cast<std::size_t>(polygon.count));

    if (options.drawFill && sink.drawFilledPolygon) {
        sink.drawFilledPolygon(verts, withFillAlpha(outlineColor, options.fillAlpha));
    }
    if (options.drawOutlines && sink.drawLine) {
        for (std::size_t i = 0; i < verts.size(); ++i) {
            sink.drawLine(verts[i], verts[(i + 1) % verts.size()], outlineColor);
        }
    }
}

void emitDebugShape(const CollisionDebugDrawSink &sink,
                    const CollisionDebugOptions &options,
                    const b2Transform &transform,
                    b2ShapeId shapeId,
                    const shared::Vec4 &outlineColor)
{
    switch (b2Shape_GetType(shapeId)) {
    case b2_polygonShape: {
        const b2Polygon polygon = b2Shape_GetPolygon(shapeId);
        emitDebugPolygon(sink, options, transform, polygon, outlineColor);
        break;
    }
    case b2_circleShape: {
        const b2Circle circle = b2Shape_GetCircle(shapeId);
        const shared::Vec2 center = fromB2(b2TransformPoint(transform, circle.center));
        if (options.drawFill && sink.drawFilledCircle) {
            sink.drawFilledCircle(center, circle.radius, withFillAlpha(outlineColor, options.fillAlpha));
        }
        if (options.drawOutlines && sink.drawCircleOutline) {
            sink.drawCircleOutline(center, circle.radius, outlineColor);
            // draw an orientation radius line so rotation is readable
            if (sink.drawLine) {
                const b2Vec2 axisEnd = b2TransformPoint(transform, {circle.center.x + circle.radius, circle.center.y});
                sink.drawLine(center, fromB2(axisEnd), outlineColor);
            }
        }
        break;
    }
    case b2_segmentShape: {
        if (options.drawOutlines && sink.drawLine) {
            const b2Segment seg = b2Shape_GetSegment(shapeId);
            sink.drawLine(fromB2(b2TransformPoint(transform, seg.point1)), fromB2(b2TransformPoint(transform, seg.point2)), outlineColor);
        }
        break;
    }
    case b2_chainSegmentShape: {
        if (options.drawOutlines && sink.drawLine) {
            const b2ChainSegment chain = b2Shape_GetChainSegment(shapeId);
            sink.drawLine(fromB2(b2TransformPoint(transform, chain.segment.point1)), fromB2(b2TransformPoint(transform, chain.segment.point2)), outlineColor);
        }
        break;
    }
    case b2_capsuleShape: {
        const b2Capsule capsule = b2Shape_GetCapsule(shapeId);
        const shared::Vec2 p1 = fromB2(b2TransformPoint(transform, capsule.center1));
        const shared::Vec2 p2 = fromB2(b2TransformPoint(transform, capsule.center2));
        if (options.drawFill && sink.drawFilledCircle) {
            const shared::Vec4 fillColor = withFillAlpha(outlineColor, options.fillAlpha);
            sink.drawFilledCircle(p1, capsule.radius, fillColor);
            sink.drawFilledCircle(p2, capsule.radius, fillColor);
        }
        if (options.drawOutlines && sink.drawCircleOutline) {
            sink.drawCircleOutline(p1, capsule.radius, outlineColor);
            sink.drawCircleOutline(p2, capsule.radius, outlineColor);
        }
        break;
    }
    default:
        break;
    }
}

} // namespace

void PhysicsWorld2D::debugDraw(const CollisionDebugDrawSink &sink, const CollisionDebugOptions &options) const
{
    if (!isInitialized() || !options.enabled) {
        return;
    }
    if (!options.drawFill && !options.drawOutlines) {
        return;
    }

    std::vector<b2ShapeId> shapes;
    for (const auto &[entityId, bodyId] : m_impl->entityBodies) {
        if (!b2Body_IsValid(bodyId)) {
            continue;
        }
        const bool isTilemap = m_impl->tilemapBodies.contains(entityId);
        if (isTilemap && !options.drawTilemapCollisions) {
            continue;
        }
        const int shapeCount = b2Body_GetShapeCount(bodyId);
        if (shapeCount <= 0) {
            continue;
        }
        shapes.resize(static_cast<std::size_t>(shapeCount));
        const int copied = b2Body_GetShapes(bodyId, shapes.data(), shapeCount);
        const b2Transform transform = b2Body_GetTransform(bodyId);
        for (int i = 0; i < copied; ++i) {
            const b2ShapeId shapeId = shapes[static_cast<std::size_t>(i)];
            if (!b2Shape_IsValid(shapeId)) {
                continue;
            }
            const auto customColorIt = m_impl->shapeDebugColors.find(b2StoreShapeId(shapeId));
            const shared::Vec4 color =
                (customColorIt != m_impl->shapeDebugColors.end()) ? customColorIt->second : resolveShapeDebugColor(bodyId, shapeId, isTilemap, options);
            emitDebugShape(sink, options, transform, shapeId, color);
        }
    }
}

void PhysicsWorld2D::setContactBeginCallback(ContactCallback callback)
{
    m_impl->contactBegin = std::move(callback);
}

void PhysicsWorld2D::setContactEndCallback(ContactCallback callback)
{
    m_impl->contactEnd = std::move(callback);
}

void PhysicsWorld2D::setSensorBeginCallback(ContactCallback callback)
{
    m_impl->sensorBegin = std::move(callback);
}

void PhysicsWorld2D::setSensorEndCallback(ContactCallback callback)
{
    m_impl->sensorEnd = std::move(callback);
}

} // namespace kaira::runtime
