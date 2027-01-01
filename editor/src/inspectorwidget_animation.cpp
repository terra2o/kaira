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

void InspectorWidget::stopPreviewTimer()
{
    m_animPreviewPlaying = false;
    if (m_animPreviewTimer != nullptr) {
        m_animPreviewTimer->stop();
    }
    if (m_animPreviewPlayButton != nullptr) {
        m_animPreviewPlayButton->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
        m_animPreviewPlayButton->setToolTip(i18n("Play"));
    }
}

void InspectorWidget::applyAnimatedSpriteValue(const kaira::shared::AnimatedSprite2DComponent &oldVal,
                                               const kaira::shared::AnimatedSprite2DComponent &newVal,
                                               const QString &undoLabel)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::AnimatedSprite2DComponent>(m_scene,
                                                                                            m_entityId,
                                                                                            oldVal,
                                                                                            newVal,
                                                                                            undoLabel,
                                                                                            [this](kaira::shared::EntityId targetId) {
                                                                                                refreshEntity(targetId);
                                                                                            }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::syncPreviewClipSelector(const kaira::shared::AnimatedSprite2DComponent &anim)
{
    const QString prevDefault = QString::fromStdString(anim.defaultClip);
    const QString prevPreview = m_animPreviewClip->currentData().toString();

    m_animDefaultClip->clear();
    m_animDefaultClip->addItem(i18n("(None)"), QString());
    m_animPreviewClip->clear();

    for (const auto &clip : anim.clips) {
        const QString qname = QString::fromStdString(clip.name);
        m_animDefaultClip->addItem(qname, qname);
        m_animPreviewClip->addItem(qname, qname);
    }

    const int defaultIdx = m_animDefaultClip->findData(prevDefault);
    m_animDefaultClip->setCurrentIndex(defaultIdx >= 0 ? defaultIdx : 0);

    int previewIdx = m_animPreviewClip->findData(prevPreview);
    if (previewIdx < 0 && !prevDefault.isEmpty()) {
        previewIdx = m_animPreviewClip->findData(prevDefault);
    }
    if (previewIdx < 0 && m_animPreviewClip->count() > 0) {
        previewIdx = 0;
    }
    if (previewIdx >= 0) {
        m_animPreviewClip->setCurrentIndex(previewIdx);
    }
    m_animPreviewClip->setEnabled(m_animPreviewClip->count() > 0);
    m_animPreviewPlayButton->setEnabled(m_animPreviewClip->count() > 0);
    m_animPreviewStopButton->setEnabled(m_animPreviewClip->count() > 0);
}

void InspectorWidget::rebuildAnimationClipsList(const kaira::shared::AnimatedSprite2DComponent &anim)
{
    auto *layout = qobject_cast<QVBoxLayout *>(m_animClipsContainer->layout());
    if (layout == nullptr) {
        return;
    }
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    if (anim.clips.empty()) {
        auto *empty = new QLabel(i18n("No clips defined."), m_animClipsContainer);
        empty->setEnabled(false);
        layout->addWidget(empty);
        return;
    }

    const int maxFrame = std::max(0, std::max(1, anim.columns) * std::max(1, anim.rows) - 1);
    for (std::size_t i = 0; i < anim.clips.size(); ++i) {
        const auto &clip = anim.clips[i];
        auto *rowFrame = new QFrame(m_animClipsContainer);
        rowFrame->setFrameShape(QFrame::StyledPanel);
        auto *rowLayout = new QVBoxLayout(rowFrame);
        rowLayout->setContentsMargins(6, 4, 6, 4);
        rowLayout->setSpacing(4);

        auto *topLine = new QHBoxLayout();
        auto *nameEdit = new QLineEdit(QString::fromStdString(clip.name), rowFrame);
        makeCompactLineEdit(nameEdit);
        nameEdit->setPlaceholderText(i18n("Clip name"));
        topLine->addWidget(nameEdit, 1);

        auto *loopCheck = new QCheckBox(i18n("Loop"), rowFrame);
        loopCheck->setChecked(clip.loop);
        topLine->addWidget(loopCheck);

        auto *removeBtn = new QToolButton(rowFrame);
        removeBtn->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
        removeBtn->setToolTip(i18n("Remove clip"));
        topLine->addWidget(removeBtn);
        rowLayout->addLayout(topLine);

        auto *paramsLine = new QHBoxLayout();
        auto *startSpin = new QSpinBox(rowFrame);
        startSpin->setRange(0, maxFrame);
        startSpin->setPrefix(i18n("S:"));
        startSpin->setToolTip(i18n("Start frame"));
        startSpin->setValue(std::clamp(clip.startFrame, 0, maxFrame));
        makeCompactSpinBox(startSpin, 44);
        paramsLine->addWidget(startSpin);

        auto *endSpin = new QSpinBox(rowFrame);
        endSpin->setRange(0, maxFrame);
        endSpin->setPrefix(i18n("E:"));
        endSpin->setToolTip(i18n("End frame"));
        endSpin->setValue(std::clamp(clip.endFrame, 0, maxFrame));
        makeCompactSpinBox(endSpin, 44);
        paramsLine->addWidget(endSpin);

        auto *fpsSpin = new QDoubleSpinBox(rowFrame);
        fpsSpin->setRange(0.1, 240.0);
        fpsSpin->setSingleStep(1.0);
        fpsSpin->setDecimals(1);
        fpsSpin->setSuffix(i18n(" fps"));
        fpsSpin->setToolTip(i18n("Frames per second"));
        fpsSpin->setValue(clip.fps);
        makeCompactSpinBox(fpsSpin, 52);
        paramsLine->addWidget(fpsSpin);
        rowLayout->addLayout(paramsLine);

        auto commitClip = [this, i, nameEdit, startSpin, endSpin, fpsSpin, loopCheck]() {
            if (m_updating || m_scene == nullptr) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            const auto *existing = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
            if (existing == nullptr || i >= existing->clips.size()) {
                return;
            }
            const kaira::shared::AnimatedSprite2DComponent oldVal = *existing;
            kaira::shared::AnimatedSprite2DComponent newVal = *existing;
            const std::string trimmedName = nameEdit->text().trimmed().toStdString();
            if (!trimmedName.empty()) {
                if (newVal.defaultClip == newVal.clips[i].name) {
                    newVal.defaultClip = trimmedName;
                }
                newVal.clips[i].name = trimmedName;
            }
            const int startFrame = startSpin->value();
            const int endFrame = std::max(startFrame, endSpin->value());
            newVal.clips[i].startFrame = startFrame;
            newVal.clips[i].endFrame = endFrame;
            newVal.clips[i].fps = static_cast<float>(fpsSpin->value());
            newVal.clips[i].loop = loopCheck->isChecked();
            applyAnimatedSpriteValue(oldVal, newVal, i18n("Edit Animation Clip"));
        };

        connect(nameEdit, &QLineEdit::editingFinished, this, commitClip);
        connect(startSpin, qOverload<int>(&QSpinBox::valueChanged), this, commitClip);
        connect(endSpin, qOverload<int>(&QSpinBox::valueChanged), this, commitClip);
        connect(fpsSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, commitClip);
        connect(loopCheck, &QCheckBox::toggled, this, commitClip);
        connect(removeBtn, &QToolButton::clicked, this, [this, i]() {
            removeAnimationClipAt(i);
        });

        layout->addWidget(rowFrame);
    }
}

void InspectorWidget::updateAnimatedSpriteSection(const kaira::shared::Entity *entity)
{
    const auto *anim = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    m_animSpriteGroup->setVisible(anim != nullptr);
    if (anim == nullptr) {
        stopPreviewTimer();
        return;
    }

    const bool hasSprite = (entity->getComponent<kaira::shared::SpriteComponent>() != nullptr);
    m_animNoSpriteWarning->setVisible(!hasSprite);

    m_animColumns->setValue(std::max(1, anim->columns));
    m_animRows->setValue(std::max(1, anim->rows));
    m_animAutoplay->setChecked(anim->autoplay);
    syncPreviewClipSelector(*anim);
    rebuildAnimationClipsList(*anim);
    updatePreviewFrame();
}

void InspectorWidget::updateAnimationPlayerSection(const kaira::shared::Entity *entity)
{
    const auto *player = entity ? entity->getComponent<kaira::shared::AnimationPlayerComponent>() : nullptr;
    m_animPlayerGroup->setVisible(player != nullptr);
    if (player == nullptr) {
        return;
    }

    m_animPlayerAutoplay->setChecked(player->autoplay);
    m_animPlayerClipCount->setText(QString::number(player->clips.size()));
    m_animPlayerDefaultClip->clear();
    m_animPlayerDefaultClip->addItem(i18n("None"), QString());
    int selectedIdx = 0;
    for (std::size_t i = 0; i < player->clips.size(); ++i) {
        const QString name = QString::fromStdString(player->clips[i].name);
        m_animPlayerDefaultClip->addItem(name, name);
        if (player->clips[i].name == player->defaultClip) {
            selectedIdx = static_cast<int>(i) + 1;
        }
    }
    m_animPlayerDefaultClip->setCurrentIndex(selectedIdx);
}

void InspectorWidget::onAnimationPlayerEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::AnimationPlayerComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::AnimationPlayerComponent oldVal = *existing;
    kaira::shared::AnimationPlayerComponent newVal = *existing;
    newVal.autoplay = m_animPlayerAutoplay->isChecked();
    newVal.defaultClip = m_animPlayerDefaultClip->currentData().toString().toStdString();
    if (newVal.autoplay == oldVal.autoplay && newVal.defaultClip == oldVal.defaultClip) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::AnimationPlayerComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           newVal,
                                                                                           i18n("Edit Animation Player"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                               Q_EMIT sceneModified();
                                                                                           }));
        return;
    }

    entity->setComponent(newVal);
    Q_EMIT sceneModified();
}

