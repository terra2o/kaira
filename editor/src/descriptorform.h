// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "inspectormulti.h"
#include "inspectorwidget.h"
#include "propertydescriptor.h"

#include <KColorButton>
#include <KMessageBox>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLineEdit>
#include <QSpinBox>
#include <QToolButton>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

/// builds and refreshes a QFormLayout from PropertyDescriptor entries with multi-entity mixed-state handling
template<typename T>
class DescriptorForm
{
public:
    using MutateFn = std::function<void(const QString &, const std::function<bool(T &)> &)>;
    using SpinBoxFactory = std::function<QDoubleSpinBox *(double, double)>;
    using ProjectRootFn = std::function<QString()>;
    using IsUpdatingFn = std::function<bool()>;

    DescriptorForm(QWidget *parent,
                   QFormLayout *form,
                   QString undoLabel,
                   std::vector<PropertyDescriptor<T>> fields,
                   MutateFn onMutate,
                   SpinBoxFactory makeSpinBox,
                   ProjectRootFn getProjectRoot,
                   IsUpdatingFn isUpdating)
        : m_parent(parent)
        , m_undoLabel(std::move(undoLabel))
        , m_fields(std::move(fields))
        , m_onMutate(std::move(onMutate))
        , m_makeSpinBox(std::move(makeSpinBox))
        , m_getProjectRoot(std::move(getProjectRoot))
        , m_isUpdating(std::move(isUpdating))
    {
        m_widgets.reserve(m_fields.size());
        for (const auto &field : m_fields) {
            m_widgets.push_back(buildRow(form, field));
        }
    }

    void refresh(const std::vector<const T *> &comps)
    {
        if (comps.empty()) {
            return;
        }
        const T *primary = comps.back();
        const auto eqFloat = [](float a, float b) {
            return InspectorMulti::floatsEqual(a, b);
        };
        const auto eqExact = std::equal_to<>{};

        for (std::size_t i = 0; i < m_fields.size(); ++i) {
            const auto &field = m_fields[i];
            const auto &w = m_widgets[i];

            switch (field.kind) {
            case PropertyKind::Bool: {
                const bool same = InspectorMulti::allEqual(comps, field.getBool, eqExact);
                InspectorMulti::setMixedCheckBox(w.check, same, field.getBool(*primary));
                break;
            }
            case PropertyKind::Int: {
                w.intSpin->setValue(field.getInt(*primary));
                InspectorMulti::setMixedNumericHint(w.intSpin, !InspectorMulti::allEqual(comps, field.getInt, eqExact));
                break;
            }
            case PropertyKind::Float: {
                w.floatSpin->setValue(field.getFloat(*primary));
                InspectorMulti::setMixedNumericHint(w.floatSpin, !InspectorMulti::allEqual(comps, field.getFloat, eqFloat));
                break;
            }
            case PropertyKind::Vec2: {
                const auto v = field.getVec2(*primary);
                w.floatSpin->setValue(v.x);
                w.floatSpinY->setValue(v.y);
                const bool sameX = InspectorMulti::allEqual(
                    comps,
                    [&field](const T &c) {
                        return field.getVec2(c).x;
                    },
                    eqFloat);
                const bool sameY = InspectorMulti::allEqual(
                    comps,
                    [&field](const T &c) {
                        return field.getVec2(c).y;
                    },
                    eqFloat);
                InspectorMulti::setMixedNumericHint(w.floatSpin, !sameX);
                InspectorMulti::setMixedNumericHint(w.floatSpinY, !sameY);
                break;
            }
            case PropertyKind::ColorRgb: {
                const auto c = field.getColor(*primary);
                const bool same = InspectorMulti::allEqual(comps, field.getColor, [&eqFloat](const auto &a, const auto &b) {
                    return eqFloat(a.x, b.x) && eqFloat(a.y, b.y) && eqFloat(a.z, b.z);
                });
                InspectorMulti::setMixedColorButton(w.colorButton,
                                                    !same,
                                                    QColor::fromRgbF(std::clamp(c.x, 0.0f, 1.0f), std::clamp(c.y, 0.0f, 1.0f), std::clamp(c.z, 0.0f, 1.0f)));
                break;
            }
            case PropertyKind::ColorRgba: {
                const auto c = field.getColor(*primary);
                const bool same = InspectorMulti::allEqual(comps, field.getColor, [&eqFloat](const auto &a, const auto &b) {
                    return eqFloat(a.x, b.x) && eqFloat(a.y, b.y) && eqFloat(a.z, b.z) && eqFloat(a.w, b.w);
                });
                InspectorMulti::setMixedColorButton(
                    w.colorButton,
                    !same,
                    QColor::fromRgbF(std::clamp(c.x, 0.0f, 1.0f), std::clamp(c.y, 0.0f, 1.0f), std::clamp(c.z, 0.0f, 1.0f), std::clamp(c.w, 0.0f, 1.0f)));
                break;
            }
            case PropertyKind::Enum: {
                const bool same = InspectorMulti::allEqual(comps, field.getInt, eqExact);
                InspectorMulti::setMixedComboBox(w.combo, same, field.getInt(*primary));
                break;
            }
            case PropertyKind::AssetPath: {
                const bool same = InspectorMulti::allEqual(comps, field.getString, eqExact);
                InspectorMulti::setMixedLineEdit(w.lineEdit, same, QString::fromStdString(field.getString(*primary)), field.placeholder);
                break;
            }
            }
        }
    }

private:
    struct FieldWidgets {
        QCheckBox *check = nullptr;
        QSpinBox *intSpin = nullptr;
        QDoubleSpinBox *floatSpin = nullptr;
        QDoubleSpinBox *floatSpinY = nullptr;
        KColorButton *colorButton = nullptr;
        QComboBox *combo = nullptr;
        QLineEdit *lineEdit = nullptr;
    };

