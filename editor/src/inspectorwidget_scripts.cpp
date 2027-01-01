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
#include <array>
#include <cmath>
#include <functional>
#include <unordered_set>

void InspectorWidget::onScriptEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    const std::string newPath = m_scriptEdit->text().trimmed().toStdString();
    const auto *existing = entity->getComponent<kaira::shared::ScriptComponent>();
    const std::string oldPath = existing ? existing->scriptPath : std::string();
    if (oldPath == newPath) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetScriptCommand(m_scene, m_entityId, oldPath, newPath, [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
        }));
    } else {
        if (newPath.empty()) {
            entity->removeComponent<kaira::shared::ScriptComponent>();
        } else {
            entity->setComponent(kaira::shared::ScriptComponent{newPath});
        }
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseScript()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Select Lua Script"), m_projectRoot, i18n("Lua Scripts (*.lua)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this, i18n("Scripts must be located inside the current project folder."), i18n("Select Lua Script"));
            return;
        }
        storedPath = relative;
    }
    m_scriptEdit->setText(storedPath);
    onScriptEdited();
}

void InspectorWidget::onClearScript()
{
    m_scriptEdit->clear();
    onScriptEdited();
}

void InspectorWidget::onOpenScript()
{
    const QString path = m_scriptEdit->text().trimmed();
    if (!path.isEmpty()) {
        Q_EMIT openScriptRequested(path);
    }
}

namespace
{

QString formatExportLabel(const kaira::runtime::ScriptExportDescriptor &desc)
{
    if (!desc.label.empty()) {
        return QString::fromStdString(desc.label);
    }
    QString raw = QString::fromStdString(desc.name);
    raw.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!raw.isEmpty()) {
        raw[0] = raw[0].toUpper();
    }
    return raw;
}

const kaira::shared::ScriptProperty *findScriptOverride(const kaira::shared::ScriptComponent &script, const std::string &name)
{
    for (const auto &prop : script.properties) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

bool overrideValuesEqual(const kaira::shared::OverrideValue &a, const kaira::shared::OverrideValue &b)
{
    if (a.index() != b.index()) {
        return false;
    }
    return std::visit(
        [](const auto &lhs, const auto &rhs) {
            using L = std::decay_t<decltype(lhs)>;
            using R = std::decay_t<decltype(rhs)>;
            if constexpr (!std::is_same_v<L, R>) {
                return false;
            } else if constexpr (std::is_same_v<L, float>) {
                return std::fabs(lhs - rhs) < 1e-6f;
            } else if constexpr (std::is_same_v<L, kaira::shared::Vec2>) {
                return std::fabs(lhs.x - rhs.x) < 1e-6f && std::fabs(lhs.y - rhs.y) < 1e-6f;
            } else if constexpr (std::is_same_v<L, kaira::shared::Vec4>) {
                return std::fabs(lhs.x - rhs.x) < 1e-6f && std::fabs(lhs.y - rhs.y) < 1e-6f && std::fabs(lhs.z - rhs.z) < 1e-6f
                    && std::fabs(lhs.w - rhs.w) < 1e-6f;
            } else {
                return lhs == rhs;
            }
        },
        a,
        b);
}

void clearLayoutItems(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->deleteLater();
        }
        if (QLayout *childLayout = item->layout()) {
            clearLayoutItems(childLayout);
        }
        delete item;
    }
}

QString formatOverrideSummary(const kaira::shared::OverrideValue &value)
{
    return std::visit(
        [](const auto &v) -> QString {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, bool>) {
                return v ? QStringLiteral("true") : QStringLiteral("false");
            } else if constexpr (std::is_same_v<T, int>) {
                return QString::number(v);
            } else if constexpr (std::is_same_v<T, float>) {
                return QString::number(static_cast<double>(v));
            } else if constexpr (std::is_same_v<T, kaira::shared::Vec2>) {
                return QStringLiteral("(%1, %2)").arg(v.x).arg(v.y);
            } else if constexpr (std::is_same_v<T, kaira::shared::Vec4>) {
                return QStringLiteral("(%1, %2, %3, %4)").arg(v.x).arg(v.y).arg(v.z).arg(v.w);
            } else {
                return QString::fromStdString(v);
            }
        },
        value);
}