void InspectorWidget::onAnimatedSpriteEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existing = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::AnimatedSprite2DComponent oldVal = *existing;
    kaira::shared::AnimatedSprite2DComponent newVal = *existing;
    newVal.columns = std::max(1, m_animColumns->value());
    newVal.rows = std::max(1, m_animRows->value());
    newVal.autoplay = m_animAutoplay->isChecked();
    newVal.defaultClip = m_animDefaultClip->currentData().toString().toStdString();
    applyAnimatedSpriteValue(oldVal, newVal, i18n("Edit Animated Sprite 2D"));
}

void InspectorWidget::onAddAnimationClip()
{
    if (m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existing = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::AnimatedSprite2DComponent oldVal = *existing;
    kaira::shared::AnimatedSprite2DComponent newVal = *existing;

    int suffix = 1;
    std::string clipName = "clip_" + std::to_string(suffix);
    auto nameExists = [&newVal](const std::string &candidate) {
        return std::any_of(newVal.clips.begin(), newVal.clips.end(), [&candidate](const auto &c) {
            return c.name == candidate;
        });
    };
    while (nameExists(clipName)) {
        ++suffix;
        clipName = "clip_" + std::to_string(suffix);
    }

    const int maxFrame = std::max(0, std::max(1, newVal.columns) * std::max(1, newVal.rows) - 1);
    newVal.clips.push_back(kaira::shared::SpriteAnimationClip{clipName, 0, maxFrame, 12.0f, true});
    if (newVal.defaultClip.empty()) {
        newVal.defaultClip = clipName;
    }
    applyAnimatedSpriteValue(oldVal, newVal, i18n("Add Animation Clip"));
}

void InspectorWidget::removeAnimationClipAt(std::size_t index)
{
    if (m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existing = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    if (existing == nullptr || index >= existing->clips.size()) {
        return;
    }

    const kaira::shared::AnimatedSprite2DComponent oldVal = *existing;
    kaira::shared::AnimatedSprite2DComponent newVal = *existing;
    const std::string removedName = newVal.clips[index].name;
    newVal.clips.erase(newVal.clips.begin() + static_cast<std::ptrdiff_t>(index));
    if (newVal.defaultClip == removedName) {
        newVal.defaultClip = newVal.clips.empty() ? std::string{} : newVal.clips.front().name;
    }
    stopPreviewTimer();
    applyAnimatedSpriteValue(oldVal, newVal, i18n("Remove Animation Clip"));
}

void InspectorWidget::onPreviewPlayPause()
{
    if (m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    const auto *entity = m_scene->findEntity(m_entityId);
    const auto *anim = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    if (anim == nullptr || anim->clips.empty()) {
        return;
    }

    if (m_animPreviewPlaying) {
        stopPreviewTimer();
        return;
    }

    const QString selectedName = m_animPreviewClip->currentData().toString();
    const kaira::shared::SpriteAnimationClip *activeClip = nullptr;
    for (const auto &clip : anim->clips) {
        if (QString::fromStdString(clip.name) == selectedName) {
            activeClip = &clip;
            break;
        }
    }
    if (activeClip == nullptr) {
        activeClip = &anim->clips.front();
    }

    const int start = std::max(0, activeClip->startFrame);
    const int end = std::max(start, activeClip->endFrame);
    if (m_animPreviewFrame < start || m_animPreviewFrame > end || (!activeClip->loop && m_animPreviewFrame == end)) {
        m_animPreviewFrame = start;
    }

    m_animPreviewPlaying = true;
    m_animPreviewPlayButton->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
    m_animPreviewPlayButton->setToolTip(i18n("Pause"));
    const int intervalMs = activeClip->fps > 0.0f ? std::max(16, static_cast<int>(std::lround(1000.0 / static_cast<double>(activeClip->fps)))) : 100;
    m_animPreviewTimer->start(intervalMs);
    updatePreviewFrame();
}

void InspectorWidget::onPreviewStop()
{
    stopPreviewTimer();
    if (m_scene == nullptr) {
        return;
    }
    const auto *entity = m_scene->findEntity(m_entityId);
    const auto *anim = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    if (anim != nullptr) {
        const QString selectedName = m_animPreviewClip->currentData().toString();
        for (const auto &clip : anim->clips) {
            if (QString::fromStdString(clip.name) == selectedName) {
                m_animPreviewFrame = clip.startFrame;
                break;
            }
        }
    }
    updatePreviewFrame();
}

void InspectorWidget::onPreviewTick()
{
    if (!m_animPreviewPlaying || m_scene == nullptr || m_mode != Mode::Entity) {
        stopPreviewTimer();
        return;
    }
    const auto *entity = m_scene->findEntity(m_entityId);
    const auto *anim = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    if (anim == nullptr || anim->clips.empty()) {
        stopPreviewTimer();
        return;
    }

    const QString selectedName = m_animPreviewClip->currentData().toString();
    const kaira::shared::SpriteAnimationClip *activeClip = nullptr;
    for (const auto &clip : anim->clips) {
        if (QString::fromStdString(clip.name) == selectedName) {
            activeClip = &clip;
            break;
        }
    }
    if (activeClip == nullptr) {
        stopPreviewTimer();
        return;
    }

    const int start = std::max(0, activeClip->startFrame);
    const int end = std::max(start, activeClip->endFrame);
    if (m_animPreviewFrame < end) {
        ++m_animPreviewFrame;
    } else if (activeClip->loop) {
        m_animPreviewFrame = start;
    } else {
        stopPreviewTimer();
    }
    updatePreviewFrame();
}

void InspectorWidget::updatePreviewFrame()
{
    if (m_scene == nullptr || m_mode != Mode::Entity) {
        m_animPreviewLabel->clear();
        m_animPreviewLabel->setText(i18n("No texture"));
        m_animPreviewFrameLabel->setText(i18n("Frame 0 / 0"));
        return;
    }
    const auto *entity = m_scene->findEntity(m_entityId);
    const auto *anim = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
    const auto *sprite = entity ? entity->getComponent<kaira::shared::SpriteComponent>() : nullptr;
    if (anim == nullptr) {
        return;
    }

    const int cols = std::max(1, anim->columns);
    const int rows = std::max(1, anim->rows);
    const int totalFrames = cols * rows;
    const int clampedFrame = std::clamp(m_animPreviewFrame, 0, totalFrames - 1);
    m_animPreviewFrame = clampedFrame;
    m_animPreviewFrameLabel->setText(i18n("Frame %1 / %2", clampedFrame, totalFrames - 1));

    if (sprite == nullptr || sprite->texturePath.empty()) {
        m_animPreviewLabel->setPixmap(QPixmap());
        m_animPreviewLabel->setText(i18n("No texture"));
        return;
    }

    QString fullPath = QString::fromStdString(sprite->texturePath);
    if (!m_projectRoot.isEmpty() && QFileInfo(fullPath).isRelative()) {
        fullPath = QDir(m_projectRoot).filePath(fullPath);
    }

    QPixmap sheet(fullPath);
    if (sheet.isNull()) {
        m_animPreviewLabel->setPixmap(QPixmap());
        m_animPreviewLabel->setText(i18n("Missing texture"));
        return;
    }

    if (sprite->useAtlas && sprite->atlasRegion.width > 0.0f && sprite->atlasRegion.height > 0.0f) {
        const int rx = std::clamp(static_cast<int>(std::lround(sprite->atlasRegion.x)), 0, std::max(0, sheet.width() - 1));
        const int ry = std::clamp(static_cast<int>(std::lround(sprite->atlasRegion.y)), 0, std::max(0, sheet.height() - 1));
        const int rw = std::clamp(static_cast<int>(std::lround(sprite->atlasRegion.width)), 1, std::max(1, sheet.width() - rx));
        const int rh = std::clamp(static_cast<int>(std::lround(sprite->atlasRegion.height)), 1, std::max(1, sheet.height() - ry));
        sheet = sheet.copy(rx, ry, rw, rh);
    }

    const int cellW = std::max(1, sheet.width() / cols);
    const int cellH = std::max(1, sheet.height() / rows);
    const int col = clampedFrame % cols;
    const int row = clampedFrame / cols;
    QPixmap frame = sheet.copy(col * cellW, row * cellH, cellW, cellH);

    if (sprite->flipX || sprite->flipY) {
        frame = frame.transformed(QTransform().scale(sprite->flipX ? -1.0 : 1.0, sprite->flipY ? -1.0 : 1.0));
    }
    const QSize targetSize(96, 96);
    m_animPreviewLabel->setText(QString());
    m_animPreviewLabel->setPixmap(frame.scaled(targetSize, Qt::KeepAspectRatio, Qt::FastTransformation));
}
