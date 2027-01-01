// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "atlasregiondialog.h"
#include "inspectorwidget.h"
#include "undocommands.h"

#include <kaira/runtime/script_engine.hpp>
#include <kaira/shared/scene_resolver.hpp>
#include <kaira/shared/scene_serializer.hpp>

#include <KColorButton>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KMessageBox>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QTransform>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_set>

void InspectorWidget::applySpriteValue(const kaira::shared::SpriteComponent &oldVal, const kaira::shared::SpriteComponent &newVal, const QString &text)
{
    if (m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(
            new SetComponentCommand<kaira::shared::SpriteComponent>(m_scene, m_entityId, oldVal, newVal, text, [this](kaira::shared::EntityId targetId) {
                refreshEntity(targetId);
            }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::rebuildShaderParamsList(const kaira::shared::SpriteComponent &sprite)
{
    if (m_spriteShaderParamsLayout == nullptr) {
        return;
    }

    while (QLayoutItem *item = m_spriteShaderParamsLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    for (std::size_t i = 0; i < sprite.shaderParams.size(); ++i) {
        const auto &param = sprite.shaderParams[i];
        auto *row = new QWidget(m_spriteShaderParamsContainer);
        auto *rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(2);

        auto *topLine = new QHBoxLayout();
        topLine->setContentsMargins(0, 0, 0, 0);

        auto *nameEdit = new QLineEdit(QString::fromStdString(param.name), row);
        makeCompactLineEdit(nameEdit);
        nameEdit->setPlaceholderText(i18n("param name"));

        auto *typeCombo = new QComboBox(row);
        makeCompactComboBox(typeCombo, 56);
        typeCombo->addItem(i18n("float"), 0);
        typeCombo->addItem(i18n("vec2"), 1);
        typeCombo->addItem(i18n("vec4"), 2);

        int currentType = 0;
        if (std::holds_alternative<kaira::shared::Vec2>(param.value)) {
            currentType = 1;
        } else if (std::holds_alternative<kaira::shared::Vec4>(param.value)) {
            currentType = 2;
        }
        typeCombo->setCurrentIndex(currentType);

        auto *removeButton = new QToolButton(row);
        removeButton->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
        removeButton->setToolTip(i18n("Remove shader parameter"));

        topLine->addWidget(nameEdit, 1);
        topLine->addWidget(typeCombo);
        topLine->addWidget(removeButton);
        rowLayout->addLayout(topLine);

        auto *valContainer = new QWidget(row);
        auto makeParamSpin = [valContainer](double value) {
            auto *spin = new QDoubleSpinBox(valContainer);
            spin->setRange(-100000.0, 100000.0);
            spin->setDecimals(3);
            spin->setSingleStep(0.1);
            spin->setValue(value);
            makeCompactSpinBox(spin);
            return spin;
        };

        auto commitEdit = [this, i](const std::function<void(kaira::shared::SpriteShaderParam &)> &mutator, const QString &label) {
            if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            if (entity == nullptr) {
                return;
            }
            const auto *existing = entity->getComponent<kaira::shared::SpriteComponent>();
            if (existing == nullptr || i >= existing->shaderParams.size()) {
                return;
            }
            kaira::shared::SpriteComponent oldVal = *existing;
            kaira::shared::SpriteComponent newVal = *existing;
            mutator(newVal.shaderParams[i]);
            applySpriteValue(oldVal, newVal, label);
        };

        connect(nameEdit, &QLineEdit::editingFinished, this, [commitEdit, nameEdit]() {
            const std::string newName = nameEdit->text().trimmed().toStdString();
            commitEdit(
                [&newName](kaira::shared::SpriteShaderParam &p) {
                    p.name = newName;
                },
                i18n("Rename Shader Param"));
        });

        connect(typeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [commitEdit, typeCombo](int idx) {
            const int typeId = typeCombo->itemData(idx).toInt();
            commitEdit(
                [typeId](kaira::shared::SpriteShaderParam &p) {
                    if (typeId == 1) {
                        p.value = kaira::shared::Vec2{0.0f, 0.0f};
                    } else if (typeId == 2) {
                        p.value = kaira::shared::Vec4{0.0f, 0.0f, 0.0f, 1.0f};
                    } else {
                        p.value = 0.0f;
                    }
                },
                i18n("Change Shader Param Type"));
        });

        connect(removeButton, &QToolButton::clicked, this, [this, i]() {
            if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            if (entity == nullptr) {
                return;
            }
            const auto *existing = entity->getComponent<kaira::shared::SpriteComponent>();
            if (existing == nullptr || i >= existing->shaderParams.size()) {
                return;
            }
            kaira::shared::SpriteComponent oldVal = *existing;
            kaira::shared::SpriteComponent newVal = *existing;
            newVal.shaderParams.erase(newVal.shaderParams.begin() + static_cast<std::ptrdiff_t>(i));
            applySpriteValue(oldVal, newVal, i18n("Remove Shader Param"));
        });

        std::visit(
            [&](const auto &v) {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, float>) {
                    auto *valLine = new QHBoxLayout(valContainer);
                    valLine->setContentsMargins(0, 0, 0, 0);
                    auto *s0 = makeParamSpin(v);
                    valLine->addWidget(s0);
                    connect(s0, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [commitEdit](double val) {
                        commitEdit(
                            [val](kaira::shared::SpriteShaderParam &p) {
                                p.value = static_cast<float>(val);
                            },
                            i18n("Edit Shader Param"));
                    });
                } else if constexpr (std::is_same_v<T, kaira::shared::Vec2>) {
                    auto *valLine = new QHBoxLayout(valContainer);
                    valLine->setContentsMargins(0, 0, 0, 0);
                    auto *s0 = makeParamSpin(v.x);
                    auto *s1 = makeParamSpin(v.y);
                    valLine->addWidget(s0);
                    valLine->addWidget(s1);
                    auto applyVec2 = [commitEdit, s0, s1]() {
                        const kaira::shared::Vec2 next{static_cast<float>(s0->value()), static_cast<float>(s1->value())};
                        commitEdit(
                            [next](kaira::shared::SpriteShaderParam &p) {
                                p.value = next;
                            },
                            i18n("Edit Shader Param"));
                    };
                    connect(s0, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applyVec2);
                    connect(s1, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applyVec2);
                } else {
                    auto *valLayout = new QVBoxLayout(valContainer);
                    valLayout->setContentsMargins(0, 0, 0, 0);
                    valLayout->setSpacing(2);
                    auto *s0 = makeParamSpin(v.x);
                    auto *s1 = makeParamSpin(v.y);
                    auto *s2 = makeParamSpin(v.z);
                    auto *s3 = makeParamSpin(v.w);
                    valLayout->addWidget(makeLabeledRow(i18n("X"), s0, valContainer));
                    valLayout->addWidget(makeLabeledRow(i18n("Y"), s1, valContainer));
                    valLayout->addWidget(makeLabeledRow(i18n("Z"), s2, valContainer));
                    valLayout->addWidget(makeLabeledRow(i18n("W"), s3, valContainer));
                    auto applyVec4 = [commitEdit, s0, s1, s2, s3]() {
                        const kaira::shared::Vec4 next{
                            static_cast<float>(s0->value()),
                            static_cast<float>(s1->value()),
                            static_cast<float>(s2->value()),
                            static_cast<float>(s3->value()),
                        };
                        commitEdit(
                            [next](kaira::shared::SpriteShaderParam &p) {
                                p.value = next;
                            },
                            i18n("Edit Shader Param"));
                    };
                    connect(s0, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applyVec4);
                    connect(s1, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applyVec4);
                    connect(s2, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applyVec4);
                    connect(s3, qOverload<double>(&QDoubleSpinBox::valueChanged), this, applyVec4);
                }
            },
            param.value);

        rowLayout->addWidget(valContainer);
        m_spriteShaderParamsLayout->addWidget(row);
    }
}

void InspectorWidget::onSpriteEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::SpriteComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::SpriteComponent oldVal = *existing;
    kaira::shared::SpriteComponent newVal = *existing;
    newVal.texturePath = m_spriteTextureEdit->text().trimmed().toStdString();
    newVal.color = {
        static_cast<float>(m_spriteColorR->value()),
        static_cast<float>(m_spriteColorG->value()),
        static_cast<float>(m_spriteColorB->value()),
        static_cast<float>(m_spriteColorA->value()),
    };
    newVal.size = {
        static_cast<float>(m_spriteSizeX->value()),
        static_cast<float>(m_spriteSizeY->value()),
    };
    newVal.layer = m_spriteLayer->value();
    newVal.flipX = m_spriteFlipX->isChecked();
    newVal.flipY = m_spriteFlipY->isChecked();
    newVal.visible = m_spriteVisible->isChecked();
    newVal.useAtlas = m_spriteUseAtlas->isChecked();
    newVal.atlasRegion = {
        static_cast<float>(m_spriteAtlasX->value()),
        static_cast<float>(m_spriteAtlasY->value()),
        static_cast<float>(m_spriteAtlasW->value()),
        static_cast<float>(m_spriteAtlasH->value()),
    };
    m_spriteAtlasRow->setVisible(newVal.useAtlas);
    newVal.shaderPath = m_spriteShaderEdit->text().trimmed().toStdString();

    applySpriteValue(oldVal, newVal, i18n("Edit Sprite"));
}

void InspectorWidget::onBrowseShader()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Select SPIR-V Shader"), m_projectRoot, i18n("SPIR-V Shaders (*.spv)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this, i18n("Shaders must be located inside the current project folder."), i18n("Select SPIR-V Shader"));
            return;
        }
        storedPath = relative;
    }
    m_spriteShaderEdit->setText(storedPath);
    onSpriteEdited();
}