QString assetFilterForHint(const std::string &hint)
{
    if (hint == "texture" || hint == "image") {
        return i18n("Images (*.png *.jpg *.jpeg *.webp *.bmp);;All Files (*)");
    }
    if (hint == "audio" || hint == "sound") {
        return i18n("Audio (*.wav *.ogg *.mp3 *.flac);;All Files (*)");
    }
    if (hint == "scene") {
        return i18n("Kaira Scene Files (*.kscene);;All Files (*)");
    }
    return i18n("All Files (*)");
}

QString resolveProjectPath(const QString &projectRoot, const std::string &path)
{
    QString resolved = QString::fromStdString(path);
    if (!QFileInfo(resolved).isAbsolute() && !projectRoot.isEmpty()) {
        resolved = QDir(projectRoot).filePath(resolved);
    }
    return resolved;
}

const kaira::shared::OverrideValue *
findInstanceOverride(const kaira::shared::SceneInstanceComponent &instance, const std::vector<std::uint64_t> &targetPath, const std::string &propertyKey)
{
    for (const auto &entityOverride : instance.overrides) {
        if (entityOverride.targetPath != targetPath) {
            continue;
        }
        for (const auto &prop : entityOverride.properties) {
            if (prop.property == propertyKey) {
                return &prop.value;
            }
        }
    }
    return nullptr;
}

