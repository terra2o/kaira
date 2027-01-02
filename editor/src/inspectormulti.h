// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <KColorButton>
#include <KLocalizedString>

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QFont>
#include <QLineEdit>
#include <QString>
#include <QVariant>

#include <cmath>
#include <string>
#include <vector>

namespace InspectorMulti
{

inline constexpr const char *kMixedProperty = "kairaMixed";
inline constexpr const char *kBaseTooltipProperty = "kairaBaseTooltip";

inline bool floatsEqual(float a, float b, float eps = 1e-4f)
{
    return std::abs(a - b) <= eps;
}

template<typename T, typename Getter, typename Eq>
inline bool allEqual(const std::vector<const T *> &items, Getter &&getter, Eq &&eq)
{
    if (items.size() <= 1) {
        return true;
    }
    const auto first = getter(*items.front());
    for (std::size_t i = 1; i < items.size(); ++i) {
        if (!eq(first, getter(*items[i]))) {
            return false;
        }
    }
    return true;
}

inline void storeBaseTooltip(QWidget *widget)
{
    if (!widget->property(kBaseTooltipProperty).isValid()) {
        widget->setProperty(kBaseTooltipProperty, widget->toolTip());
    }
}

inline QString baseTooltip(QWidget *widget)
{
    storeBaseTooltip(widget);
    return widget->property(kBaseTooltipProperty).toString();
}

inline void applyMixedTooltip(QWidget *widget, bool isMixed)
{
    const QString base = baseTooltip(widget);
    if (!isMixed) {
        widget->setToolTip(base);
        return;
    }
    const QString hint = i18n("Mixed values; editing applies to all selected entities");
    widget->setToolTip(base.isEmpty() ? hint : QStringLiteral("%1\n%2").arg(base, hint));
}

inline void setMixedCheckBox(QCheckBox *box, bool allSame, bool value)
{
    if (allSame) {
        box->setTristate(false);
        box->setCheckState(value ? Qt::Checked : Qt::Unchecked);
    } else {
        box->setTristate(true);
        box->setCheckState(Qt::PartiallyChecked);
    }
    box->setProperty(kMixedProperty, !allSame);
    applyMixedTooltip(box, !allSame);
}

inline void setMixedLineEdit(QLineEdit *edit, bool allSame, const QString &value, const QString &defaultPlaceholder)
{
    edit->setProperty(kMixedProperty, !allSame);
    if (allSame) {
        edit->setText(value);
        edit->setPlaceholderText(defaultPlaceholder);
    } else {
        edit->clear();
        edit->setPlaceholderText(i18n("Mixed"));
    }
    applyMixedTooltip(edit, !allSame);
}

inline void setMixedComboBox(QComboBox *combo, bool allSame, const QVariant &data)
{
    combo->setProperty(kMixedProperty, !allSame);
    if (allSame) {
        const int idx = combo->findData(data);
        combo->setCurrentIndex(idx >= 0 ? idx : 0);
        combo->setPlaceholderText(QString());
    } else {
        combo->setCurrentIndex(-1);
        combo->setPlaceholderText(i18n("Mixed"));
    }
    applyMixedTooltip(combo, !allSame);
}

inline void setMixedNumericHint(QAbstractSpinBox *box, bool isMixed)
{
    box->setProperty(kMixedProperty, isMixed);
    QFont font = box->font();
    font.setItalic(isMixed);
    box->setFont(font);
    applyMixedTooltip(box, isMixed);
}

inline void setMixedColorButton(KColorButton *button, bool isMixed, const QColor &color)
{
    button->setProperty(kMixedProperty, isMixed);
    button->setColor(color);
    applyMixedTooltip(button, isMixed);
}

/// returns false when a mixed line edit lost focus without user input
inline bool shouldCommitLineEdit(QLineEdit *edit)
{
    if (edit->property(kMixedProperty).toBool() && edit->text().trimmed().isEmpty()) {
        return false;
    }
    return true;
}

/// collapses a tristate checkbox back to a normal two-state checkbox on user click
inline bool resolveCheckBoxValue(QCheckBox *box)
{
    const bool checked = (box->checkState() != Qt::Unchecked);
    box->setTristate(false);
    box->setChecked(checked);
    box->setProperty(kMixedProperty, false);
    applyMixedTooltip(box, false);
    return checked;
}

inline bool isMixedLineEdit(QLineEdit *edit)
{
    return edit->property(kMixedProperty).toBool();
}

} // namespace InspectorMulti