void InspectorWidget::onClearShader()
{
    if (m_spriteShaderEdit->text().isEmpty()) {
        return;
    }
    m_spriteShaderEdit->clear();
    onSpriteEdited();
}

void InspectorWidget::onAddShaderParam()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::SpriteComponent>();
    if (existing == nullptr) {
        return;
    }
    kaira::shared::SpriteComponent oldVal = *existing;
    kaira::shared::SpriteComponent newVal = *existing;
    const QString defaultName = QStringLiteral("param%1").arg(newVal.shaderParams.size());
    newVal.shaderParams.push_back({defaultName.toStdString(), 0.0f});
    applySpriteValue(oldVal, newVal, i18n("Add Shader Param"));
}

void InspectorWidget::onBrowseTexture()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Select Texture Image"), m_projectRoot, i18n("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this, i18n("Texture images must be located inside the current project folder."), i18n("Select Texture Image"));
            return;
        }
        storedPath = relative;
    }
    m_spriteTextureEdit->setText(storedPath);
    onSpriteEdited();
}

void InspectorWidget::onSelectAtlasRegion()
{
    if (m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::SpriteComponent>();
    if (existing == nullptr) {
        return;
    }

    const QString rawPath = QString::fromStdString(existing->texturePath).trimmed();
    if (rawPath.isEmpty()) {
        KMessageBox::information(this, i18n("Assign a texture image to this Sprite before selecting an atlas region."), i18n("Select Atlas Region"));
        return;
    }

    QString fullPath = rawPath;
    if (!QFileInfo(rawPath).isAbsolute() && !m_projectRoot.isEmpty()) {
        fullPath = QDir(m_projectRoot).filePath(rawPath);
    }

    QImage image(fullPath);
    if (image.isNull()) {
        KMessageBox::error(this, i18n("Failed to load texture image: %1", fullPath), i18n("Select Atlas Region"));
        return;
    }

    AtlasRegionDialog dialog(image, existing->atlasRegion, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const kaira::shared::SpriteComponent oldVal = *existing;
    kaira::shared::SpriteComponent newVal = *existing;
    newVal.useAtlas = true;
    newVal.atlasRegion = dialog.selectedRegion();
    applySpriteValue(oldVal, newVal, i18n("Select Atlas Region"));
}
