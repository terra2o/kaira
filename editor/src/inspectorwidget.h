// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "undocommands.h"

#include <kaira/shared/scene.hpp>

#include <KLocalizedString>

#include <QWidget>

#include <vector>

class KColorButton;
class QAbstractSpinBox;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFileSystemWatcher;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QSpinBox;
class QTimer;
class QToolButton;
class QUndoStack;
class QVBoxLayout;

class InspectorWidget : public QWidget
{
    Q_OBJECT

public:
    explicit InspectorWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent = nullptr);

    void setEntity(kaira::shared::EntityId id);
    void setEntities(const std::vector<kaira::shared::EntityId> &ids);
    void setUndoStack(QUndoStack *undoStack);
    void setProjectRoot(const QString &path);
    void refreshEntity(kaira::shared::EntityId id);
    void refreshEntities(const std::vector<kaira::shared::EntityId> &ids);
    void setSceneSelected();
    void refresh();

    static void makeCompactSpinBox(QAbstractSpinBox *box, int minWidth = 48);
    static void makeCompactComboBox(QComboBox *combo, int minWidth = 64);
    static void makeCompactLineEdit(QLineEdit *edit, int minWidth = 48);
    static void configureCompactForm(QFormLayout *form);
    static QWidget *makeLabeledRow(const QString &labelText, QWidget *field, QWidget *parent);

Q_SIGNALS:
    void entityRenamed(kaira::shared::EntityId id);
    void sceneRenamed();
    void sceneModified();
    void openScriptRequested(const QString &scriptPath);
    void openSceneRequested(const QString &scenePath);
    void addChildColliderRequested(kaira::shared::EntityId parentId);
    void openAnimationTimelineRequested(const QString &clipName);
    void particlePreviewChanged(kaira::shared::EntityId entityId, bool active);
    void particlePreviewRestartRequested(kaira::shared::EntityId entityId);
    void particlePreviewBurstRequested(kaira::shared::EntityId entityId);
    void particlePreviewCleared();

private Q_SLOTS:
    void onNameEdited();
    void onEntityVisibleEdited();
    void onEntityEnabledEdited();
    void onScriptEdited();
    void onBrowseScript();
    void onClearScript();
    void onOpenScript();
    void onBrowseAudio();
    void onBrowseSceneInstance();
    void onOpenSceneInstance();
    void onBrowseTilemap();
    void onOpenTilemapInTiled();
    void onBrowseParticleTexture();
    void onClearParticleTexture();
    void onApplyParticlePreset(int presetId);
    void onParticlePreviewToggled(bool active);
    void onParticlePreviewRestart();
    void onParticlePreviewBurst();
    void onParticlePreviewClear();
    void onSceneLightingEdited();
    void onApplySceneLightingPreset(int presetId);
    void onEnableSceneLighting();
    void onApplyPointLightPreset(int presetId);
    void onApplyDirectionalLightPreset(int presetId);
    void onMatchOccluderToCollider();
    void onMatchOccluderToSprite();
    void onAddOccluderVertex();
    void onResetOccluderSquare();
    void onReverseOccluderWinding();
    void onCreateOccluderFromCollider();
    void onBrowseShader();
    void onClearShader();
    void onAddShaderParam();
    void onAddAnimationClip();
    void onPreviewPlayPause();
    void onPreviewStop();
    void onPreviewTick();
    void onBrowseTexture();
    void onSelectAtlasRegion();
    void onConnectSignal();

