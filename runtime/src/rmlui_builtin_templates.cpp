// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include "rmlui_builtin_templates.hpp"

#include "kaira/runtime/ui_context.hpp"
#include "kaira_template_card_rml.hpp"
#include "kaira_template_confirm_modal_rml.hpp"
#include "kaira_template_dialog_rml.hpp"
#include "kaira_template_stat_chip_rml.hpp"
#include "kaira_template_toast_rml.hpp"

#include <array>

namespace kaira::runtime
{

namespace
{

constexpr std::array<BuiltinUiTemplate, 5> kBuiltinTemplates = {{
    {
        "?kaira/templates/dialog.rml",
        "kaira/templates/dialog.rml",
        ui_theme::kKairaTemplateDialogRml,
    },
    {
        "?kaira/templates/confirm_modal.rml",
        "kaira/templates/confirm_modal.rml",
        ui_theme::kKairaTemplateConfirmModalRml,
    },
    {
        "?kaira/templates/card.rml",
        "kaira/templates/card.rml",
        ui_theme::kKairaTemplateCardRml,
    },
    {
        "?kaira/templates/stat_chip.rml",
        "kaira/templates/stat_chip.rml",
        ui_theme::kKairaTemplateStatChipRml,
    },
    {
        "?kaira/templates/toast.rml",
        "kaira/templates/toast.rml",
        ui_theme::kKairaTemplateToastRml,
    },
}};

const BuiltinUiTemplate *findTemplateEntry(std::string_view uri)
{
    for (const auto &entry : kBuiltinTemplates) {
        if (entry.uri == uri) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

std::span<const BuiltinUiTemplate> builtinUiTemplates()
{
    return kBuiltinTemplates;
}

std::string_view lookupBuiltinUiTemplate(std::string_view uri)
{
    if (const auto *entry = findTemplateEntry(uri)) {
        return entry->content;
    }
    return {};
}

std::string_view builtinTemplateOverridePath(std::string_view uri)
{
    if (const auto *entry = findTemplateEntry(uri)) {
        return entry->overridePath;
    }
    return {};
}

} // namespace kaira::runtime
