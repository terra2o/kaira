// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "selectionutils.h"

#include <unordered_set>

namespace SelectionUtils
{

std::vector<kaira::shared::EntityId> normalizeSelection(const std::vector<kaira::shared::EntityId> &ids)
{
    std::vector<kaira::shared::EntityId> result;
    result.reserve(ids.size());
    std::unordered_set<kaira::shared::EntityId> seen;
    seen.reserve(ids.size());
    for (const auto id : ids) {
        if (id == kaira::shared::kInvalidEntityId) {
            continue;
        }
        if (seen.insert(id).second) {
            result.push_back(id);
        }
    }
    return result;
}

bool isDescendantOf(const kaira::shared::Scene &scene, kaira::shared::EntityId candidateId, kaira::shared::EntityId ancestorId)
{
    if (candidateId == kaira::shared::kInvalidEntityId || ancestorId == kaira::shared::kInvalidEntityId || candidateId == ancestorId) {
        return false;
    }

    const auto *candidate = scene.findEntity(candidateId);
    if (candidate == nullptr) {
        return false;
    }

    kaira::shared::EntityId current = candidate->parent;
    std::size_t remaining = scene.entities.size();
    while (current != kaira::shared::kInvalidEntityId && remaining > 0) {
        if (current == ancestorId) {
            return true;
        }
        const auto *entity = scene.findEntity(current);
        if (entity == nullptr) {
            return false;
        }
        current = entity->parent;
        --remaining;
    }
    return false;
}

std::vector<kaira::shared::EntityId> filterTopLevelEntities(const kaira::shared::Scene &scene, const std::vector<kaira::shared::EntityId> &ids)
{
    const auto normalized = normalizeSelection(ids);
    std::unordered_set<kaira::shared::EntityId> idSet(normalized.begin(), normalized.end());

    std::vector<kaira::shared::EntityId> result;
    result.reserve(normalized.size());
    for (const auto id : normalized) {
        const auto *entity = scene.findEntity(id);
        if (entity == nullptr) {
            continue;
        }

        bool hasSelectedAncestor = false;
        kaira::shared::EntityId current = entity->parent;
        std::size_t remaining = scene.entities.size();
        while (current != kaira::shared::kInvalidEntityId && remaining > 0) {
            if (idSet.contains(current)) {
                hasSelectedAncestor = true;
                break;
            }
            const auto *parent = scene.findEntity(current);
            if (parent == nullptr) {
                break;
            }
            current = parent->parent;
            --remaining;
        }

        if (!hasSelectedAncestor) {
            result.push_back(id);
        }
    }
    return result;
}

} // namespace SelectionUtils
