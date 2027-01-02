// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <vector>

namespace SelectionUtils
{

/// strips invalid ids and duplicates while preserving order
[[nodiscard]] std::vector<kaira::shared::EntityId> normalizeSelection(const std::vector<kaira::shared::EntityId> &ids);

/// removes any entity whose ancestor is also present in `ids`
[[nodiscard]] std::vector<kaira::shared::EntityId> filterTopLevelEntities(const kaira::shared::Scene &scene, const std::vector<kaira::shared::EntityId> &ids);

/// returns true when `candidateId` is a strict descendant of `ancestorId`
[[nodiscard]] bool isDescendantOf(const kaira::shared::Scene &scene, kaira::shared::EntityId candidateId, kaira::shared::EntityId ancestorId);

} // namespace SelectionUtils
