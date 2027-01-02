// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "descriptorform.h"
#include "inspectorsection.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

struct DescriptorSectionOptions {
    QString title;
    QString removeTooltip;
    QString undoLabel;
    QWidget *headerLeadingWidget = nullptr;
    QString warningText;
    QString warningButtonText;
    std::function<void()> onWarningButtonClicked;
    std::function<bool(const std::vector<const kaira::shared::Entity *> &)> isWarningVisible;
};

/// self-contained inspector group box driven by PropertyDescriptor<T>
template<typename T>
class DescriptorSection final : public InspectorSection
{
public:
    using MutateFn = typename DescriptorForm<T>::MutateFn;
    using SpinBoxFactory = typename DescriptorForm<T>::SpinBoxFactory;
    using ProjectRootFn = typename DescriptorForm<T>::ProjectRootFn;
    using IsUpdatingFn = typename DescriptorForm<T>::IsUpdatingFn;
    using RemoveFn = std::function<void()>;

    DescriptorSection(QWidget *parent,
                      DescriptorSectionOptions options,
                      std::vector<PropertyDescriptor<T>> fields,
                      MutateFn onMutate,
                      RemoveFn onRemove,
                      SpinBoxFactory makeSpinBox,
                      ProjectRootFn getProjectRoot,
                      IsUpdatingFn isUpdating)
        : m_isWarningVisible(std::move(options.isWarningVisible))
    {
        m_group = new QGroupBox(options.title, parent);
        auto *outerLayout = new QVBoxLayout(m_group);

        auto *headerLayout = new QHBoxLayout();
        if (options.headerLeadingWidget != nullptr) {
            options.headerLeadingWidget->setParent(m_group);
            headerLayout->addWidget(options.headerLeadingWidget);
        }
        headerLayout->addStretch();
        auto *removeButton = new QToolButton(m_group);
        removeButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        removeButton->setToolTip(options.removeTooltip);
        removeButton->setAutoRaise(true);
        QObject::connect(removeButton, &QToolButton::clicked, m_group, [onRemove = std::move(onRemove)]() {
            if (onRemove) {
                onRemove();
            }
        });
        headerLayout->addWidget(removeButton);
        outerLayout->addLayout(headerLayout);

        if (!options.warningText.isEmpty()) {
            m_warningBanner = new QWidget(m_group);
            auto *warnLayout = new QVBoxLayout(m_warningBanner);
            warnLayout->setContentsMargins(6, 6, 6, 6);
            auto *warnLabel = new QLabel(options.warningText, m_warningBanner);
            warnLabel->setWordWrap(true);
            warnLayout->addWidget(warnLabel);
            if (!options.warningButtonText.isEmpty()) {
                auto *warnButton = new QPushButton(options.warningButtonText, m_warningBanner);
                QObject::connect(warnButton, &QPushButton::clicked, m_warningBanner, [cb = std::move(options.onWarningButtonClicked)]() {
                    if (cb) {
                        cb();
                    }
                });
                warnLayout->addWidget(warnButton);
            }
            m_warningBanner->setStyleSheet(
                QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
            outerLayout->addWidget(m_warningBanner);
        }

        auto *form = new QFormLayout();
        form->setHorizontalSpacing(6);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        m_form = std::make_unique<DescriptorForm<T>>(m_group,
                                                     form,
                                                     std::move(options.undoLabel),
                                                     std::move(fields),
                                                     std::move(onMutate),
                                                     std::move(makeSpinBox),
                                                     std::move(getProjectRoot),
                                                     std::move(isUpdating));
        outerLayout->addLayout(form);
    }

    [[nodiscard]] QWidget *widget() const override
    {
        return m_group;
    }

    void update(const std::vector<const kaira::shared::Entity *> &entities) override
    {
        const bool show = !entities.empty() && std::all_of(entities.begin(), entities.end(), [](const auto *e) {
            return e != nullptr && e->template hasComponent<T>();
        });
        m_group->setVisible(show);
        if (!show) {
            return;
        }
        if (m_warningBanner != nullptr) {
            m_warningBanner->setVisible(m_isWarningVisible && m_isWarningVisible(entities));
        }
        std::vector<const T *> comps;
        comps.reserve(entities.size());
        for (const auto *e : entities) {
            comps.push_back(e->template getComponent<T>());
        }
        m_form->refresh(comps);
    }

    void hide() override
    {
        m_group->setVisible(false);
    }

private:
    QGroupBox *m_group = nullptr;
    QWidget *m_warningBanner = nullptr;
    std::unique_ptr<DescriptorForm<T>> m_form;
    std::function<bool(const std::vector<const kaira::shared::Entity *> &)> m_isWarningVisible;
};