    FieldWidgets buildRow(QFormLayout *form, const PropertyDescriptor<T> &field)
    {
        FieldWidgets w;
        switch (field.kind) {
        case PropertyKind::Bool: {
            w.check = new QCheckBox(field.label, m_parent);
            form->addRow(QString(), w.check);
            QObject::connect(w.check, &QCheckBox::clicked, m_parent, [this, check = w.check, get = field.getBool, set = field.setBool]() {
                const bool val = InspectorMulti::resolveCheckBoxValue(check);
                m_onMutate(m_undoLabel, [get, set, val](T &c) {
                    if (get(c) == val) {
                        return false;
                    }
                    set(c, val);
                    return true;
                });
            });
            break;
        }
        case PropertyKind::Int: {
            w.intSpin = new QSpinBox(m_parent);
            w.intSpin->setRange(static_cast<int>(field.minValue), static_cast<int>(field.maxValue));
            w.intSpin->setSingleStep(std::max(1, static_cast<int>(field.step)));
            w.intSpin->setValue(static_cast<int>(field.defaultValue));
            InspectorWidget::makeCompactSpinBox(w.intSpin);
            form->addRow(field.label, w.intSpin);
            QObject::connect(w.intSpin, qOverload<int>(&QSpinBox::valueChanged), m_parent, [this, get = field.getInt, set = field.setInt](int val) {
                if (m_isUpdating()) {
                    return;
                }
                m_onMutate(m_undoLabel, [get, set, val](T &c) {
                    if (get(c) == val) {
                        return false;
                    }
                    set(c, val);
                    return true;
                });
            });
            break;
        }
        case PropertyKind::Float: {
            w.floatSpin = m_makeSpinBox(field.defaultValue, field.step);
            w.floatSpin->setRange(field.minValue, field.maxValue);
            form->addRow(field.label, w.floatSpin);
            QObject::connect(w.floatSpin,
                             qOverload<double>(&QDoubleSpinBox::valueChanged),
                             m_parent,
                             [this, get = field.getFloat, set = field.setFloat](double val) {
                                 if (m_isUpdating()) {
                                     return;
                                 }
                                 const float f = static_cast<float>(val);
                                 m_onMutate(m_undoLabel, [get, set, f](T &c) {
                                     if (InspectorMulti::floatsEqual(get(c), f)) {
                                         return false;
                                     }
                                     set(c, f);
                                     return true;
                                 });
                             });
            break;
        }
        case PropertyKind::Vec2: {
            w.floatSpin = m_makeSpinBox(field.defaultValue, field.step);
            w.floatSpinY = m_makeSpinBox(field.defaultY, field.step);
            auto *row = new QHBoxLayout();
            row->addWidget(w.floatSpin);
            row->addWidget(w.floatSpinY);
            form->addRow(field.label, row);
            QObject::connect(w.floatSpin,
                             qOverload<double>(&QDoubleSpinBox::valueChanged),
                             m_parent,
                             [this, get = field.getVec2, set = field.setVec2](double val) {
                                 if (m_isUpdating()) {
                                     return;
                                 }
                                 const float f = static_cast<float>(val);
                                 m_onMutate(m_undoLabel, [get, set, f](T &c) {
                                     auto v = get(c);
                                     if (InspectorMulti::floatsEqual(v.x, f)) {
                                         return false;
                                     }
                                     v.x = f;
                                     set(c, v);
                                     return true;
                                 });
                             });
            QObject::connect(w.floatSpinY,
                             qOverload<double>(&QDoubleSpinBox::valueChanged),
                             m_parent,
                             [this, get = field.getVec2, set = field.setVec2](double val) {
                                 if (m_isUpdating()) {
                                     return;
                                 }
                                 const float f = static_cast<float>(val);
                                 m_onMutate(m_undoLabel, [get, set, f](T &c) {
                                     auto v = get(c);
                                     if (InspectorMulti::floatsEqual(v.y, f)) {
                                         return false;
                                     }
                                     v.y = f;
                                     set(c, v);
                                     return true;
                                 });
                             });
            break;
        }
        case PropertyKind::ColorRgb:
        case PropertyKind::ColorRgba: {
            const bool hasAlpha = (field.kind == PropertyKind::ColorRgba);
            w.colorButton = new KColorButton(Qt::white, m_parent);
            w.colorButton->setAlphaChannelEnabled(hasAlpha);
            form->addRow(field.label, w.colorButton);
            QObject::connect(w.colorButton,
                             &KColorButton::changed,
                             m_parent,
                             [this, hasAlpha, get = field.getColor, set = field.setColor](const QColor &color) {
                                 if (m_isUpdating()) {
                                     return;
                                 }
                                 const kaira::shared::Vec4 next{static_cast<float>(color.redF()),
                                                                static_cast<float>(color.greenF()),
                                                                static_cast<float>(color.blueF()),
                                                                hasAlpha ? static_cast<float>(color.alphaF()) : 1.0f};
                                 m_onMutate(m_undoLabel, [hasAlpha, get, set, next](T &c) {
                                     const auto cur = get(c);
                                     const bool sameRgb = InspectorMulti::floatsEqual(cur.x, next.x) && InspectorMulti::floatsEqual(cur.y, next.y)
                                         && InspectorMulti::floatsEqual(cur.z, next.z);
                                     if (sameRgb && (!hasAlpha || InspectorMulti::floatsEqual(cur.w, next.w))) {
                                         return false;
                                     }
                                     set(c, next);
                                     return true;
                                 });
                             });
            break;
        }
        case PropertyKind::Enum: {
            w.combo = new QComboBox(m_parent);
            InspectorWidget::makeCompactComboBox(w.combo);
            for (const auto &opt : field.enumOptions) {
                w.combo->addItem(opt.label, opt.value);
            }
            form->addRow(field.label, w.combo);
            QObject::connect(w.combo,
                             qOverload<int>(&QComboBox::currentIndexChanged),
                             m_parent,
                             [this, combo = w.combo, get = field.getInt, set = field.setInt](int idx) {
                                 if (m_isUpdating() || idx < 0) {
                                     return;
                                 }
                                 const int val = combo->itemData(idx).toInt();
                                 m_onMutate(m_undoLabel, [get, set, val](T &c) {
                                     if (get(c) == val) {
                                         return false;
                                     }
                                     set(c, val);
                                     return true;
                                 });
                             });
            break;
        }
        case PropertyKind::AssetPath: {
            auto *rowWidget = new QWidget(m_parent);
            auto *rowLayout = new QHBoxLayout(rowWidget);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            w.lineEdit = new QLineEdit(rowWidget);
            InspectorWidget::makeCompactLineEdit(w.lineEdit);
            w.lineEdit->setPlaceholderText(field.placeholder);
            auto *browseButton = new QToolButton(rowWidget);
            browseButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
            browseButton->setToolTip(field.browseTooltip);
            rowLayout->addWidget(w.lineEdit);
            rowLayout->addWidget(browseButton);
            form->addRow(field.label, rowWidget);

            QObject::connect(w.lineEdit, &QLineEdit::editingFinished, m_parent, [this, edit = w.lineEdit, get = field.getString, set = field.setString]() {
                if (!InspectorMulti::shouldCommitLineEdit(edit)) {
                    return;
                }
                const std::string path = edit->text().trimmed().toStdString();
                m_onMutate(m_undoLabel, [get, set, path](T &c) {
                    if (get(c) == path) {
                        return false;
                    }
                    set(c, path);
                    return true;
                });
            });
            QObject::connect(browseButton,
                             &QToolButton::clicked,
                             m_parent,
                             [this,
                              edit = w.lineEdit,
                              title = field.browseTitle,
                              filter = field.fileFilter,
                              errText = field.outsideProjectError,
                              get = field.getString,
                              set = field.setString]() {
                                 const QString projectRoot = m_getProjectRoot();
                                 const QString path = QFileDialog::getOpenFileName(m_parent, title, projectRoot, filter);
                                 if (path.isEmpty()) {
                                     return;
                                 }
                                 QString storedPath = path;
                                 if (!projectRoot.isEmpty()) {
                                     const QString canonicalRoot = QFileInfo(projectRoot).canonicalFilePath();
                                     const QString canonicalFile = QFileInfo(path).canonicalFilePath();
                                     const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
                                     if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
                                         KMessageBox::error(m_parent, errText, title);
                                         return;
                                     }
                                     storedPath = relative;
                                 }
                                 edit->setText(storedPath);
                                 const std::string newPath = storedPath.toStdString();
                                 m_onMutate(m_undoLabel, [get, set, newPath](T &c) {
                                     if (get(c) == newPath) {
                                         return false;
                                     }
                                     set(c, newPath);
                                     return true;
                                 });
                             });
            break;
        }
        }
        return w;
    }

    QWidget *m_parent = nullptr;
    QString m_undoLabel;
    std::vector<PropertyDescriptor<T>> m_fields;
    std::vector<FieldWidgets> m_widgets;
    MutateFn m_onMutate;
    SpinBoxFactory m_makeSpinBox;
    ProjectRootFn m_getProjectRoot;
    IsUpdatingFn m_isUpdating;
};
