// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/scene.hpp>

#include <QWidget>

#include <optional>
#include <string>

class KColorButton;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QSplitter;
class QTimer;
class QToolButton;
class QUndoStack;

class AnimationTimelineWidget : public QWidget
{
    Q_OBJECT

public:
    explicit AnimationTimelineWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent = nullptr);

    void setScene(kaira::shared::Scene *scene);
    void setUndoStack(QUndoStack *undoStack);
    void setEntity(kaira::shared::EntityId id);
    void refreshEntity(kaira::shared::EntityId id);
    void focusClip(const QString &clipName);
    void stopPreview();

Q_SIGNALS:
    void sceneModified();
    void previewChanged(kaira::shared::EntityId ownerEntityId, const QString &clipName, double time);
    void previewCleared();

private Q_SLOTS:
    void onClipSelected(int index);
    void onAddClip();
    void onRenameClip();
    void onDeleteClip();
    void onClipMetadataEdited();
    void onAddTrackPreset(const QString &propertyPath);
    void onAddScriptTrack();
    void onPlayPause();
    void onStop();
    void onPreviewTick();
    void onPlayheadSpinChanged(double value);
    void onKeyTimeEdited();
    void onKeyValueEdited();

private:
    struct SelectedKeyframe {
        std::size_t trackIndex = 0;
        std::size_t keyIndex = 0;
    };

    const kaira::shared::AnimationPlayerComponent *currentPlayer() const;
    kaira::shared::PropertyAnimationClip *mutableCurrentClip(kaira::shared::AnimationPlayerComponent &player) const;
    const kaira::shared::PropertyAnimationClip *currentClip() const;
    void
    applyPlayerEdit(const kaira::shared::AnimationPlayerComponent &oldVal, const kaira::shared::AnimationPlayerComponent &newVal, const QString &undoLabel);
    void rebuildUi();
    void rebuildClipSelector(const kaira::shared::AnimationPlayerComponent &player);
    void rebuildTrackList(const kaira::shared::PropertyAnimationClip &clip);
    void rebuildKeyframeInspector();
    void updatePlaybackControls();
    void emitPreviewState();
    void clampSelection(const kaira::shared::AnimationPlayerComponent &player);
    void insertKeyframeAt(std::size_t trackIndex, float time);
    void removeKeyframeAt(std::size_t trackIndex, std::size_t keyIndex);
    void removeTrackAt(std::size_t trackIndex);
    void toggleTrackInterpolation(std::size_t trackIndex);
    void changeTrackTarget(std::size_t trackIndex, std::uint64_t newTargetId);
    void commitKeyframeDrag(std::size_t trackIndex, std::size_t keyIndex, float newTime);
    void showEmptyState(const QString &message);

    kaira::shared::Scene *m_scene = nullptr;
    QUndoStack *m_undoStack = nullptr;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;

    int m_selectedClipIndex = -1;
    std::optional<SelectedKeyframe> m_selectedKey;
    double m_playheadTime = 0.0;
    bool m_isPlaying = false;
    bool m_updating = false;
    QTimer *m_previewTimer = nullptr;

    QLabel *m_emptyLabel = nullptr;
    QWidget *m_contentWidget = nullptr;

    // top toolbar
    QComboBox *m_clipCombo = nullptr;
    QToolButton *m_addClipButton = nullptr;
    QToolButton *m_renameClipButton = nullptr;
    QToolButton *m_deleteClipButton = nullptr;
    QDoubleSpinBox *m_durationSpin = nullptr;
    QDoubleSpinBox *m_speedSpin = nullptr;
    QCheckBox *m_loopCheck = nullptr;
    QPushButton *m_playPauseButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QDoubleSpinBox *m_timeSpin = nullptr;
    QToolButton *m_addTrackButton = nullptr;

    // body
    QSplitter *m_splitter = nullptr;
    QWidget *m_trackListContainer = nullptr;
    QScrollArea *m_trackScroll = nullptr;
    QScrollArea *m_canvasScroll = nullptr;
    QWidget *m_canvas = nullptr;

    // inline keyframe inspector
    QWidget *m_keyInspector = nullptr;
    QLabel *m_keyLabel = nullptr;
    QDoubleSpinBox *m_keyTimeSpin = nullptr;
    QWidget *m_keyValueHost = nullptr;
    QCheckBox *m_keyBoolEdit = nullptr;
    QSpinBox *m_keyIntEdit = nullptr;
    QDoubleSpinBox *m_keyFloatEdit = nullptr;
    QWidget *m_keyVec2Host = nullptr;
    QDoubleSpinBox *m_keyVec2X = nullptr;
    QDoubleSpinBox *m_keyVec2Y = nullptr;
    KColorButton *m_keyColorEdit = nullptr;
    QLineEdit *m_keyStringEdit = nullptr;
    QToolButton *m_deleteKeyButton = nullptr;
};