void addExportPropertyRow(QFormLayout *form,
                          QWidget *parent,
                          const QString &projectRoot,
                          const std::function<QDoubleSpinBox *(double, double)> &makeSpinBox,
                          const kaira::runtime::ScriptExportDescriptor &desc,
                          const kaira::shared::OverrideValue &effectiveValue,
                          bool isOverridden,
                          const std::function<void(const kaira::shared::OverrideValue &)> &onChanged,
                          const std::function<void()> &onReset)
{
    auto *labelWidget = new QLabel(formatExportLabel(desc), parent);
    if (isOverridden) {
        QFont boldFont = labelWidget->font();
        boldFont.setBold(true);
        labelWidget->setFont(boldFont);
    }

    auto *rowWidget = new QWidget(parent);
    auto *rowLayout = new QHBoxLayout(rowWidget);
    rowLayout->setContentsMargins(0, 0, 0, 0);

    switch (desc.type) {
    case kaira::runtime::ScriptPropertyType::Bool: {
        auto *check = new QCheckBox(rowWidget);
        const auto *b = std::get_if<bool>(&effectiveValue);
        check->setChecked(b ? *b : false);
        QObject::connect(check, &QCheckBox::toggled, parent, [onChanged](bool checked) {
            onChanged(checked);
        });
        rowLayout->addWidget(check);
        rowLayout->addStretch();
        break;
    }
    case kaira::runtime::ScriptPropertyType::Int: {
        auto *spin = new QSpinBox(rowWidget);
        spin->setRange(desc.hasMin ? static_cast<int>(desc.minValue) : -1000000, desc.hasMax ? static_cast<int>(desc.maxValue) : 1000000);
        if (desc.hasStep) {
            spin->setSingleStep(std::max(1, static_cast<int>(desc.step)));
        }
        const auto *i = std::get_if<int>(&effectiveValue);
        spin->setValue(i ? *i : 0);
        InspectorWidget::makeCompactSpinBox(spin);
        QObject::connect(spin, &QAbstractSpinBox::editingFinished, parent, [onChanged, spin]() {
            onChanged(spin->value());
        });
        rowLayout->addWidget(spin, 1);
        break;
    }
    case kaira::runtime::ScriptPropertyType::Float: {
        auto *spin = makeSpinBox(0.0, desc.hasStep ? desc.step : 0.1);
        spin->setRange(desc.hasMin ? desc.minValue : -1000000.0, desc.hasMax ? desc.maxValue : 1000000.0);
        const auto *f = std::get_if<float>(&effectiveValue);
        spin->setValue(f ? static_cast<double>(*f) : 0.0);
        QObject::connect(spin, &QAbstractSpinBox::editingFinished, parent, [onChanged, spin]() {
            onChanged(static_cast<float>(spin->value()));
        });
        rowLayout->addWidget(spin, 1);
        break;
    }
    case kaira::runtime::ScriptPropertyType::Vec2: {
        const auto *v = std::get_if<kaira::shared::Vec2>(&effectiveValue);
        const kaira::shared::Vec2 current = v ? *v : kaira::shared::Vec2{0.0f, 0.0f};
        auto *xSpin = makeSpinBox(current.x, desc.hasStep ? desc.step : 0.1);
        auto *ySpin = makeSpinBox(current.y, desc.hasStep ? desc.step : 0.1);
        auto emitVec2 = [onChanged, xSpin, ySpin]() {
            onChanged(kaira::shared::Vec2{static_cast<float>(xSpin->value()), static_cast<float>(ySpin->value())});
        };
        QObject::connect(xSpin, &QAbstractSpinBox::editingFinished, parent, emitVec2);
        QObject::connect(ySpin, &QAbstractSpinBox::editingFinished, parent, emitVec2);
        rowLayout->addWidget(xSpin, 1);
        rowLayout->addWidget(ySpin, 1);
        break;
    }
    case kaira::runtime::ScriptPropertyType::Vec4: {
        const auto *v = std::get_if<kaira::shared::Vec4>(&effectiveValue);
        const kaira::shared::Vec4 current = v ? *v : kaira::shared::Vec4{0.0f, 0.0f, 0.0f, 1.0f};
        auto *vec4Widget = new QWidget(rowWidget);
        auto *vec4Layout = new QVBoxLayout(vec4Widget);
        vec4Layout->setContentsMargins(0, 0, 0, 0);
        vec4Layout->setSpacing(2);
        auto *xSpin = makeSpinBox(current.x, desc.hasStep ? desc.step : 0.1);
        auto *ySpin = makeSpinBox(current.y, desc.hasStep ? desc.step : 0.1);
        auto *zSpin = makeSpinBox(current.z, desc.hasStep ? desc.step : 0.1);
        auto *wSpin = makeSpinBox(current.w, desc.hasStep ? desc.step : 0.1);
        auto emitVec4 = [onChanged, xSpin, ySpin, zSpin, wSpin]() {
            onChanged(kaira::shared::Vec4{
                static_cast<float>(xSpin->value()),
                static_cast<float>(ySpin->value()),
                static_cast<float>(zSpin->value()),
                static_cast<float>(wSpin->value()),
            });
        };
        const std::array<std::pair<QString, QDoubleSpinBox *>, 4> vec4Fields{{
            {i18n("X"), xSpin},
            {i18n("Y"), ySpin},
            {i18n("Z"), zSpin},
            {i18n("W"), wSpin},
        }};
        for (const auto &[label, spin] : vec4Fields) {
            QObject::connect(spin, &QAbstractSpinBox::editingFinished, parent, emitVec4);
            vec4Layout->addWidget(InspectorWidget::makeLabeledRow(label, spin, vec4Widget));
        }
        rowLayout->addWidget(vec4Widget, 1);
        break;
    }
    case kaira::runtime::ScriptPropertyType::Color: {
        const auto *v = std::get_if<kaira::shared::Vec4>(&effectiveValue);
        const kaira::shared::Vec4 current = v ? *v : kaira::shared::Vec4{1.0f, 1.0f, 1.0f, 1.0f};
        QColor initialColor;
        initialColor.setRgbF(std::clamp(current.x, 0.0f, 1.0f),
                             std::clamp(current.y, 0.0f, 1.0f),
                             std::clamp(current.z, 0.0f, 1.0f),
                             std::clamp(current.w, 0.0f, 1.0f));
        auto *colorButton = new KColorButton(initialColor, rowWidget);
        colorButton->setAlphaChannelEnabled(true);
        QObject::connect(colorButton, &KColorButton::changed, parent, [onChanged](const QColor &c) {
            onChanged(kaira::shared::Vec4{
                static_cast<float>(c.redF()),
                static_cast<float>(c.greenF()),
                static_cast<float>(c.blueF()),
                static_cast<float>(c.alphaF()),
            });
        });
        rowLayout->addWidget(colorButton, 1);
        break;
    }
    case kaira::runtime::ScriptPropertyType::String: {
        const auto *s = std::get_if<std::string>(&effectiveValue);
        const QString current = s ? QString::fromStdString(*s) : QString();
        if (!desc.enumOptions.empty()) {
            auto *combo = new QComboBox(rowWidget);
            InspectorWidget::makeCompactComboBox(combo);
            for (const auto &opt : desc.enumOptions) {
                combo->addItem(QString::fromStdString(opt));
            }
            const int idx = combo->findText(current);
            if (idx >= 0) {
                combo->setCurrentIndex(idx);
            }
            QObject::connect(combo, &QComboBox::currentTextChanged, parent, [onChanged](const QString &text) {
                onChanged(text.toStdString());
            });
            rowLayout->addWidget(combo, 1);
        } else {
            auto *edit = new QLineEdit(current, rowWidget);
            InspectorWidget::makeCompactLineEdit(edit);
            QObject::connect(edit, &QLineEdit::editingFinished, parent, [onChanged, edit]() {
                onChanged(edit->text().toStdString());
            });
            rowLayout->addWidget(edit, 1);
            if (!desc.assetHint.empty()) {
                const std::string assetHint = desc.assetHint;
                auto *browse = new QToolButton(rowWidget);
                browse->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
                browse->setToolTip(i18n("Browse asset file"));
                QObject::connect(browse, &QToolButton::clicked, parent, [parent, projectRoot, onChanged, edit, assetHint]() {
                    const QString path = QFileDialog::getOpenFileName(parent, i18n("Select Asset"), projectRoot, assetFilterForHint(assetHint));
                    if (path.isEmpty()) {
                        return;
                    }
                    QString storedPath = path;
                    if (!projectRoot.isEmpty()) {
                        const QString canonicalRoot = QFileInfo(projectRoot).canonicalFilePath();
                        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
                        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
                        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
                            KMessageBox::error(parent, i18n("Asset files must be located inside the current project folder."), i18n("Select Asset"));
                            return;
                        }
                        storedPath = relative;
                    }
                    edit->setText(storedPath);
                    onChanged(storedPath.toStdString());
                });
                rowLayout->addWidget(browse);
            }
        }
        break;
    }
    }

    if (isOverridden) {
        auto *resetButton = new QToolButton(rowWidget);
        resetButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
        resetButton->setToolTip(i18n("Reset override"));
        resetButton->setAutoRaise(true);
        QObject::connect(resetButton, &QToolButton::clicked, parent, [onReset]() {
            onReset();
        });
        rowLayout->addWidget(resetButton);
    }

    form->addRow(labelWidget, rowWidget);
}

