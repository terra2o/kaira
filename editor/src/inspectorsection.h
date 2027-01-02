// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <vector>

class QWidget;

/// common interface for inspector component sections updated from the current entity selection
class InspectorSection
{
public:
    virtual ~InspectorSection() = default;
    [[nodiscard]] virtual QWidget *widget() const = 0;
    virtual void update(const std::vector<const kaira::shared::Entity *> &entities) = 0;
    virtual void hide() = 0;
};