private:
    enum class Mode {
        None,
        Scene,
        Entity,
        MultiEntity,
    };

    enum class TransformField {
        PosX,
        PosY,
        Rotation,
        ScaleX,
        ScaleY,
    };

    [[nodiscard]] bool hasEntitySelection() const;
    [[nodiscard]] bool isMultiSelection() const;
    [[nodiscard]] std::vector<const kaira::shared::Entity *> selectedEntities() const;
    template<typename T>
    [[nodiscard]] bool allSelectedHaveComponent() const
    {
        if (m_scene == nullptr || m_entityIds.empty()) {
            return false;
        }
        for (const auto id : m_entityIds) {
            const auto *entity = m_scene->findEntity(id);
            if (entity == nullptr || !entity->hasComponent<T>()) {
                return false;
            }
        }
        return true;
    }
    template<typename T>
    [[nodiscard]] std::vector<const T *> collectSelectedComponents() const
    {
        std::vector<const T *> result;
        if (m_scene == nullptr) {
            return result;
        }
        result.reserve(m_entityIds.size());
        for (const auto id : m_entityIds) {
            if (const auto *entity = m_scene->findEntity(id)) {
                if (const auto *comp = entity->getComponent<T>()) {
                    result.push_back(comp);
                }
            }
        }
        return result;
    }
    template<typename T, typename Fn>
    void applyComponentField(const QString &undoLabel, Fn &&mutate)
    {
        if (m_updating || m_scene == nullptr || !hasEntitySelection()) {
            return;
        }
        std::vector<ComponentEntry<T>> entries;
        entries.reserve(m_entityIds.size());
        for (const auto id : m_entityIds) {
            const auto *entity = m_scene->findEntity(id);
            const auto *existing = entity ? entity->getComponent<T>() : nullptr;
            if (existing == nullptr) {
                continue;
            }
            T updated = *existing;
            if (!mutate(updated)) {
                continue;
            }
            entries.push_back({id, *existing, updated});
        }
        if (entries.empty()) {
            return;
        }
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentBatchCommand<T>(m_scene, std::move(entries), undoLabel, [this](const auto &ids) {
                refreshEntities(ids);
            }));
            return;
        }
        std::vector<kaira::shared::EntityId> changedIds;
        changedIds.reserve(entries.size());
        for (const auto &entry : entries) {
            if (auto *entity = m_scene->findEntity(entry.entityId); entity && entry.newValue.has_value()) {
                entity->setComponent(*entry.newValue);
                changedIds.push_back(entry.entityId);
            }
        }
        if (!changedIds.empty()) {
            refreshEntities(changedIds);
            Q_EMIT sceneModified();
        }
    }
    template<typename T>
    void removeComponentFromSelected(const QString &label)
    {
        if (m_scene == nullptr || !hasEntitySelection()) {
            return;
        }
        std::vector<ComponentEntry<T>> entries;
        for (const auto id : m_entityIds) {
            const auto *entity = m_scene->findEntity(id);
            const auto *existing = entity ? entity->getComponent<T>() : nullptr;
            if (existing == nullptr) {
                continue;
            }
            entries.push_back({id, *existing, std::nullopt});
        }
        if (entries.empty()) {
            return;
        }
        const QString text = entries.size() == 1 ? i18n("Remove %1", label) : i18n("Remove %1 (%2 Entities)", label, static_cast<int>(entries.size()));
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentBatchCommand<T>(m_scene, std::move(entries), text, [this](const auto &ids) {
                refreshEntities(ids);
            }));
            return;
        }
        std::vector<kaira::shared::EntityId> changedIds;
        for (const auto &entry : entries) {
            if (kaira::shared::Entity *entity = m_scene->findEntity(entry.entityId)) {
                entity->template removeComponent<T>();
                changedIds.push_back(entry.entityId);
            }
        }
        refreshEntities(changedIds);
        Q_EMIT sceneModified();
    }
    void applyTransformField(TransformField field, double value);
    void applyEntityFlag(bool isVisibleFlag, bool value);
    void applyScriptPath(const std::string &newPath, const QString &undoLabel);

    QDoubleSpinBox *createSpinBox(double value, double step = 0.1);
    void applyMode(Mode mode);
    void updateComponentSections(const std::vector<const kaira::shared::Entity *> &entities);
    void populateAddComponentMenu(QMenu *menu);
    template<typename T>
    void addComponentToSelected(const QString &label, bool isPhysicsBody = false);
    void updateScriptPropertiesSection(const std::vector<const kaira::shared::Entity *> &entities);
    void rebuildShaderParamsList(const kaira::shared::SpriteComponent &sprite);
    void applySpriteValue(const kaira::shared::SpriteComponent &oldVal, const kaira::shared::SpriteComponent &newVal, const QString &text);
    void updateAnimatedSpriteSection(const std::vector<const kaira::shared::Entity *> &entities);
    void updateAnimationPlayerSection(const std::vector<const kaira::shared::Entity *> &entities);
    void rebuildAnimationClipsList(const kaira::shared::AnimatedSprite2DComponent &anim);
    void removeAnimationClipAt(std::size_t index);
    void applyAnimatedSpriteValue(const kaira::shared::AnimatedSprite2DComponent &oldVal,
                                  const kaira::shared::AnimatedSprite2DComponent &newVal,
                                  const QString &undoLabel);
    void syncPreviewClipSelector(const kaira::shared::AnimatedSprite2DComponent &anim);
    void updatePreviewFrame();
    void stopPreviewTimer();
    void stopParticlePreview();
    void rebuildOccluderVerticesList(const kaira::shared::LightOccluder2DComponent &occluder);
    void applyLightOccluderValue(const kaira::shared::LightOccluder2DComponent &oldVal,
                                 const kaira::shared::LightOccluder2DComponent &newVal,
                                 const QString &undoLabel);
    void updateSignalsSection(const kaira::shared::Entity *entity);
    void disconnectSignalAt(std::size_t index);
    void updateSceneInstanceScriptOverrides(const kaira::shared::SceneInstanceComponent &sceneInstance, QStringList &outWatchPaths);
    void setScriptPropertyOverride(const std::string &propName, const kaira::shared::OverrideValue &value);
    void resetScriptPropertyOverride(const std::string &propName);
    void setSceneInstanceOverride(const std::vector<std::uint64_t> &targetPath, const std::string &propertyKey, const kaira::shared::OverrideValue &value);
    void revertSceneInstanceOverrideByKey(const std::vector<std::uint64_t> &targetPath, const std::string &propertyKey);
    void setWatchedFiles(const QStringList &paths);
    void rebuildSceneInstanceOverridesList(const kaira::shared::SceneInstanceComponent &sceneInstance);
    void updateSceneInstanceStructuralControls(const kaira::shared::SceneInstanceComponent &sceneInstance);
    void revertSceneInstanceOverride(std::size_t overrideIndex, std::size_t propertyIndex);
    void revertSceneInstanceRemovedComponent(std::size_t overrideIndex, std::size_t removedIndex);
    void revertSceneInstanceAddedComponent(std::size_t overrideIndex, std::size_t addedIndex);
    void
    addSceneInstanceComponentOverride(const std::vector<std::uint64_t> &targetPath, const kaira::shared::OverrideComponentData &data, const QString &label);
    void removeSceneInstanceComponentOverride(const std::vector<std::uint64_t> &targetPath, const std::string &typeName, const QString &label);

    kaira::shared::Scene *m_scene = nullptr;
    QUndoStack *m_undoStack = nullptr;
    QString m_projectRoot;
    Mode m_mode = Mode::None;
    kaira::shared::EntityId m_entityId = kaira::shared::kInvalidEntityId;
    std::vector<kaira::shared::EntityId> m_entityIds;

    QLabel *m_emptyLabel = nullptr;
    QLabel *m_multiSelectionLabel = nullptr;
    QWidget *m_editorContainer = nullptr;
    QFormLayout *m_form = nullptr;
    QLineEdit *m_nameEdit = nullptr;

    QLabel *m_idLabel = nullptr;
    QLabel *m_parentLabel = nullptr;
    QLabel *m_entityCountLabel = nullptr;
    QWidget *m_entityFlagsRow = nullptr;
    QCheckBox *m_entityVisibleCheck = nullptr;
    QCheckBox *m_entityEnabledCheck = nullptr;

    QWidget *m_posRow = nullptr;
    QDoubleSpinBox *m_posX = nullptr;
    QDoubleSpinBox *m_posY = nullptr;

    QDoubleSpinBox *m_rot = nullptr;

    QWidget *m_scaleRow = nullptr;
    QDoubleSpinBox *m_scaleX = nullptr;
    QDoubleSpinBox *m_scaleY = nullptr;

    QWidget *m_scriptRow = nullptr;
    QLineEdit *m_scriptEdit = nullptr;

    QWidget *m_componentsContainer = nullptr;

    // sprite section
    QGroupBox *m_spriteGroup = nullptr;
    QLineEdit *m_spriteTextureEdit = nullptr;
    QDoubleSpinBox *m_spriteColorR = nullptr;
    QDoubleSpinBox *m_spriteColorG = nullptr;
    QDoubleSpinBox *m_spriteColorB = nullptr;
    QDoubleSpinBox *m_spriteColorA = nullptr;
    QDoubleSpinBox *m_spriteSizeX = nullptr;
    QDoubleSpinBox *m_spriteSizeY = nullptr;
    QSpinBox *m_spriteLayer = nullptr;
    QCheckBox *m_spriteFlipX = nullptr;
    QCheckBox *m_spriteFlipY = nullptr;
    QCheckBox *m_spriteVisible = nullptr;
    QCheckBox *m_spriteUseAtlas = nullptr;
    QWidget *m_spriteAtlasRow = nullptr;
    QDoubleSpinBox *m_spriteAtlasX = nullptr;
    QDoubleSpinBox *m_spriteAtlasY = nullptr;
    QDoubleSpinBox *m_spriteAtlasW = nullptr;
    QDoubleSpinBox *m_spriteAtlasH = nullptr;
    QPushButton *m_spriteSelectAtlasBtn = nullptr;
    QLineEdit *m_spriteShaderEdit = nullptr;
    QWidget *m_spriteShaderParamsContainer = nullptr;
    QVBoxLayout *m_spriteShaderParamsLayout = nullptr;
    QWidget *m_spriteShaderParamsWrapper = nullptr;

    // animated sprite 2d section
    QGroupBox *m_animSpriteGroup = nullptr;
    QWidget *m_animNoSpriteWarning = nullptr;
    QSpinBox *m_animColumns = nullptr;
    QSpinBox *m_animRows = nullptr;
    QCheckBox *m_animAutoplay = nullptr;
    QComboBox *m_animDefaultClip = nullptr;
    QWidget *m_animClipsHeader = nullptr;
    QWidget *m_animClipsContainer = nullptr;
    QWidget *m_animPreviewBox = nullptr;
    QLabel *m_animPreviewLabel = nullptr;
    QComboBox *m_animPreviewClip = nullptr;
    QToolButton *m_animPreviewPlayButton = nullptr;
    QToolButton *m_animPreviewStopButton = nullptr;
    QLabel *m_animPreviewFrameLabel = nullptr;
    QTimer *m_animPreviewTimer = nullptr;
    int m_animPreviewFrame = 0;
    bool m_animPreviewPlaying = false;

    // animation player section
    QGroupBox *m_animPlayerGroup = nullptr;
    QCheckBox *m_animPlayerAutoplay = nullptr;
    QComboBox *m_animPlayerDefaultClip = nullptr;
    QLabel *m_animPlayerClipCount = nullptr;
    QPushButton *m_animPlayerOpenTimelineBtn = nullptr;

    // camera 2d section
    QGroupBox *m_cameraGroup = nullptr;
    QDoubleSpinBox *m_camZoom = nullptr;
    QDoubleSpinBox *m_camNear = nullptr;
    QDoubleSpinBox *m_camFar = nullptr;
    QCheckBox *m_camPrimary = nullptr;
    QCheckBox *m_camIgnoreRotation = nullptr;
    QComboBox *m_camFollowTarget = nullptr;
    QCheckBox *m_camSmoothingEnabled = nullptr;
    QDoubleSpinBox *m_camSmoothingSpeed = nullptr;
    QDoubleSpinBox *m_camFollowOffsetX = nullptr;
    QDoubleSpinBox *m_camFollowOffsetY = nullptr;
    QCheckBox *m_camLimitsEnabled = nullptr;
    QDoubleSpinBox *m_camLimitLeft = nullptr;
    QDoubleSpinBox *m_camLimitRight = nullptr;
    QDoubleSpinBox *m_camLimitBottom = nullptr;
    QDoubleSpinBox *m_camLimitTop = nullptr;
    QDoubleSpinBox *m_camShakeMaxOffset = nullptr;
    QDoubleSpinBox *m_camShakeMaxRotation = nullptr;
    QDoubleSpinBox *m_camShakeDecay = nullptr;

    // collider 2d section
    QGroupBox *m_colliderGroup = nullptr;
    QWidget *m_colNoBodyWarning = nullptr;
    QComboBox *m_colShape = nullptr;
    QDoubleSpinBox *m_colOffsetX = nullptr;
    QDoubleSpinBox *m_colOffsetY = nullptr;
    QDoubleSpinBox *m_colSizeX = nullptr;
    QDoubleSpinBox *m_colSizeY = nullptr;
    QDoubleSpinBox *m_colRadius = nullptr;
    QCheckBox *m_colIsTrigger = nullptr;
    QCheckBox *m_colUseDebugColor = nullptr;
    KColorButton *m_colDebugColor = nullptr;

    // area 2d section
    QGroupBox *m_areaGroup = nullptr;
    QCheckBox *m_areaMonitoring = nullptr;
    QCheckBox *m_areaMonitorable = nullptr;
    QWidget *m_areaNoColliderWarning = nullptr;

    // character body 2d section
    QGroupBox *m_characterBodyGroup = nullptr;
    QComboBox *m_cbMotionMode = nullptr;
    QDoubleSpinBox *m_cbUpX = nullptr;
    QDoubleSpinBox *m_cbUpY = nullptr;
    QDoubleSpinBox *m_cbFloorMaxAngle = nullptr;
    QDoubleSpinBox *m_cbFloorSnapLength = nullptr;
    QCheckBox *m_cbFloorStopOnSlope = nullptr;
    QCheckBox *m_cbSlideOnCeiling = nullptr;
    QDoubleSpinBox *m_cbWallMinSlideAngle = nullptr;
    QDoubleSpinBox *m_cbSafeMargin = nullptr;
    QWidget *m_cbNoColliderWarning = nullptr;

    // static body 2d section
    QGroupBox *m_staticBodyGroup = nullptr;
    QDoubleSpinBox *m_sbFriction = nullptr;
    QDoubleSpinBox *m_sbRestitution = nullptr;
    QDoubleSpinBox *m_sbConstLinX = nullptr;
    QDoubleSpinBox *m_sbConstLinY = nullptr;
    QDoubleSpinBox *m_sbConstAng = nullptr;
    QWidget *m_sbNoColliderWarning = nullptr;

    // animatable body 2d section
    QGroupBox *m_animatableBodyGroup = nullptr;
    QDoubleSpinBox *m_abFriction = nullptr;
    QDoubleSpinBox *m_abRestitution = nullptr;
    QCheckBox *m_abSyncToPhysics = nullptr;
    QWidget *m_abNoColliderWarning = nullptr;

    // rigid body 2d section
    QGroupBox *m_rigidBodyGroup = nullptr;
    QDoubleSpinBox *m_rbGravityScale = nullptr;
    QDoubleSpinBox *m_rbMass = nullptr;
    QDoubleSpinBox *m_rbLinearDamping = nullptr;
    QDoubleSpinBox *m_rbAngularDamping = nullptr;
    QDoubleSpinBox *m_rbFriction = nullptr;
    QDoubleSpinBox *m_rbRestitution = nullptr;
    QCheckBox *m_rbFixedRotation = nullptr;
    QCheckBox *m_rbCanSleep = nullptr;
    QCheckBox *m_rbContinuousCollision = nullptr;
    QDoubleSpinBox *m_rbInertia = nullptr;
    QWidget *m_rbNoColliderWarning = nullptr;

    // audio source section
    QGroupBox *m_audioSourceGroup = nullptr;
    QLineEdit *m_audioPathEdit = nullptr;
    QDoubleSpinBox *m_audioVolume = nullptr;
    QDoubleSpinBox *m_audioPitch = nullptr;
    QCheckBox *m_audioLoop = nullptr;
    QCheckBox *m_audioPlayOnStart = nullptr;

    // scene instance section
    QGroupBox *m_sceneInstanceGroup = nullptr;
    QLineEdit *m_sceneInstancePathEdit = nullptr;
    QLabel *m_sceneInstanceOverrideCount = nullptr;
    QWidget *m_sceneInstanceOverridesList = nullptr;
    QWidget *m_sceneInstanceStructuralWidget = nullptr;
    QComboBox *m_sceneInstanceTargetCombo = nullptr;
    QMenu *m_sceneInstanceRemoveCompMenu = nullptr;
    QWidget *m_sceneInstanceScriptWarning = nullptr;
    QLabel *m_sceneInstanceScriptWarningLabel = nullptr;
    QWidget *m_sceneInstanceScriptOverridesContainer = nullptr;

    // tilemap section
    QGroupBox *m_tilemapGroup = nullptr;
    QLineEdit *m_tilemapPathEdit = nullptr;
    QDoubleSpinBox *m_tilemapPixelsPerUnit = nullptr;
    QSpinBox *m_tilemapBaseLayer = nullptr;
    QCheckBox *m_tilemapGenerateCollision = nullptr;
    QCheckBox *m_tilemapVisible = nullptr;
    QDoubleSpinBox *m_tilemapTintR = nullptr;
    QDoubleSpinBox *m_tilemapTintG = nullptr;
    QDoubleSpinBox *m_tilemapTintB = nullptr;
    QDoubleSpinBox *m_tilemapTintA = nullptr;
    QComboBox *m_tilemapTextureFilter = nullptr;

    // particle emitter section
    QGroupBox *m_particleGroup = nullptr;
    QWidget *m_particlePreviewBar = nullptr;
    QPushButton *m_particlePreviewToggle = nullptr;
    QCheckBox *m_particleEmitting = nullptr;
    QCheckBox *m_particleOneShot = nullptr;
    QCheckBox *m_particleLocalSpace = nullptr;
    QCheckBox *m_particleAdditive = nullptr;
    QSpinBox *m_particleMaxParticles = nullptr;
    QDoubleSpinBox *m_particleEmissionRate = nullptr;
    QSpinBox *m_particleBurstCount = nullptr;
    QDoubleSpinBox *m_particleLifetimeMin = nullptr;
    QDoubleSpinBox *m_particleLifetimeMax = nullptr;
    QDoubleSpinBox *m_particleOffsetX = nullptr;
    QDoubleSpinBox *m_particleOffsetY = nullptr;
    QDoubleSpinBox *m_particleAreaX = nullptr;
    QDoubleSpinBox *m_particleAreaY = nullptr;
    QDoubleSpinBox *m_particleDirection = nullptr;
    QDoubleSpinBox *m_particleSpread = nullptr;
    QDoubleSpinBox *m_particleSpeedMin = nullptr;
    QDoubleSpinBox *m_particleSpeedMax = nullptr;
    QDoubleSpinBox *m_particleGravityX = nullptr;
    QDoubleSpinBox *m_particleGravityY = nullptr;
    QDoubleSpinBox *m_particleDamping = nullptr;
    QDoubleSpinBox *m_particleRotationMin = nullptr;
    QDoubleSpinBox *m_particleRotationMax = nullptr;
    QDoubleSpinBox *m_particleAngVelMin = nullptr;
    QDoubleSpinBox *m_particleAngVelMax = nullptr;
    QDoubleSpinBox *m_particleSizeStart = nullptr;
    QDoubleSpinBox *m_particleSizeEnd = nullptr;
    KColorButton *m_particleColorStart = nullptr;
    KColorButton *m_particleColorEnd = nullptr;
    QSpinBox *m_particleLayer = nullptr;
    QLineEdit *m_particleTextureEdit = nullptr;
    bool m_particlePreviewActive = false;

    // script properties section
    QGroupBox *m_scriptPropsGroup = nullptr;
    QWidget *m_scriptPropsWarning = nullptr;
    QLabel *m_scriptPropsWarningLabel = nullptr;
    QFormLayout *m_scriptPropsForm = nullptr;
    QWidget *m_scriptPropsUnusedContainer = nullptr;
    QFileSystemWatcher *m_scriptWatcher = nullptr;
    QStringList m_watchedPaths;

    // scene lighting section (shown in Mode::Scene)
    QGroupBox *m_sceneLightingGroup = nullptr;
    QCheckBox *m_sceneLightingEnabled = nullptr;
    KColorButton *m_sceneAmbientColor = nullptr;
    QDoubleSpinBox *m_sceneAmbientIntensity = nullptr;
    QComboBox *m_sceneLightingQuality = nullptr;

    // point light 2d section
    QGroupBox *m_pointLightGroup = nullptr;
    QWidget *m_pointLightDisabledWarning = nullptr;
    QCheckBox *m_pointLightEnabled = nullptr;
    QCheckBox *m_pointLightCastShadows = nullptr;
    KColorButton *m_pointLightColor = nullptr;
    QDoubleSpinBox *m_pointLightIntensity = nullptr;
    QDoubleSpinBox *m_pointLightRadius = nullptr;
    QDoubleSpinBox *m_pointLightFalloff = nullptr;

    // directional light 2d section
    QGroupBox *m_dirLightGroup = nullptr;
    QWidget *m_dirLightDisabledWarning = nullptr;
    QCheckBox *m_dirLightEnabled = nullptr;
    KColorButton *m_dirLightColor = nullptr;
    QDoubleSpinBox *m_dirLightIntensity = nullptr;

    // light occluder 2d section
    QGroupBox *m_occluderGroup = nullptr;
    QToolButton *m_occluderMatchColliderBtn = nullptr;
    QToolButton *m_occluderMatchSpriteBtn = nullptr;
    QCheckBox *m_occluderEnabled = nullptr;
    QComboBox *m_occluderShape = nullptr;
    QDoubleSpinBox *m_occluderOffsetX = nullptr;
    QDoubleSpinBox *m_occluderOffsetY = nullptr;
    QWidget *m_occluderSizeRow = nullptr;
    QDoubleSpinBox *m_occluderSizeX = nullptr;
    QDoubleSpinBox *m_occluderSizeY = nullptr;
    QDoubleSpinBox *m_occluderRadius = nullptr;
    QCheckBox *m_occluderClosed = nullptr;
    QWidget *m_occluderPolygonContainer = nullptr;
    QVBoxLayout *m_occluderVerticesLayout = nullptr;

    QPushButton *m_colliderCreateOccluderBtn = nullptr;

    // signals section
    QGroupBox *m_signalsGroup = nullptr;
    QWidget *m_signalsListContainer = nullptr;

    QPushButton *m_addComponentButton = nullptr;

    bool m_updating = false;
};