QString
buildInstanceEntityLabel(const kaira::shared::Scene &resolvedScene, const kaira::shared::Entity &targetEntity, const kaira::shared::EntityId instanceRootId)
{
    QStringList parts;
    kaira::shared::EntityId currentId = targetEntity.id;
    std::size_t remaining = resolvedScene.entities.size();
    while (currentId != kaira::shared::kInvalidEntityId && currentId != instanceRootId && remaining > 0) {
        const auto *current = resolvedScene.findEntity(currentId);
        if (current == nullptr) {
            break;
        }
        parts.prepend(QString::fromStdString(current->name));
        currentId = current->parent;
        --remaining;
    }
    return parts.join(QStringLiteral(" / "));
}

} // namespace

void InspectorWidget::setWatchedFiles(const QStringList &paths)
{
    if (m_scriptWatcher == nullptr) {
        return;
    }
    QStringList normalized;
    for (const QString &p : paths) {
        if (!p.isEmpty() && !normalized.contains(p)) {
            normalized.append(p);
        }
    }
    if (m_watchedPaths == normalized) {
        return;
    }
    if (!m_watchedPaths.isEmpty()) {
        m_scriptWatcher->removePaths(m_watchedPaths);
    }
    m_watchedPaths = normalized;
    for (const QString &p : m_watchedPaths) {
        if (QFileInfo::exists(p)) {
            m_scriptWatcher->addPath(p);
        }
    }
}

void InspectorWidget::setScriptPropertyOverride(const std::string &propName, const kaira::shared::OverrideValue &value)
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::ScriptComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::ScriptComponent oldVal = *existing;
    kaira::shared::ScriptComponent newVal = *existing;

    bool found = false;
    for (auto &prop : newVal.properties) {
        if (prop.name == propName) {
            if (overrideValuesEqual(prop.value, value)) {
                return;
            }
            prop.value = value;
            found = true;
            break;
        }
    }
    if (!found) {
        newVal.properties.push_back(kaira::shared::ScriptProperty{propName, value});
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::ScriptComponent>(m_scene,
                                                                                  m_entityId,
                                                                                  oldVal,
                                                                                  newVal,
                                                                                  i18n("Edit Script Property"),
                                                                                  [this](kaira::shared::EntityId targetId) {
                                                                                      refreshEntity(targetId);
                                                                                  }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::resetScriptPropertyOverride(const std::string &propName)
{
    if (m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::ScriptComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::ScriptComponent oldVal = *existing;
    kaira::shared::ScriptComponent newVal = *existing;
    const auto erased = std::erase_if(newVal.properties, [&propName](const kaira::shared::ScriptProperty &prop) {
        return prop.name == propName;
    });
    if (erased == 0) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::ScriptComponent>(m_scene,
                                                                                  m_entityId,
                                                                                  oldVal,
                                                                                  newVal,
                                                                                  i18n("Reset Script Property"),
                                                                                  [this](kaira::shared::EntityId targetId) {
                                                                                      refreshEntity(targetId);
                                                                                  }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::setSceneInstanceOverride(const std::vector<std::uint64_t> &targetPath,
                                               const std::string &propertyKey,
                                               const kaira::shared::OverrideValue &value)
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::SceneInstanceComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::SceneInstanceComponent oldVal = *existing;
    kaira::shared::SceneInstanceComponent newVal = *existing;

    bool foundEntity = false;
    for (auto &entityOverride : newVal.overrides) {
        if (entityOverride.targetPath != targetPath) {
            continue;
        }
        foundEntity = true;
        for (auto &prop : entityOverride.properties) {
            if (prop.property == propertyKey) {
                if (overrideValuesEqual(prop.value, value)) {
                    return;
                }
                prop.value = value;
                goto doneUpdating;
            }
        }
        entityOverride.properties.push_back(kaira::shared::PropertyOverride{propertyKey, value});
        break;
    }
    if (!foundEntity) {
        kaira::shared::EntityOverride newOv;
        newOv.targetPath = targetPath;
        newOv.properties.push_back(kaira::shared::PropertyOverride{propertyKey, value});
        newVal.overrides.push_back(std::move(newOv));
    }

doneUpdating:
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         oldVal,
                                                                                         newVal,
                                                                                         i18n("Override Script Property"),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             refreshEntity(targetId);
                                                                                         }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::revertSceneInstanceOverrideByKey(const std::vector<std::uint64_t> &targetPath, const std::string &propertyKey)
{
    if (m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::SceneInstanceComponent>();
    if (existing == nullptr) {
        return;
    }

    for (std::size_t i = 0; i < existing->overrides.size(); ++i) {
        if (existing->overrides[i].targetPath != targetPath) {
            continue;
        }
        const auto &props = existing->overrides[i].properties;
        for (std::size_t j = 0; j < props.size(); ++j) {
            if (props[j].property == propertyKey) {
                revertSceneInstanceOverride(i, j);
                return;
            }
        }
    }
}

void InspectorWidget::updateSceneInstanceScriptOverrides(const kaira::shared::SceneInstanceComponent &sceneInstance, QStringList &outWatchPaths)
{
    auto *containerLayout = qobject_cast<QVBoxLayout *>(m_sceneInstanceScriptOverridesContainer->layout());
    clearLayoutItems(containerLayout);
    m_sceneInstanceScriptWarning->setVisible(false);

    if (sceneInstance.scenePath.empty()) {
        m_sceneInstanceScriptOverridesContainer->setVisible(false);
        return;
    }

    outWatchPaths.append(resolveProjectPath(m_projectRoot, sceneInstance.scenePath));

    // resolve a temporary wrapper with outer overrides stripped so reset falls back to the sub-scene value
    kaira::shared::Scene tempRoot;
    tempRoot.name = "BasePreview";
    auto &tempInstanceEntity = tempRoot.createEntity("Instance");
    kaira::shared::SceneInstanceComponent strippedInstance;
    strippedInstance.scenePath = sceneInstance.scenePath;
    tempInstanceEntity.setComponent(strippedInstance);
    const kaira::shared::EntityId tempRootId = tempInstanceEntity.id;

    kaira::shared::SceneLoadCallback loader = [this, &outWatchPaths](const std::string &path, kaira::shared::Scene &outScene) {
        const QString fullPath = resolveProjectPath(m_projectRoot, path);
        outWatchPaths.append(fullPath);
        return kaira::shared::loadScene(fullPath.toStdString(), outScene);
    };

    const auto resolveResult = kaira::shared::resolveScene(tempRoot, loader);
    if (!resolveResult.ok) {
        m_sceneInstanceScriptOverridesContainer->setVisible(false);
        m_sceneInstanceScriptWarning->setVisible(true);
        m_sceneInstanceScriptWarningLabel->setText(i18n("Failed to resolve instanced scene: %1", QString::fromStdString(resolveResult.error)));
        return;
    }

    auto makeSpinBox = [this](double val, double step) {
        return createSpinBox(val, step);
    };
    bool anySection = false;
    QStringList warnings;

    for (const auto &resolvedEntity : resolveResult.resolved.scene.entities) {
        const auto provIt = resolveResult.resolved.provenance.find(resolvedEntity.id);
        if (provIt == resolveResult.resolved.provenance.end()) {
            continue;
        }
        const auto *script = resolvedEntity.getComponent<kaira::shared::ScriptComponent>();
        if (script == nullptr || script->scriptPath.empty()) {
            continue;
        }

        const QString scriptFullPath = resolveProjectPath(m_projectRoot, script->scriptPath);
        outWatchPaths.append(scriptFullPath);

        const kaira::runtime::ScriptExportsResult extracted = kaira::runtime::extractScriptExportsFromFile(scriptFullPath.toStdString());
        if (!extracted.ok) {
            warnings.append(i18n("%1: %2", QString::fromStdString(script->scriptPath), QString::fromStdString(extracted.error)));
            continue;
        }
        if (extracted.exports.empty()) {
            continue;
        }

        if (!anySection) {
            auto *sectionTitle = new QLabel(i18n("Script Overrides"), m_sceneInstanceScriptOverridesContainer);
            QFont titleFont = sectionTitle->font();
            titleFont.setBold(true);
            sectionTitle->setFont(titleFont);
            containerLayout->addWidget(sectionTitle);
            anySection = true;
        }

        const QString entityLabel = buildInstanceEntityLabel(resolveResult.resolved.scene, resolvedEntity, tempRootId);
        auto *entityHeader =
            new QLabel(QStringLiteral("%1 (%2)").arg(entityLabel, QString::fromStdString(script->scriptPath)), m_sceneInstanceScriptOverridesContainer);
        entityHeader->setEnabled(false);
        entityHeader->setWordWrap(true);
        containerLayout->addWidget(entityHeader);

        auto *form = new QFormLayout();
        form->setContentsMargins(6, 0, 0, 0);
        configureCompactForm(form);
        containerLayout->addLayout(form);

        const std::vector<std::uint64_t> targetPath = provIt->second.localPath;
        for (const auto &desc : extracted.exports) {
            const std::string propertyKey = "script." + desc.name;
            const auto *subSceneProp = findScriptOverride(*script, desc.name);
            const kaira::shared::OverrideValue baseValue = subSceneProp ? subSceneProp->value : desc.defaultValue;
            const auto *outerOverride = findInstanceOverride(sceneInstance, targetPath, propertyKey);
            const bool isOverridden = outerOverride != nullptr;
            const kaira::shared::OverrideValue effectiveValue = isOverridden ? *outerOverride : baseValue;

            addExportPropertyRow(
                form,
                m_sceneInstanceScriptOverridesContainer,
                m_projectRoot,
                makeSpinBox,
                desc,
                effectiveValue,
                isOverridden,
                [this, targetPath, propertyKey](const kaira::shared::OverrideValue &val) {
                    setSceneInstanceOverride(targetPath, propertyKey, val);
                },
                [this, targetPath, propertyKey]() {
                    revertSceneInstanceOverrideByKey(targetPath, propertyKey);
                });
        }
    }

    if (!warnings.isEmpty()) {
        m_sceneInstanceScriptWarning->setVisible(true);
        m_sceneInstanceScriptWarningLabel->setText(i18n("Failed to read script exports:\n%1", warnings.join(QLatin1Char('\n'))));
    }
    m_sceneInstanceScriptOverridesContainer->setVisible(anySection);
}

void InspectorWidget::updateScriptPropertiesSection(const kaira::shared::ScriptComponent *script)
{
    clearLayoutItems(m_scriptPropsForm);
    clearLayoutItems(m_scriptPropsUnusedContainer->layout());

    if (script == nullptr || script->scriptPath.empty()) {
        m_scriptPropsGroup->setVisible(false);
        return;
    }

    const QString resolvedPath = resolveProjectPath(m_projectRoot, script->scriptPath);
    const kaira::runtime::ScriptExportsResult extracted = kaira::runtime::extractScriptExportsFromFile(resolvedPath.toStdString());

    const bool hasExports = !extracted.exports.empty();
    const bool hasOverrides = !script->properties.empty();
    const bool hasError = !extracted.ok;

    if (!hasExports && !hasOverrides && !hasError) {
        m_scriptPropsGroup->setVisible(false);
        return;
    }

    m_scriptPropsGroup->setVisible(true);
    m_scriptPropsWarning->setVisible(hasError);
    if (hasError) {
        m_scriptPropsWarningLabel->setText(i18n("Failed to read script exports: %1", QString::fromStdString(extracted.error)));
    }

    auto makeSpinBox = [this](double val, double step) {
        return createSpinBox(val, step);
    };
    std::unordered_set<std::string> knownNames;
    knownNames.reserve(extracted.exports.size());

    for (const auto &desc : extracted.exports) {
        knownNames.insert(desc.name);
        const auto *overrideProp = findScriptOverride(*script, desc.name);
        const bool isOverridden = overrideProp != nullptr;
        const kaira::shared::OverrideValue effectiveValue = isOverridden ? overrideProp->value : desc.defaultValue;
        const std::string propName = desc.name;

        addExportPropertyRow(
            m_scriptPropsForm,
            m_scriptPropsGroup,
            m_projectRoot,
            makeSpinBox,
            desc,
            effectiveValue,
            isOverridden,
            [this, propName](const kaira::shared::OverrideValue &val) {
                setScriptPropertyOverride(propName, val);
            },
            [this, propName]() {
                resetScriptPropertyOverride(propName);
            });
    }

    auto *unusedLayout = qobject_cast<QVBoxLayout *>(m_scriptPropsUnusedContainer->layout());
    bool anyUnused = false;
    for (const auto &prop : script->properties) {
        if (knownNames.contains(prop.name)) {
            continue;
        }
        if (!anyUnused) {
            auto *header = new QLabel(i18n("Unused overrides"), m_scriptPropsUnusedContainer);
            header->setEnabled(false);
            unusedLayout->addWidget(header);
            anyUnused = true;
        }
        auto *row = new QWidget(m_scriptPropsUnusedContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *label = new QLabel(QStringLiteral("%1 = %2").arg(QString::fromStdString(prop.name), formatOverrideSummary(prop.value)), row);
        label->setEnabled(false);
        auto *removeButton = new QToolButton(row);
        removeButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        removeButton->setToolTip(i18n("Remove unused override"));
        removeButton->setAutoRaise(true);
        const std::string unusedName = prop.name;
        connect(removeButton, &QToolButton::clicked, this, [this, unusedName]() {
            resetScriptPropertyOverride(unusedName);
        });
        rowLayout->addWidget(label, 1);
        rowLayout->addWidget(removeButton);
        unusedLayout->addWidget(row);
    }
    m_scriptPropsUnusedContainer->setVisible(anyUnused);
}
