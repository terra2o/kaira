// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "inspectorwidget.h"
#include "atlasregiondialog.h"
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

namespace
{

bool hasPhysicsBody(const kaira::shared::Entity &entity)
{
    return entity.hasComponent<kaira::shared::Area2DComponent>() || entity.hasComponent<kaira::shared::CharacterBody2DComponent>()
        || entity.hasComponent<kaira::shared::StaticBody2DComponent>() || entity.hasComponent<kaira::shared::AnimatableBody2DComponent>()
        || entity.hasComponent<kaira::shared::RigidBody2DComponent>();
}

} // namespace

InspectorWidget::InspectorWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent)
    : QWidget(parent)
    , m_scene(scene)
    , m_undoStack(undoStack)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *scrollContent = new QWidget(scrollArea);
    auto *contentLayout = new QVBoxLayout(scrollContent);

    m_emptyLabel = new QLabel(i18n("No object selected"), scrollContent);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setEnabled(false);
    contentLayout->addWidget(m_emptyLabel);

    m_editorContainer = new QWidget(scrollContent);
    m_form = new QFormLayout(m_editorContainer);
    m_form->setContentsMargins(4, 4, 4, 4);

    m_nameEdit = new QLineEdit(m_editorContainer);
    m_form->addRow(i18n("Name"), m_nameEdit);

    m_idLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("ID"), m_idLabel);

    m_parentLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("Parent"), m_parentLabel);

    m_entityCountLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("Nodes"), m_entityCountLabel);

    auto makeVec2Row = [this](QDoubleSpinBox *&x, QDoubleSpinBox *&y, double defaultVal, double step) {
        auto *row = new QWidget(m_editorContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        x = createSpinBox(defaultVal, step);
        y = createSpinBox(defaultVal, step);
        rowLayout->addWidget(x);
        rowLayout->addWidget(y);
        return row;
    };

    m_posRow = makeVec2Row(m_posX, m_posY, 0.0, 0.1);
    m_form->addRow(i18n("Position"), m_posRow);

    m_rot = createSpinBox(0.0, 1.0);
    m_form->addRow(i18n("Rotation"), m_rot);

    m_scaleRow = makeVec2Row(m_scaleX, m_scaleY, 1.0, 0.1);
    m_form->addRow(i18n("Scale"), m_scaleRow);

    m_scriptRow = new QWidget(m_editorContainer);
    auto *scriptLayout = new QHBoxLayout(m_scriptRow);
    scriptLayout->setContentsMargins(0, 0, 0, 0);
    m_scriptEdit = new QLineEdit(m_scriptRow);
    m_scriptEdit->setPlaceholderText(i18n("scripts/player.lua"));
    auto *browseButton = new QToolButton(m_scriptRow);
    browseButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseButton->setToolTip(i18n("Browse Lua script"));
    auto *openButton = new QToolButton(m_scriptRow);
    openButton->setIcon(QIcon::fromTheme(QStringLiteral("document-edit")));
    openButton->setToolTip(i18n("Open script in editor"));
    auto *clearButton = new QToolButton(m_scriptRow);
    clearButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear")));
    clearButton->setToolTip(i18n("Remove script"));
    scriptLayout->addWidget(m_scriptEdit);
    scriptLayout->addWidget(browseButton);
    scriptLayout->addWidget(openButton);
    scriptLayout->addWidget(clearButton);
    m_form->addRow(i18n("Script"), m_scriptRow);

    contentLayout->addWidget(m_editorContainer);

    // scene lighting section (shown in Mode::Scene)
    m_sceneLightingGroup = new QGroupBox(i18n("2D Lighting"), scrollContent);
    auto *sceneLightingOuter = new QVBoxLayout(m_sceneLightingGroup);
    auto *sceneLightingHeader = new QHBoxLayout();
    auto *sceneLightingPresetBtn = new QToolButton(m_sceneLightingGroup);
    sceneLightingPresetBtn->setText(i18n("Mood Presets"));
    sceneLightingPresetBtn->setIcon(QIcon::fromTheme(QStringLiteral("weather-clear")));
    sceneLightingPresetBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    sceneLightingPresetBtn->setPopupMode(QToolButton::InstantPopup);
    auto *sceneLightingPresetMenu = new QMenu(sceneLightingPresetBtn);
    connect(sceneLightingPresetMenu->addAction(i18n("Daylight")), &QAction::triggered, this, [this]() {
        onApplySceneLightingPreset(0);
    });
    connect(sceneLightingPresetMenu->addAction(i18n("Overcast")), &QAction::triggered, this, [this]() {
        onApplySceneLightingPreset(1);
    });
    connect(sceneLightingPresetMenu->addAction(i18n("Sunset / Dusk")), &QAction::triggered, this, [this]() {
        onApplySceneLightingPreset(2);
    });
    connect(sceneLightingPresetMenu->addAction(i18n("Night")), &QAction::triggered, this, [this]() {
        onApplySceneLightingPreset(3);
    });
    connect(sceneLightingPresetMenu->addAction(i18n("Cave / Dungeon")), &QAction::triggered, this, [this]() {
        onApplySceneLightingPreset(4);
    });
    connect(sceneLightingPresetMenu->addAction(i18n("Neon / Cyberpunk")), &QAction::triggered, this, [this]() {
        onApplySceneLightingPreset(5);
    });
    sceneLightingPresetBtn->setMenu(sceneLightingPresetMenu);
    sceneLightingHeader->addWidget(sceneLightingPresetBtn);
    sceneLightingHeader->addStretch();
    sceneLightingOuter->addLayout(sceneLightingHeader);

    auto *sceneLightingForm = new QFormLayout();
    sceneLightingOuter->addLayout(sceneLightingForm);
    m_sceneLightingEnabled = new QCheckBox(i18n("Enable 2D Lighting"), m_sceneLightingGroup);
    sceneLightingForm->addRow(QString(), m_sceneLightingEnabled);
    m_sceneAmbientColor = new KColorButton(QColor(38, 38, 51), m_sceneLightingGroup);
    sceneLightingForm->addRow(i18n("Ambient Color"), m_sceneAmbientColor);
    m_sceneAmbientIntensity = createSpinBox(1.0, 0.05);
    m_sceneAmbientIntensity->setRange(0.0, 10.0);
    sceneLightingForm->addRow(i18n("Ambient Intensity"), m_sceneAmbientIntensity);
    m_sceneLightingQuality = new QComboBox(m_sceneLightingGroup);
    m_sceneLightingQuality->addItem(i18n("Quality (Full-Res HDR)"), static_cast<int>(kaira::shared::LightingQuality::Quality));
    m_sceneLightingQuality->addItem(i18n("Performance (Half-Res)"), static_cast<int>(kaira::shared::LightingQuality::Performance));
    m_sceneLightingQuality->setToolTip(
        i18n("Quality uses a full-resolution HDR lightmap for sharper shadows and smooth gradients. Performance uses a half-resolution RGBA8 lightmap."));
    sceneLightingForm->addRow(i18n("Quality"), m_sceneLightingQuality);
    m_sceneLightingGroup->setVisible(false);
    contentLayout->addWidget(m_sceneLightingGroup);

    m_componentsContainer = new QWidget(scrollContent);
    auto *componentsLayout = new QVBoxLayout(m_componentsContainer);
    componentsLayout->setContentsMargins(4, 4, 4, 4);

    auto makeRemoveButton = [this](const QString &tooltip, auto onClicked) {
        auto *button = new QToolButton(m_componentsContainer);
        button->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        button->setToolTip(tooltip);
        button->setAutoRaise(true);
        connect(button, &QToolButton::clicked, this, onClicked);
        return button;
    };

    // sprite section
    m_spriteGroup = new QGroupBox(i18n("Sprite"), m_componentsContainer);
    auto *spriteForm = new QFormLayout(m_spriteGroup);
    auto *texRow = new QWidget(m_spriteGroup);
    auto *texLayout = new QHBoxLayout(texRow);
    texLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteTextureEdit = new QLineEdit(texRow);
    m_spriteTextureEdit->setPlaceholderText(i18n("textures/sprite.png"));
    auto *browseTexButton = new QToolButton(texRow);
    browseTexButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseTexButton->setToolTip(i18n("Browse texture image"));
    texLayout->addWidget(m_spriteTextureEdit);
    texLayout->addWidget(browseTexButton);
    spriteForm->addRow(i18n("Texture"), texRow);

    auto *colorRow = new QWidget(m_spriteGroup);
    auto *colorLayout = new QHBoxLayout(colorRow);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteColorR = createSpinBox(1.0, 0.05);
    m_spriteColorG = createSpinBox(1.0, 0.05);
    m_spriteColorB = createSpinBox(1.0, 0.05);
    m_spriteColorA = createSpinBox(1.0, 0.05);
    for (auto *c : {m_spriteColorR, m_spriteColorG, m_spriteColorB, m_spriteColorA}) {
        c->setRange(0.0, 1.0);
        c->setDecimals(2);
        colorLayout->addWidget(c);
    }
    spriteForm->addRow(i18n("Color (RGBA)"), colorRow);

    auto *spriteSizeRow = makeVec2Row(m_spriteSizeX, m_spriteSizeY, 1.0, 0.1);
    spriteForm->addRow(i18n("Size"), spriteSizeRow);

    m_spriteLayer = new QSpinBox(m_spriteGroup);
    m_spriteLayer->setRange(-1000, 1000);
    spriteForm->addRow(i18n("Layer"), m_spriteLayer);

    m_spriteFlipX = new QCheckBox(i18n("Flip X"), m_spriteGroup);
    spriteForm->addRow(QString(), m_spriteFlipX);
    m_spriteFlipY = new QCheckBox(i18n("Flip Y"), m_spriteGroup);
    spriteForm->addRow(QString(), m_spriteFlipY);
    m_spriteVisible = new QCheckBox(i18n("Visible"), m_spriteGroup);
    spriteForm->addRow(QString(), m_spriteVisible);

    m_spriteUseAtlas = new QCheckBox(i18n("Atlas Sprite"), m_spriteGroup);
    m_spriteUseAtlas->setToolTip(i18n("Render only a selected sub-rectangle of the texture"));
    spriteForm->addRow(QString(), m_spriteUseAtlas);

    m_spriteAtlasRow = new QWidget(m_spriteGroup);
    auto *atlasLayout = new QVBoxLayout(m_spriteAtlasRow);
    atlasLayout->setContentsMargins(0, 0, 0, 0);
    atlasLayout->setSpacing(4);
    auto *atlasCoordsLayout = new QHBoxLayout();
    atlasCoordsLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteAtlasX = createSpinBox(0.0, 1.0);
    m_spriteAtlasY = createSpinBox(0.0, 1.0);
    m_spriteAtlasW = createSpinBox(0.0, 1.0);
    m_spriteAtlasH = createSpinBox(0.0, 1.0);
    for (auto *s : {m_spriteAtlasX, m_spriteAtlasY, m_spriteAtlasW, m_spriteAtlasH}) {
        s->setRange(0.0, 16384.0);
        s->setDecimals(0);
    }
    atlasCoordsLayout->addWidget(new QLabel(i18n("X"), m_spriteAtlasRow));
    atlasCoordsLayout->addWidget(m_spriteAtlasX);
    atlasCoordsLayout->addWidget(new QLabel(i18n("Y"), m_spriteAtlasRow));
    atlasCoordsLayout->addWidget(m_spriteAtlasY);
    atlasCoordsLayout->addWidget(new QLabel(i18n("W"), m_spriteAtlasRow));
    atlasCoordsLayout->addWidget(m_spriteAtlasW);
    atlasCoordsLayout->addWidget(new QLabel(i18n("H"), m_spriteAtlasRow));
    atlasCoordsLayout->addWidget(m_spriteAtlasH);
    atlasLayout->addLayout(atlasCoordsLayout);
    m_spriteSelectAtlasBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("select-rectangular")), i18n("Select Region..."), m_spriteAtlasRow);
    atlasLayout->addWidget(m_spriteSelectAtlasBtn);
    spriteForm->addRow(i18n("Atlas Region (px)"), m_spriteAtlasRow);

    auto *shaderRow = new QWidget(m_spriteGroup);
    auto *shaderLayout = new QHBoxLayout(shaderRow);
    shaderLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteShaderEdit = new QLineEdit(shaderRow);
    m_spriteShaderEdit->setPlaceholderText(i18n("shaders/custom.spv"));
    auto *browseShaderButton = new QToolButton(shaderRow);
    browseShaderButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseShaderButton->setToolTip(i18n("Browse compiled SPIR-V fragment shader"));
    auto *clearShaderButton = new QToolButton(shaderRow);
    clearShaderButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear")));
    clearShaderButton->setToolTip(i18n("Reset to default sprite shader"));
    shaderLayout->addWidget(m_spriteShaderEdit);
    shaderLayout->addWidget(browseShaderButton);
    shaderLayout->addWidget(clearShaderButton);
    spriteForm->addRow(i18n("Shader (.spv)"), shaderRow);

    auto *shaderParamsWrapper = new QWidget(m_spriteGroup);
    auto *shaderParamsWrapperLayout = new QVBoxLayout(shaderParamsWrapper);
    shaderParamsWrapperLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteShaderParamsContainer = new QWidget(shaderParamsWrapper);
    m_spriteShaderParamsLayout = new QVBoxLayout(m_spriteShaderParamsContainer);
    m_spriteShaderParamsLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteShaderParamsLayout->setSpacing(4);
    auto *addShaderParamButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Shader Param"), shaderParamsWrapper);
    shaderParamsWrapperLayout->addWidget(m_spriteShaderParamsContainer);
    shaderParamsWrapperLayout->addWidget(addShaderParamButton);
    spriteForm->addRow(i18n("Shader Params"), shaderParamsWrapper);

    componentsLayout->addWidget(m_spriteGroup);

    // animated sprite 2d section
    m_animSpriteGroup = new QGroupBox(i18n("Animated Sprite 2D"), m_componentsContainer);
    auto *animOuterLayout = new QVBoxLayout(m_animSpriteGroup);

    m_animNoSpriteWarning = new QWidget(m_animSpriteGroup);
    auto *animWarnLayout = new QVBoxLayout(m_animNoSpriteWarning);
    animWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *animWarnLabel = new QLabel(i18n("No Sprite component found on this node. Add a Sprite with a texture to display frames."), m_animNoSpriteWarning);
    animWarnLabel->setWordWrap(true);
    animWarnLayout->addWidget(animWarnLabel);
    m_animNoSpriteWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    animOuterLayout->addWidget(m_animNoSpriteWarning);

    auto *animForm = new QFormLayout();
    animOuterLayout->addLayout(animForm);
    m_animColumns = new QSpinBox(m_animSpriteGroup);
    m_animColumns->setRange(1, 256);
    animForm->addRow(i18n("Columns"), m_animColumns);

    m_animRows = new QSpinBox(m_animSpriteGroup);
    m_animRows->setRange(1, 256);
    animForm->addRow(i18n("Rows"), m_animRows);

    m_animAutoplay = new QCheckBox(i18n("Autoplay"), m_animSpriteGroup);
    animForm->addRow(QString(), m_animAutoplay);

    m_animDefaultClip = new QComboBox(m_animSpriteGroup);
    animForm->addRow(i18n("Default Clip"), m_animDefaultClip);

    auto *clipsHeaderRow = new QHBoxLayout();
    clipsHeaderRow->addWidget(new QLabel(i18n("Clips"), m_animSpriteGroup));
    clipsHeaderRow->addStretch();
    auto *addClipButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Clip"), m_animSpriteGroup);
    clipsHeaderRow->addWidget(addClipButton);
    animOuterLayout->addLayout(clipsHeaderRow);

    m_animClipsContainer = new QWidget(m_animSpriteGroup);
    auto *clipsListLayout = new QVBoxLayout(m_animClipsContainer);
    clipsListLayout->setContentsMargins(0, 0, 0, 0);
    clipsListLayout->setSpacing(4);
    animOuterLayout->addWidget(m_animClipsContainer);

    auto *previewBox = new QFrame(m_animSpriteGroup);
    previewBox->setFrameShape(QFrame::StyledPanel);
    auto *previewLayout = new QVBoxLayout(previewBox);
    previewLayout->setContentsMargins(6, 6, 6, 6);

    m_animPreviewLabel = new QLabel(i18n("No texture"), previewBox);
    m_animPreviewLabel->setAlignment(Qt::AlignCenter);
    m_animPreviewLabel->setMinimumSize(96, 96);
    m_animPreviewLabel->setMaximumHeight(140);
    previewLayout->addWidget(m_animPreviewLabel);

    auto *previewControls = new QHBoxLayout();
    m_animPreviewClip = new QComboBox(previewBox);
    previewControls->addWidget(m_animPreviewClip, 1);
    m_animPreviewPlayButton = new QPushButton(QIcon::fromTheme(QStringLiteral("media-playback-start")), i18n("Play"), previewBox);
    previewControls->addWidget(m_animPreviewPlayButton);
    m_animPreviewStopButton = new QPushButton(QIcon::fromTheme(QStringLiteral("media-playback-stop")), i18n("Stop"), previewBox);
    previewControls->addWidget(m_animPreviewStopButton);
    previewLayout->addLayout(previewControls);

    m_animPreviewFrameLabel = new QLabel(i18n("Frame 0 / 0"), previewBox);
    m_animPreviewFrameLabel->setAlignment(Qt::AlignCenter);
    previewLayout->addWidget(m_animPreviewFrameLabel);
    animOuterLayout->addWidget(previewBox);

    m_animPreviewTimer = new QTimer(this);
    m_animPreviewTimer->setSingleShot(false);
    componentsLayout->addWidget(m_animSpriteGroup);

    // animation player section
    m_animPlayerGroup = new QGroupBox(i18n("Animation Player"), m_componentsContainer);
    auto *apOuterLayout = new QVBoxLayout(m_animPlayerGroup);
    auto *apHeaderLayout = new QHBoxLayout();
    apHeaderLayout->addStretch();
    apHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Animation Player"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::AnimationPlayerComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::AnimationPlayerComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::AnimationPlayerComponent>(m_scene,
                                                                                               m_entityId,
                                                                                               oldVal,
                                                                                               std::nullopt,
                                                                                               i18n("Remove Animation Player"),
                                                                                               [this](kaira::shared::EntityId targetId) {
                                                                                                   refreshEntity(targetId);
                                                                                                   Q_EMIT sceneModified();
                                                                                               }));
        } else {
            entity->removeComponent<kaira::shared::AnimationPlayerComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    apOuterLayout->addLayout(apHeaderLayout);

    auto *apForm = new QFormLayout();
    m_animPlayerAutoplay = new QCheckBox(i18n("Autoplay"), m_animPlayerGroup);
    apForm->addRow(QString(), m_animPlayerAutoplay);
    m_animPlayerDefaultClip = new QComboBox(m_animPlayerGroup);
    apForm->addRow(i18n("Default Clip"), m_animPlayerDefaultClip);
    m_animPlayerClipCount = new QLabel(QStringLiteral("0"), m_animPlayerGroup);
    apForm->addRow(i18n("Clips"), m_animPlayerClipCount);
    apOuterLayout->addLayout(apForm);

    auto *openTimelineBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("view-media-playlist")), i18n("Open Timeline"), m_animPlayerGroup);
    connect(openTimelineBtn, &QPushButton::clicked, this, [this]() {
        const QString clipName = m_animPlayerDefaultClip->currentData().toString();
        Q_EMIT openAnimationTimelineRequested(clipName);
    });
    apOuterLayout->addWidget(openTimelineBtn);
    connect(m_animPlayerAutoplay, &QCheckBox::toggled, this, &InspectorWidget::onAnimationPlayerEdited);
    connect(m_animPlayerDefaultClip, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onAnimationPlayerEdited);
    componentsLayout->addWidget(m_animPlayerGroup);

    // camera 2d section
    m_cameraGroup = new QGroupBox(i18n("Camera 2D"), m_componentsContainer);
    auto *camForm = new QFormLayout(m_cameraGroup);
    m_camZoom = createSpinBox(1.0, 0.1);
    m_camZoom->setRange(0.01, 100.0);
    camForm->addRow(i18n("Zoom"), m_camZoom);
    m_camNear = createSpinBox(-1.0, 0.1);
    camForm->addRow(i18n("Near Plane"), m_camNear);
    m_camFar = createSpinBox(1.0, 0.1);
    camForm->addRow(i18n("Far Plane"), m_camFar);
    m_camPrimary = new QCheckBox(i18n("Primary"), m_cameraGroup);
    camForm->addRow(QString(), m_camPrimary);
    m_camIgnoreRotation = new QCheckBox(i18n("Ignore Rotation"), m_cameraGroup);
    camForm->addRow(QString(), m_camIgnoreRotation);

    m_camFollowTarget = new QComboBox(m_cameraGroup);
    camForm->addRow(i18n("Follow Target"), m_camFollowTarget);

    m_camSmoothingEnabled = new QCheckBox(i18n("Position Smoothing"), m_cameraGroup);
    camForm->addRow(QString(), m_camSmoothingEnabled);
    m_camSmoothingSpeed = createSpinBox(5.0, 0.5);
    m_camSmoothingSpeed->setRange(0.0, 100.0);
    camForm->addRow(i18n("Smoothing Speed"), m_camSmoothingSpeed);
    m_camFollowOffsetX = createSpinBox(0.0, 1.0);
    m_camFollowOffsetY = createSpinBox(0.0, 1.0);
    auto *camOffsetRow = new QHBoxLayout();
    camOffsetRow->addWidget(m_camFollowOffsetX);
    camOffsetRow->addWidget(m_camFollowOffsetY);
    camForm->addRow(i18n("Follow Offset (X, Y)"), camOffsetRow);

    m_camLimitsEnabled = new QCheckBox(i18n("Enable Limits"), m_cameraGroup);
    camForm->addRow(QString(), m_camLimitsEnabled);
    m_camLimitLeft = createSpinBox(-10000.0, 10.0);
    m_camLimitLeft->setRange(-1000000.0, 1000000.0);
    m_camLimitRight = createSpinBox(10000.0, 10.0);
    m_camLimitRight->setRange(-1000000.0, 1000000.0);
    auto *camLimitXRow = new QHBoxLayout();
    camLimitXRow->addWidget(m_camLimitLeft);
    camLimitXRow->addWidget(m_camLimitRight);
    camForm->addRow(i18n("Limits (L, R)"), camLimitXRow);
    m_camLimitBottom = createSpinBox(-10000.0, 10.0);
    m_camLimitBottom->setRange(-1000000.0, 1000000.0);
    m_camLimitTop = createSpinBox(10000.0, 10.0);
    m_camLimitTop->setRange(-1000000.0, 1000000.0);
    auto *camLimitYRow = new QHBoxLayout();
    camLimitYRow->addWidget(m_camLimitBottom);
    camLimitYRow->addWidget(m_camLimitTop);
    camForm->addRow(i18n("Limits (B, T)"), camLimitYRow);

    m_camShakeMaxOffset = createSpinBox(16.0, 1.0);
    m_camShakeMaxOffset->setRange(0.0, 10000.0);
    camForm->addRow(i18n("Shake Max Offset"), m_camShakeMaxOffset);
    m_camShakeMaxRotation = createSpinBox(0.05, 0.01);
    m_camShakeMaxRotation->setRange(0.0, 3.1416);
    m_camShakeMaxRotation->setDecimals(3);
    m_camShakeMaxRotation->setSuffix(i18n(" rad"));
    camForm->addRow(i18n("Shake Max Rotation"), m_camShakeMaxRotation);
    m_camShakeDecay = createSpinBox(1.5, 0.1);
    m_camShakeDecay->setRange(0.0, 100.0);
    camForm->addRow(i18n("Shake Decay"), m_camShakeDecay);
    componentsLayout->addWidget(m_cameraGroup);

    // collider 2d section
    m_colliderGroup = new QGroupBox(i18n("Collider 2D"), m_componentsContainer);
    auto *colOuterLayout = new QVBoxLayout(m_colliderGroup);
    m_colNoBodyWarning = new QWidget(m_colliderGroup);
    auto *colWarnLayout = new QVBoxLayout(m_colNoBodyWarning);
    colWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *colWarnLabel = new QLabel(i18n("No parent Rigid Body 2D node found. This collider only defines a shape and will not simulate or collide on its own."),
                                    m_colNoBodyWarning);
    colWarnLabel->setWordWrap(true);
    colWarnLayout->addWidget(colWarnLabel);
    m_colNoBodyWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    colOuterLayout->addWidget(m_colNoBodyWarning);
    auto *colForm = new QFormLayout();
    colOuterLayout->addLayout(colForm);
    m_colShape = new QComboBox(m_colliderGroup);
    m_colShape->addItem(i18n("Box"), static_cast<int>(kaira::shared::Collider2DShape::Box));
    m_colShape->addItem(i18n("Circle"), static_cast<int>(kaira::shared::Collider2DShape::Circle));
    colForm->addRow(i18n("Shape"), m_colShape);
    auto *colOffsetRow = makeVec2Row(m_colOffsetX, m_colOffsetY, 0.0, 0.1);
    colForm->addRow(i18n("Offset"), colOffsetRow);
    auto *colSizeRow = makeVec2Row(m_colSizeX, m_colSizeY, 1.0, 0.1);
    colForm->addRow(i18n("Size"), colSizeRow);
    m_colRadius = createSpinBox(0.5, 0.1);
    m_colRadius->setRange(0.001, 10000.0);
    colForm->addRow(i18n("Radius"), m_colRadius);
    m_colIsTrigger = new QCheckBox(i18n("Is Trigger"), m_colliderGroup);
    colForm->addRow(QString(), m_colIsTrigger);
    m_colUseDebugColor = new QCheckBox(i18n("Custom Debug Color"), m_colliderGroup);
    colForm->addRow(QString(), m_colUseDebugColor);
    m_colDebugColor = new KColorButton(QColor(64, 217, 140), m_colliderGroup);
    m_colDebugColor->setAlphaChannelEnabled(true);
    m_colDebugColor->setEnabled(false);
    colForm->addRow(i18n("Debug Color"), m_colDebugColor);
    m_colliderCreateOccluderBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("draw-rectangle")), i18n("Create Occluder"), m_colliderGroup);
    m_colliderCreateOccluderBtn->setToolTip(i18n("Attach a LightOccluder2D matching this collider's shape and size"));
    colOuterLayout->addWidget(m_colliderCreateOccluderBtn);
    connect(m_colliderCreateOccluderBtn, &QPushButton::clicked, this, &InspectorWidget::onCreateOccluderFromCollider);
    componentsLayout->addWidget(m_colliderGroup);

    // area 2d section
    m_areaGroup = new QGroupBox(i18n("Area 2D"), m_componentsContainer);
    auto *areaOuterLayout = new QVBoxLayout(m_areaGroup);
    auto *areaHeaderLayout = new QHBoxLayout();
    areaHeaderLayout->addStretch();
    areaHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Area 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::Area2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::Area2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::Area2DComponent>(m_scene,
                                                                                      m_entityId,
                                                                                      oldVal,
                                                                                      std::nullopt,
                                                                                      i18n("Remove Area 2D"),
                                                                                      [this](kaira::shared::EntityId targetId) {
                                                                                          refreshEntity(targetId);
                                                                                      }));
        } else {
            entity->removeComponent<kaira::shared::Area2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    areaOuterLayout->addLayout(areaHeaderLayout);

    m_areaNoColliderWarning = new QWidget(m_areaGroup);
    auto *areaWarnLayout = new QVBoxLayout(m_areaNoColliderWarning);
    areaWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *areaWarnLabel = new QLabel(i18n("No Collider 2D child node attached. This area will not detect overlaps."), m_areaNoColliderWarning);
    areaWarnLabel->setWordWrap(true);
    auto *areaAddColliderBtn = new QPushButton(i18n("Add Child Collider 2D"), m_areaNoColliderWarning);
    areaWarnLayout->addWidget(areaWarnLabel);
    areaWarnLayout->addWidget(areaAddColliderBtn);
    m_areaNoColliderWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    areaOuterLayout->addWidget(m_areaNoColliderWarning);
    connect(areaAddColliderBtn, &QPushButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        Q_EMIT addChildColliderRequested(m_entityId);
    });

    auto *areaForm = new QFormLayout();
    m_areaMonitoring = new QCheckBox(i18n("Monitoring"), m_areaGroup);
    areaForm->addRow(QString(), m_areaMonitoring);
    m_areaMonitorable = new QCheckBox(i18n("Monitorable"), m_areaGroup);
    areaForm->addRow(QString(), m_areaMonitorable);
    areaOuterLayout->addLayout(areaForm);
    componentsLayout->addWidget(m_areaGroup);

    // character body 2d section
    m_characterBodyGroup = new QGroupBox(i18n("Character Body 2D"), m_componentsContainer);
    auto *cbOuterLayout = new QVBoxLayout(m_characterBodyGroup);
    auto *cbHeaderLayout = new QHBoxLayout();
    cbHeaderLayout->addStretch();
    cbHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Character Body 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::CharacterBody2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::CharacterBody2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::CharacterBody2DComponent>(m_scene,
                                                                                               m_entityId,
                                                                                               oldVal,
                                                                                               std::nullopt,
                                                                                               i18n("Remove Character Body 2D"),
                                                                                               [this](kaira::shared::EntityId targetId) {
                                                                                                   refreshEntity(targetId);
                                                                                               }));
        } else {
            entity->removeComponent<kaira::shared::CharacterBody2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    cbOuterLayout->addLayout(cbHeaderLayout);

    m_cbNoColliderWarning = new QWidget(m_characterBodyGroup);
    auto *cbWarnLayout = new QVBoxLayout(m_cbNoColliderWarning);
    cbWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *cbWarnLabel = new QLabel(i18n("No Collider 2D child node attached. This body will not collide with anything."), m_cbNoColliderWarning);
    cbWarnLabel->setWordWrap(true);
    auto *cbAddColliderBtn = new QPushButton(i18n("Add Child Collider 2D"), m_cbNoColliderWarning);
    cbWarnLayout->addWidget(cbWarnLabel);
    cbWarnLayout->addWidget(cbAddColliderBtn);
    m_cbNoColliderWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    cbOuterLayout->addWidget(m_cbNoColliderWarning);
    connect(cbAddColliderBtn, &QPushButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        Q_EMIT addChildColliderRequested(m_entityId);
    });

    auto *cbForm = new QFormLayout();
    m_cbMotionMode = new QComboBox(m_characterBodyGroup);
    m_cbMotionMode->addItem(i18n("Grounded"), static_cast<int>(kaira::shared::CharacterBody2DMotionMode::Grounded));
    m_cbMotionMode->addItem(i18n("Floating"), static_cast<int>(kaira::shared::CharacterBody2DMotionMode::Floating));
    cbForm->addRow(i18n("Motion Mode"), m_cbMotionMode);

    m_cbUpX = createSpinBox(0.0, 0.1);
    m_cbUpY = createSpinBox(1.0, 0.1);
    auto *cbUpRow = new QHBoxLayout();
    cbUpRow->addWidget(m_cbUpX);
    cbUpRow->addWidget(m_cbUpY);
    cbForm->addRow(i18n("Up Direction"), cbUpRow);

    m_cbFloorMaxAngle = createSpinBox(45.0, 1.0);
    m_cbFloorMaxAngle->setRange(0.0, 90.0);
    cbForm->addRow(i18n("Floor Max Angle"), m_cbFloorMaxAngle);

    m_cbFloorSnapLength = createSpinBox(0.1, 0.05);
    m_cbFloorSnapLength->setRange(0.0, 10.0);
    cbForm->addRow(i18n("Floor Snap Length"), m_cbFloorSnapLength);

    m_cbWallMinSlideAngle = createSpinBox(15.0, 1.0);
    m_cbWallMinSlideAngle->setRange(0.0, 90.0);
    cbForm->addRow(i18n("Wall Min Slide Angle"), m_cbWallMinSlideAngle);

    m_cbSafeMargin = createSpinBox(0.005, 0.001);
    m_cbSafeMargin->setRange(0.0, 1.0);
    cbForm->addRow(i18n("Safe Margin"), m_cbSafeMargin);

    m_cbFloorStopOnSlope = new QCheckBox(i18n("Floor Stop On Slope"), m_characterBodyGroup);
    cbForm->addRow(QString(), m_cbFloorStopOnSlope);
    m_cbSlideOnCeiling = new QCheckBox(i18n("Slide On Ceiling"), m_characterBodyGroup);
    cbForm->addRow(QString(), m_cbSlideOnCeiling);
    cbOuterLayout->addLayout(cbForm);
    componentsLayout->addWidget(m_characterBodyGroup);

    // static body 2d section
    m_staticBodyGroup = new QGroupBox(i18n("Static Body 2D"), m_componentsContainer);
    auto *sbOuterLayout = new QVBoxLayout(m_staticBodyGroup);
    auto *sbHeaderLayout = new QHBoxLayout();
    sbHeaderLayout->addStretch();
    sbHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Static Body 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::StaticBody2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::StaticBody2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::StaticBody2DComponent>(m_scene,
                                                                                            m_entityId,
                                                                                            oldVal,
                                                                                            std::nullopt,
                                                                                            i18n("Remove Static Body 2D"),
                                                                                            [this](kaira::shared::EntityId targetId) {
                                                                                                refreshEntity(targetId);
                                                                                            }));
        } else {
            entity->removeComponent<kaira::shared::StaticBody2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    sbOuterLayout->addLayout(sbHeaderLayout);

    m_sbNoColliderWarning = new QWidget(m_staticBodyGroup);
    auto *sbWarnLayout = new QVBoxLayout(m_sbNoColliderWarning);
    sbWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *sbWarnLabel = new QLabel(i18n("No Collider 2D child node attached. This body will not collide with anything."), m_sbNoColliderWarning);
    sbWarnLabel->setWordWrap(true);
    auto *sbAddColliderBtn = new QPushButton(i18n("Add Child Collider 2D"), m_sbNoColliderWarning);
    sbWarnLayout->addWidget(sbWarnLabel);
    sbWarnLayout->addWidget(sbAddColliderBtn);
    m_sbNoColliderWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    sbOuterLayout->addWidget(m_sbNoColliderWarning);
    connect(sbAddColliderBtn, &QPushButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        Q_EMIT addChildColliderRequested(m_entityId);
    });

    auto *sbForm = new QFormLayout();
    m_sbFriction = createSpinBox(0.6, 0.05);
    m_sbFriction->setRange(0.0, 10.0);
    sbForm->addRow(i18n("Friction"), m_sbFriction);
    m_sbRestitution = createSpinBox(0.0, 0.05);
    m_sbRestitution->setRange(0.0, 1.0);
    sbForm->addRow(i18n("Restitution"), m_sbRestitution);
    m_sbConstLinX = createSpinBox(0.0, 0.1);
    m_sbConstLinY = createSpinBox(0.0, 0.1);
    auto *sbLinRow = new QHBoxLayout();
    sbLinRow->addWidget(m_sbConstLinX);
    sbLinRow->addWidget(m_sbConstLinY);
    sbForm->addRow(i18n("Constant Linear Vel"), sbLinRow);
    m_sbConstAng = createSpinBox(0.0, 0.1);
    sbForm->addRow(i18n("Constant Angular Vel"), m_sbConstAng);
    sbOuterLayout->addLayout(sbForm);
    componentsLayout->addWidget(m_staticBodyGroup);

    // animatable body 2d section
    m_animatableBodyGroup = new QGroupBox(i18n("Animatable Body 2D"), m_componentsContainer);
    auto *abOuterLayout = new QVBoxLayout(m_animatableBodyGroup);
    auto *abHeaderLayout = new QHBoxLayout();
    abHeaderLayout->addStretch();
    abHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Animatable Body 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::AnimatableBody2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::AnimatableBody2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::AnimatableBody2DComponent>(m_scene,
                                                                                                m_entityId,
                                                                                                oldVal,
                                                                                                std::nullopt,
                                                                                                i18n("Remove Animatable Body 2D"),
                                                                                                [this](kaira::shared::EntityId targetId) {
                                                                                                    refreshEntity(targetId);
                                                                                                }));
        } else {
            entity->removeComponent<kaira::shared::AnimatableBody2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    abOuterLayout->addLayout(abHeaderLayout);

    m_abNoColliderWarning = new QWidget(m_animatableBodyGroup);
    auto *abWarnLayout = new QVBoxLayout(m_abNoColliderWarning);
    abWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *abWarnLabel = new QLabel(i18n("No Collider 2D child node attached. This body will not collide with anything."), m_abNoColliderWarning);
    abWarnLabel->setWordWrap(true);
    auto *abAddColliderBtn = new QPushButton(i18n("Add Child Collider 2D"), m_abNoColliderWarning);
    abWarnLayout->addWidget(abWarnLabel);
    abWarnLayout->addWidget(abAddColliderBtn);
    m_abNoColliderWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    abOuterLayout->addWidget(m_abNoColliderWarning);
    connect(abAddColliderBtn, &QPushButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        Q_EMIT addChildColliderRequested(m_entityId);
    });

    auto *abForm = new QFormLayout();
    m_abFriction = createSpinBox(0.6, 0.05);
    m_abFriction->setRange(0.0, 10.0);
    abForm->addRow(i18n("Friction"), m_abFriction);
    m_abRestitution = createSpinBox(0.0, 0.05);
    m_abRestitution->setRange(0.0, 1.0);
    abForm->addRow(i18n("Restitution"), m_abRestitution);
    m_abSyncToPhysics = new QCheckBox(i18n("Sync To Physics"), m_animatableBodyGroup);
    abForm->addRow(QString(), m_abSyncToPhysics);
    abOuterLayout->addLayout(abForm);
    componentsLayout->addWidget(m_animatableBodyGroup);

    // rigid body 2d section
    m_rigidBodyGroup = new QGroupBox(i18n("Rigid Body 2D"), m_componentsContainer);
    auto *rbOuterLayout = new QVBoxLayout(m_rigidBodyGroup);
    auto *rbHeaderLayout = new QHBoxLayout();
    rbHeaderLayout->addStretch();
    rbHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Rigid Body 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::RigidBody2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::RigidBody2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::RigidBody2DComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           std::nullopt,
                                                                                           i18n("Remove Rigid Body 2D"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
        } else {
            entity->removeComponent<kaira::shared::RigidBody2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    rbOuterLayout->addLayout(rbHeaderLayout);

    m_rbNoColliderWarning = new QWidget(m_rigidBodyGroup);
    auto *warnLayout = new QVBoxLayout(m_rbNoColliderWarning);
    warnLayout->setContentsMargins(6, 6, 6, 6);
    auto *warnLabel = new QLabel(i18n("No Collider 2D child node attached. This body will not collide with anything."), m_rbNoColliderWarning);
    warnLabel->setWordWrap(true);
    auto *addColliderQuickButton = new QPushButton(i18n("Add Child Collider 2D"), m_rbNoColliderWarning);
    warnLayout->addWidget(warnLabel);
    warnLayout->addWidget(addColliderQuickButton);
    m_rbNoColliderWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    rbOuterLayout->addWidget(m_rbNoColliderWarning);
    connect(addColliderQuickButton, &QPushButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        Q_EMIT addChildColliderRequested(m_entityId);
    });

    auto *rbForm = new QFormLayout();
    m_rbGravityScale = createSpinBox(1.0, 0.1);
    rbForm->addRow(i18n("Gravity Scale"), m_rbGravityScale);

    m_rbMass = createSpinBox(1.0, 0.1);
    m_rbMass->setRange(0.001, 100000.0);
    rbForm->addRow(i18n("Mass"), m_rbMass);

    m_rbLinearDamping = createSpinBox(0.0, 0.05);
    m_rbLinearDamping->setRange(0.0, 100.0);
    rbForm->addRow(i18n("Linear Damping"), m_rbLinearDamping);

    m_rbAngularDamping = createSpinBox(0.0, 0.05);
    m_rbAngularDamping->setRange(0.0, 100.0);
    rbForm->addRow(i18n("Angular Damping"), m_rbAngularDamping);

    m_rbFriction = createSpinBox(0.3, 0.05);
    m_rbFriction->setRange(0.0, 10.0);
    rbForm->addRow(i18n("Friction"), m_rbFriction);

    m_rbRestitution = createSpinBox(0.0, 0.05);
    m_rbRestitution->setRange(0.0, 1.0);
    rbForm->addRow(i18n("Restitution"), m_rbRestitution);

    m_rbInertia = createSpinBox(0.0, 0.1);
    m_rbInertia->setRange(0.0, 100000.0);
    rbForm->addRow(i18n("Inertia"), m_rbInertia);

    m_rbFixedRotation = new QCheckBox(i18n("Fixed Rotation"), m_rigidBodyGroup);
    rbForm->addRow(QString(), m_rbFixedRotation);
    m_rbCanSleep = new QCheckBox(i18n("Can Sleep"), m_rigidBodyGroup);
    rbForm->addRow(QString(), m_rbCanSleep);
    m_rbContinuousCollision = new QCheckBox(i18n("Continuous Collision"), m_rigidBodyGroup);
    rbForm->addRow(QString(), m_rbContinuousCollision);
    rbOuterLayout->addLayout(rbForm);
    componentsLayout->addWidget(m_rigidBodyGroup);

    // audio source section
    m_audioSourceGroup = new QGroupBox(i18n("Audio Source"), m_componentsContainer);
    auto *audioOuterLayout = new QVBoxLayout(m_audioSourceGroup);
    auto *audioHeaderLayout = new QHBoxLayout();
    audioHeaderLayout->addStretch();
    audioHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Audio Source"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::AudioSourceComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::AudioSourceComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::AudioSourceComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           std::nullopt,
                                                                                           i18n("Remove Audio Source"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
        } else {
            entity->removeComponent<kaira::shared::AudioSourceComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    audioOuterLayout->addLayout(audioHeaderLayout);

    auto *audioForm = new QFormLayout();
    auto *audioPathRow = new QWidget(m_audioSourceGroup);
    auto *audioPathLayout = new QHBoxLayout(audioPathRow);
    audioPathLayout->setContentsMargins(0, 0, 0, 0);
    m_audioPathEdit = new QLineEdit(audioPathRow);
    m_audioPathEdit->setPlaceholderText(i18n("audio/sound.wav"));
    auto *browseAudioButton = new QToolButton(audioPathRow);
    browseAudioButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseAudioButton->setToolTip(i18n("Browse audio file"));
    audioPathLayout->addWidget(m_audioPathEdit);
    audioPathLayout->addWidget(browseAudioButton);
    audioForm->addRow(i18n("Audio Path"), audioPathRow);

    m_audioVolume = createSpinBox(1.0, 0.05);
    m_audioVolume->setRange(0.0, 1.0);
    audioForm->addRow(i18n("Volume"), m_audioVolume);

    m_audioPitch = createSpinBox(1.0, 0.05);
    m_audioPitch->setRange(0.1, 4.0);
    audioForm->addRow(i18n("Pitch"), m_audioPitch);

    m_audioLoop = new QCheckBox(i18n("Loop"), m_audioSourceGroup);
    audioForm->addRow(QString(), m_audioLoop);

    m_audioPlayOnStart = new QCheckBox(i18n("Play on Start"), m_audioSourceGroup);
    audioForm->addRow(QString(), m_audioPlayOnStart);
    audioOuterLayout->addLayout(audioForm);
    componentsLayout->addWidget(m_audioSourceGroup);

    // scene instance section
    m_sceneInstanceGroup = new QGroupBox(i18n("Scene Instance"), m_componentsContainer);
    auto *sceneInstOuterLayout = new QVBoxLayout(m_sceneInstanceGroup);
    auto *sceneInstHeaderLayout = new QHBoxLayout();
    sceneInstHeaderLayout->addStretch();
    sceneInstHeaderLayout->addWidget(makeRemoveButton(i18n("Remove Scene Instance"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::SceneInstanceComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::SceneInstanceComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                             m_entityId,
                                                                                             oldVal,
                                                                                             std::nullopt,
                                                                                             i18n("Remove Scene Instance"),
                                                                                             [this](kaira::shared::EntityId targetId) {
                                                                                                 refreshEntity(targetId);
                                                                                             }));
        } else {
            entity->removeComponent<kaira::shared::SceneInstanceComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    sceneInstOuterLayout->addLayout(sceneInstHeaderLayout);

    auto *sceneInstForm = new QFormLayout();
    auto *sceneInstPathRow = new QWidget(m_sceneInstanceGroup);
    auto *sceneInstPathLayout = new QHBoxLayout(sceneInstPathRow);
    sceneInstPathLayout->setContentsMargins(0, 0, 0, 0);
    m_sceneInstancePathEdit = new QLineEdit(sceneInstPathRow);
    m_sceneInstancePathEdit->setPlaceholderText(i18n("scenes/prefab.kscene"));
    auto *browseSceneButton = new QToolButton(sceneInstPathRow);
    browseSceneButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseSceneButton->setToolTip(i18n("Browse scene file"));
    auto *openSceneButton = new QToolButton(sceneInstPathRow);
    openSceneButton->setIcon(QIcon::fromTheme(QStringLiteral("go-jump")));
    openSceneButton->setToolTip(i18n("Open referenced scene"));
    sceneInstPathLayout->addWidget(m_sceneInstancePathEdit);
    sceneInstPathLayout->addWidget(browseSceneButton);
    sceneInstPathLayout->addWidget(openSceneButton);
    sceneInstForm->addRow(i18n("Scene Path"), sceneInstPathRow);

    m_sceneInstanceOverrideCount = new QLabel(QStringLiteral("0"), m_sceneInstanceGroup);
    sceneInstForm->addRow(i18n("Overrides"), m_sceneInstanceOverrideCount);
    sceneInstOuterLayout->addLayout(sceneInstForm);

    m_sceneInstanceOverridesList = new QWidget(m_sceneInstanceGroup);
    auto *overridesListLayout = new QVBoxLayout(m_sceneInstanceOverridesList);
    overridesListLayout->setContentsMargins(0, 0, 0, 0);
    overridesListLayout->setSpacing(2);
    sceneInstOuterLayout->addWidget(m_sceneInstanceOverridesList);

    m_sceneInstanceScriptWarning = new QWidget(m_sceneInstanceGroup);
    auto *instScriptWarnLayout = new QVBoxLayout(m_sceneInstanceScriptWarning);
    instScriptWarnLayout->setContentsMargins(6, 6, 6, 6);
    m_sceneInstanceScriptWarningLabel = new QLabel(m_sceneInstanceScriptWarning);
    m_sceneInstanceScriptWarningLabel->setWordWrap(true);
    instScriptWarnLayout->addWidget(m_sceneInstanceScriptWarningLabel);
    m_sceneInstanceScriptWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    m_sceneInstanceScriptWarning->setVisible(false);
    sceneInstOuterLayout->addWidget(m_sceneInstanceScriptWarning);

    m_sceneInstanceScriptOverridesContainer = new QWidget(m_sceneInstanceGroup);
    auto *instScriptOverridesLayout = new QVBoxLayout(m_sceneInstanceScriptOverridesContainer);
    instScriptOverridesLayout->setContentsMargins(0, 4, 0, 0);
    instScriptOverridesLayout->setSpacing(4);
    sceneInstOuterLayout->addWidget(m_sceneInstanceScriptOverridesContainer);

    componentsLayout->addWidget(m_sceneInstanceGroup);

    // tilemap section
    m_tilemapGroup = new QGroupBox(i18n("Tilemap"), m_componentsContainer);
    auto *tilemapOuterLayout = new QVBoxLayout(m_tilemapGroup);

    auto *tilemapHeaderLayout = new QHBoxLayout();
    tilemapHeaderLayout->addStretch();
    auto *removeTilemapButton = new QToolButton(m_tilemapGroup);
    removeTilemapButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    removeTilemapButton->setToolTip(i18n("Remove Tilemap component"));
    tilemapHeaderLayout->addWidget(removeTilemapButton);
    connect(removeTilemapButton, &QToolButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::TilemapComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::TilemapComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::TilemapComponent>(m_scene,
                                                                                       m_entityId,
                                                                                       oldVal,
                                                                                       std::nullopt,
                                                                                       i18n("Remove Tilemap"),
                                                                                       [this](kaira::shared::EntityId targetId) {
                                                                                           refreshEntity(targetId);
                                                                                       }));
        } else {
            entity->removeComponent<kaira::shared::TilemapComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    });
    tilemapOuterLayout->addLayout(tilemapHeaderLayout);

    auto *tilemapForm = new QFormLayout();
    auto *tilemapPathRow = new QWidget(m_tilemapGroup);
    auto *tilemapPathLayout = new QHBoxLayout(tilemapPathRow);
    tilemapPathLayout->setContentsMargins(0, 0, 0, 0);
    m_tilemapPathEdit = new QLineEdit(tilemapPathRow);
    m_tilemapPathEdit->setPlaceholderText(i18n("maps/level1.tmx"));
    auto *browseTilemapButton = new QToolButton(tilemapPathRow);
    browseTilemapButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseTilemapButton->setToolTip(i18n("Browse Tiled map (.tmx)"));
    auto *openTilemapButton = new QToolButton(tilemapPathRow);
    openTilemapButton->setIcon(QIcon::fromTheme(QStringLiteral("document-edit")));
    openTilemapButton->setToolTip(i18n("Open map with default application"));
    tilemapPathLayout->addWidget(m_tilemapPathEdit);
    tilemapPathLayout->addWidget(browseTilemapButton);
    tilemapPathLayout->addWidget(openTilemapButton);
    tilemapForm->addRow(i18n("Map Path"), tilemapPathRow);

    m_tilemapPixelsPerUnit = createSpinBox(0.0, 1.0);
    m_tilemapPixelsPerUnit->setRange(0.0, 4096.0);
    m_tilemapPixelsPerUnit->setSpecialValueText(i18n("Auto (tile width)"));
    tilemapForm->addRow(i18n("Pixels / Unit"), m_tilemapPixelsPerUnit);

    m_tilemapBaseLayer = new QSpinBox(m_tilemapGroup);
    m_tilemapBaseLayer->setRange(-1000, 1000);
    tilemapForm->addRow(i18n("Base Layer"), m_tilemapBaseLayer);

    m_tilemapGenerateCollision = new QCheckBox(i18n("Generate Collision"), m_tilemapGroup);
    m_tilemapGenerateCollision->setChecked(true);
    tilemapForm->addRow(QString(), m_tilemapGenerateCollision);

    m_tilemapVisible = new QCheckBox(i18n("Visible"), m_tilemapGroup);
    m_tilemapVisible->setChecked(true);
    tilemapForm->addRow(QString(), m_tilemapVisible);

    auto *tilemapTintRow = new QWidget(m_tilemapGroup);
    auto *tilemapTintLayout = new QHBoxLayout(tilemapTintRow);
    tilemapTintLayout->setContentsMargins(0, 0, 0, 0);
    m_tilemapTintR = createSpinBox(1.0, 0.05);
    m_tilemapTintG = createSpinBox(1.0, 0.05);
    m_tilemapTintB = createSpinBox(1.0, 0.05);
    m_tilemapTintA = createSpinBox(1.0, 0.05);
    for (QDoubleSpinBox *box : {m_tilemapTintR, m_tilemapTintG, m_tilemapTintB, m_tilemapTintA}) {
        box->setRange(0.0, 1.0);
        tilemapTintLayout->addWidget(box);
    }
    tilemapForm->addRow(i18n("Tint (RGBA)"), tilemapTintRow);

    m_tilemapTextureFilter = new QComboBox(m_tilemapGroup);
    m_tilemapTextureFilter->addItem(i18n("Project Default"), static_cast<int>(kaira::shared::TextureFilterOverride::Inherit));
    m_tilemapTextureFilter->addItem(i18n("Linear"), static_cast<int>(kaira::shared::TextureFilterOverride::Linear));
    m_tilemapTextureFilter->addItem(i18n("Nearest"), static_cast<int>(kaira::shared::TextureFilterOverride::Nearest));
    tilemapForm->addRow(i18n("Texture Filter"), m_tilemapTextureFilter);

    tilemapOuterLayout->addLayout(tilemapForm);
    componentsLayout->addWidget(m_tilemapGroup);

    // particle emitter section
    m_particleGroup = new QGroupBox(i18n("Particle Emitter 2D"), m_componentsContainer);
    auto *particleOuterLayout = new QVBoxLayout(m_particleGroup);
    auto *particleHeaderLayout = new QHBoxLayout();

    auto *particlePresetButton = new QToolButton(m_particleGroup);
    particlePresetButton->setText(i18n("Presets"));
    particlePresetButton->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-effects")));
    particlePresetButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    particlePresetButton->setPopupMode(QToolButton::InstantPopup);
    auto *presetMenu = new QMenu(particlePresetButton);
    presetMenu->addAction(i18n("Fire"), this, [this]() {
        onApplyParticlePreset(0);
    });
    presetMenu->addAction(i18n("Smoke"), this, [this]() {
        onApplyParticlePreset(1);
    });
    presetMenu->addAction(i18n("Sparks"), this, [this]() {
        onApplyParticlePreset(2);
    });
    presetMenu->addAction(i18n("Rain"), this, [this]() {
        onApplyParticlePreset(3);
    });
    presetMenu->addAction(i18n("Snow"), this, [this]() {
        onApplyParticlePreset(4);
    });
    presetMenu->addAction(i18n("Explosion"), this, [this]() {
        onApplyParticlePreset(5);
    });
    particlePresetButton->setMenu(presetMenu);
    particleHeaderLayout->addWidget(particlePresetButton);
    particleHeaderLayout->addStretch();

    auto *removeParticleButton = new QToolButton(m_particleGroup);
    removeParticleButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    removeParticleButton->setToolTip(i18n("Remove Particle Emitter 2D component"));
    particleHeaderLayout->addWidget(removeParticleButton);
    connect(removeParticleButton, &QToolButton::clicked, this, [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (entity == nullptr) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>();
        if (existing == nullptr) {
            return;
        }
        stopParticlePreview();
        const kaira::shared::ParticleEmitter2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::ParticleEmitter2DComponent>(m_scene,
                                                                                                 m_entityId,
                                                                                                 oldVal,
                                                                                                 std::nullopt,
                                                                                                 i18n("Remove Particle Emitter 2D"),
                                                                                                 [this](kaira::shared::EntityId id) {
                                                                                                     refreshEntity(id);
                                                                                                     Q_EMIT sceneModified();
                                                                                                 }));
        } else {
            entity->removeComponent<kaira::shared::ParticleEmitter2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    });
    particleOuterLayout->addLayout(particleHeaderLayout);

    // live preview toolbar
    auto *previewBar = new QHBoxLayout();
    m_particlePreviewToggle = new QPushButton(QIcon::fromTheme(QStringLiteral("media-playback-start")), i18n("Preview"), m_particleGroup);
    m_particlePreviewToggle->setCheckable(true);
    auto *particleRestartBtn = new QToolButton(m_particleGroup);
    particleRestartBtn->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    particleRestartBtn->setToolTip(i18n("Restart preview"));
    auto *particleBurstBtn = new QToolButton(m_particleGroup);
    particleBurstBtn->setIcon(QIcon::fromTheme(QStringLiteral("media-seek-forward")));
    particleBurstBtn->setToolTip(i18n("Emit burst"));
    auto *particleStopBtn = new QToolButton(m_particleGroup);
    particleStopBtn->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-stop")));
    particleStopBtn->setToolTip(i18n("Stop and clear preview"));
    previewBar->addWidget(m_particlePreviewToggle);
    previewBar->addWidget(particleRestartBtn);
    previewBar->addWidget(particleBurstBtn);
    previewBar->addWidget(particleStopBtn);
    previewBar->addStretch();
    particleOuterLayout->addLayout(previewBar);

    auto makeParticlePair = [this](QDoubleSpinBox *&a, QDoubleSpinBox *&b, double defA, double defB, double step, const QString &suffix = QString()) {
        auto *row = new QWidget(m_particleGroup);
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        a = createSpinBox(defA, step);
        b = createSpinBox(defB, step);
        if (!suffix.isEmpty()) {
            a->setSuffix(suffix);
            b->setSuffix(suffix);
        }
        layout->addWidget(a);
        layout->addWidget(b);
        return row;
    };

    // emission subgroup
    auto *emissionGroup = new QGroupBox(i18n("Emission"), m_particleGroup);
    auto *emissionForm = new QFormLayout(emissionGroup);
    auto *flagsRow = new QWidget(emissionGroup);
    auto *flagsLayout = new QHBoxLayout(flagsRow);
    flagsLayout->setContentsMargins(0, 0, 0, 0);
    m_particleEmitting = new QCheckBox(i18n("Emitting"), flagsRow);
    m_particleOneShot = new QCheckBox(i18n("One-Shot"), flagsRow);
    flagsLayout->addWidget(m_particleEmitting);
    flagsLayout->addWidget(m_particleOneShot);
    emissionForm->addRow(flagsRow);

    auto *spaceRow = new QWidget(emissionGroup);
    auto *spaceLayout = new QHBoxLayout(spaceRow);
    spaceLayout->setContentsMargins(0, 0, 0, 0);
    m_particleLocalSpace = new QCheckBox(i18n("Local Space"), spaceRow);
    m_particleAdditive = new QCheckBox(i18n("Additive"), spaceRow);
    spaceLayout->addWidget(m_particleLocalSpace);
    spaceLayout->addWidget(m_particleAdditive);
    emissionForm->addRow(spaceRow);

    m_particleMaxParticles = new QSpinBox(emissionGroup);
    m_particleMaxParticles->setRange(0, 4096);
    m_particleMaxParticles->setValue(256);
    emissionForm->addRow(i18n("Max Particles"), m_particleMaxParticles);

    m_particleEmissionRate = createSpinBox(20.0, 1.0);
    m_particleEmissionRate->setRange(0.0, 2000.0);
    emissionForm->addRow(i18n("Emission Rate"), m_particleEmissionRate);

    m_particleBurstCount = new QSpinBox(emissionGroup);
    m_particleBurstCount->setRange(0, 4096);
    emissionForm->addRow(i18n("Burst Count"), m_particleBurstCount);

    emissionForm->addRow(i18n("Lifetime (min/max)"), makeParticlePair(m_particleLifetimeMin, m_particleLifetimeMax, 0.5, 1.0, 0.05, i18n(" s")));
    m_particleLifetimeMin->setRange(0.01, 60.0);
    m_particleLifetimeMax->setRange(0.01, 60.0);
    particleOuterLayout->addWidget(emissionGroup);

    // spawn & motion subgroup
    auto *motionGroup = new QGroupBox(i18n("Spawn & Motion"), m_particleGroup);
    auto *motionForm = new QFormLayout(motionGroup);
    motionForm->addRow(i18n("Offset (X/Y)"), makeParticlePair(m_particleOffsetX, m_particleOffsetY, 0.0, 0.0, 0.1));
    motionForm->addRow(i18n("Area (W/H)"), makeParticlePair(m_particleAreaX, m_particleAreaY, 0.0, 0.0, 0.1));
    m_particleAreaX->setRange(0.0, 1000.0);
    m_particleAreaY->setRange(0.0, 1000.0);

    m_particleDirection = createSpinBox(90.0, 5.0);
    m_particleDirection->setRange(-360.0, 360.0);
    m_particleDirection->setSuffix(QStringLiteral("°"));
    motionForm->addRow(i18n("Direction Angle"), m_particleDirection);

    m_particleSpread = createSpinBox(45.0, 5.0);
    m_particleSpread->setRange(0.0, 360.0);
    m_particleSpread->setSuffix(QStringLiteral("°"));
    motionForm->addRow(i18n("Spread Angle"), m_particleSpread);

    motionForm->addRow(i18n("Speed (min/max)"), makeParticlePair(m_particleSpeedMin, m_particleSpeedMax, 1.0, 3.0, 0.1));
    motionForm->addRow(i18n("Gravity (X/Y)"), makeParticlePair(m_particleGravityX, m_particleGravityY, 0.0, 0.0, 0.5));

    m_particleDamping = createSpinBox(0.0, 0.1);
    m_particleDamping->setRange(0.0, 50.0);
    motionForm->addRow(i18n("Damping"), m_particleDamping);

    motionForm->addRow(i18n("Rotation (min/max)"), makeParticlePair(m_particleRotationMin, m_particleRotationMax, 0.0, 0.0, 5.0, QStringLiteral("°")));
    motionForm->addRow(i18n("Ang. Vel (min/max)"), makeParticlePair(m_particleAngVelMin, m_particleAngVelMax, 0.0, 0.0, 5.0, QStringLiteral("°/s")));
    particleOuterLayout->addWidget(motionGroup);

    // appearance subgroup
    auto *appearanceGroup = new QGroupBox(i18n("Appearance"), m_particleGroup);
    auto *appearanceForm = new QFormLayout(appearanceGroup);
    appearanceForm->addRow(i18n("Size (start/end)"), makeParticlePair(m_particleSizeStart, m_particleSizeEnd, 0.25, 0.0, 0.05));
    m_particleSizeStart->setRange(0.0, 100.0);
    m_particleSizeEnd->setRange(0.0, 100.0);

    m_particleColorStart = new KColorButton(QColor(255, 255, 255, 255), appearanceGroup);
    m_particleColorStart->setAlphaChannelEnabled(true);
    appearanceForm->addRow(i18n("Color Start"), m_particleColorStart);

    m_particleColorEnd = new KColorButton(QColor(255, 255, 255, 0), appearanceGroup);
    m_particleColorEnd->setAlphaChannelEnabled(true);
    appearanceForm->addRow(i18n("Color End"), m_particleColorEnd);

    m_particleLayer = new QSpinBox(appearanceGroup);
    m_particleLayer->setRange(-10000, 10000);
    appearanceForm->addRow(i18n("Layer"), m_particleLayer);

    auto *particleTexRow = new QWidget(appearanceGroup);
    auto *particleTexLayout = new QHBoxLayout(particleTexRow);
    particleTexLayout->setContentsMargins(0, 0, 0, 0);
    m_particleTextureEdit = new QLineEdit(particleTexRow);
    m_particleTextureEdit->setPlaceholderText(i18n("Project-relative path (empty = solid quad)"));
    auto *browseParticleTexBtn = new QToolButton(particleTexRow);
    browseParticleTexBtn->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseParticleTexBtn->setToolTip(i18n("Browse particle texture"));
    auto *clearParticleTexBtn = new QToolButton(particleTexRow);
    clearParticleTexBtn->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear")));
    clearParticleTexBtn->setToolTip(i18n("Clear texture"));
    particleTexLayout->addWidget(m_particleTextureEdit, 1);
    particleTexLayout->addWidget(browseParticleTexBtn);
    particleTexLayout->addWidget(clearParticleTexBtn);
    appearanceForm->addRow(i18n("Texture"), particleTexRow);
    particleOuterLayout->addWidget(appearanceGroup);

    componentsLayout->addWidget(m_particleGroup);

    connect(m_particlePreviewToggle, &QPushButton::toggled, this, &InspectorWidget::onParticlePreviewToggled);
    connect(particleRestartBtn, &QToolButton::clicked, this, &InspectorWidget::onParticlePreviewRestart);
    connect(particleBurstBtn, &QToolButton::clicked, this, &InspectorWidget::onParticlePreviewBurst);
    connect(particleStopBtn, &QToolButton::clicked, this, &InspectorWidget::onParticlePreviewClear);
    connect(browseParticleTexBtn, &QToolButton::clicked, this, &InspectorWidget::onBrowseParticleTexture);
    connect(clearParticleTexBtn, &QToolButton::clicked, this, &InspectorWidget::onClearParticleTexture);
    connect(m_particleTextureEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onParticleEmitterEdited);
    for (QCheckBox *box : {m_particleEmitting, m_particleOneShot, m_particleLocalSpace, m_particleAdditive}) {
        connect(box, &QCheckBox::toggled, this, &InspectorWidget::onParticleEmitterEdited);
    }
    for (QSpinBox *box : {m_particleMaxParticles, m_particleBurstCount, m_particleLayer}) {
        connect(box, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorWidget::onParticleEmitterEdited);
    }
    for (QDoubleSpinBox *box :
         {m_particleEmissionRate, m_particleLifetimeMin, m_particleLifetimeMax, m_particleOffsetX,   m_particleOffsetY,   m_particleAreaX,    m_particleAreaY,
          m_particleDirection,    m_particleSpread,      m_particleSpeedMin,    m_particleSpeedMax,  m_particleGravityX,  m_particleGravityY, m_particleDamping,
          m_particleRotationMin,  m_particleRotationMax, m_particleAngVelMin,   m_particleAngVelMax, m_particleSizeStart, m_particleSizeEnd}) {
        connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onParticleEmitterEdited);
    }
    connect(m_particleColorStart, &KColorButton::changed, this, &InspectorWidget::onParticleEmitterEdited);
    connect(m_particleColorEnd, &KColorButton::changed, this, &InspectorWidget::onParticleEmitterEdited);

    // script properties section
    m_scriptPropsGroup = new QGroupBox(i18n("Script Properties"), m_componentsContainer);
    auto *scriptPropsOuterLayout = new QVBoxLayout(m_scriptPropsGroup);
    m_scriptPropsWarning = new QWidget(m_scriptPropsGroup);
    auto *scriptWarnLayout = new QVBoxLayout(m_scriptPropsWarning);
    scriptWarnLayout->setContentsMargins(6, 6, 6, 6);
    m_scriptPropsWarningLabel = new QLabel(m_scriptPropsWarning);
    m_scriptPropsWarningLabel->setWordWrap(true);
    scriptWarnLayout->addWidget(m_scriptPropsWarningLabel);
    m_scriptPropsWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    scriptPropsOuterLayout->addWidget(m_scriptPropsWarning);

    m_scriptPropsForm = new QFormLayout();
    scriptPropsOuterLayout->addLayout(m_scriptPropsForm);

    m_scriptPropsUnusedContainer = new QWidget(m_scriptPropsGroup);
    auto *unusedLayout = new QVBoxLayout(m_scriptPropsUnusedContainer);
    unusedLayout->setContentsMargins(0, 4, 0, 0);
    unusedLayout->setSpacing(2);
    scriptPropsOuterLayout->addWidget(m_scriptPropsUnusedContainer);
    componentsLayout->addWidget(m_scriptPropsGroup);

    // signals section
    // point light 2d section
    m_pointLightGroup = new QGroupBox(i18n("Point Light 2D"), m_componentsContainer);
    auto *pointLightOuter = new QVBoxLayout(m_pointLightGroup);
    auto *pointLightHeader = new QHBoxLayout();
    auto *pointLightPresetBtn = new QToolButton(m_pointLightGroup);
    pointLightPresetBtn->setText(i18n("Presets"));
    pointLightPresetBtn->setIcon(QIcon::fromTheme(QStringLiteral("lightbulb")));
    pointLightPresetBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    pointLightPresetBtn->setPopupMode(QToolButton::InstantPopup);
    auto *pointLightPresetMenu = new QMenu(pointLightPresetBtn);
    connect(pointLightPresetMenu->addAction(i18n("Torch / Campfire")), &QAction::triggered, this, [this]() {
        onApplyPointLightPreset(0);
    });
    connect(pointLightPresetMenu->addAction(i18n("Lantern / Lamp")), &QAction::triggered, this, [this]() {
        onApplyPointLightPreset(1);
    });
    connect(pointLightPresetMenu->addAction(i18n("Flashlight")), &QAction::triggered, this, [this]() {
        onApplyPointLightPreset(2);
    });
    connect(pointLightPresetMenu->addAction(i18n("Neon Cyan Glow")), &QAction::triggered, this, [this]() {
        onApplyPointLightPreset(3);
    });
    connect(pointLightPresetMenu->addAction(i18n("Magic / Portal")), &QAction::triggered, this, [this]() {
        onApplyPointLightPreset(4);
    });
    connect(pointLightPresetMenu->addAction(i18n("Item Pickup")), &QAction::triggered, this, [this]() {
        onApplyPointLightPreset(5);
    });
    pointLightPresetBtn->setMenu(pointLightPresetMenu);
    pointLightHeader->addWidget(pointLightPresetBtn);
    pointLightHeader->addStretch();
    pointLightHeader->addWidget(makeRemoveButton(i18n("Remove Point Light 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::PointLight2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::PointLight2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::PointLight2DComponent>(m_scene,
                                                                                            m_entityId,
                                                                                            oldVal,
                                                                                            std::nullopt,
                                                                                            i18n("Remove Point Light 2D"),
                                                                                            [this](kaira::shared::EntityId targetId) {
                                                                                                refreshEntity(targetId);
                                                                                            }));
        } else {
            entity->removeComponent<kaira::shared::PointLight2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    pointLightOuter->addLayout(pointLightHeader);

    m_pointLightDisabledWarning = new QWidget(m_pointLightGroup);
    auto *plWarnLayout = new QVBoxLayout(m_pointLightDisabledWarning);
    plWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *plWarnLabel = new QLabel(i18n("Scene 2D lighting is disabled. Lights will not render until enabled."), m_pointLightDisabledWarning);
    plWarnLabel->setWordWrap(true);
    auto *plEnableBtn = new QPushButton(i18n("Enable Scene Lighting"), m_pointLightDisabledWarning);
    connect(plEnableBtn, &QPushButton::clicked, this, &InspectorWidget::onEnableSceneLighting);
    plWarnLayout->addWidget(plWarnLabel);
    plWarnLayout->addWidget(plEnableBtn);
    m_pointLightDisabledWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    pointLightOuter->addWidget(m_pointLightDisabledWarning);

    auto *plForm = new QFormLayout();
    pointLightOuter->addLayout(plForm);
    m_pointLightEnabled = new QCheckBox(i18n("Enabled"), m_pointLightGroup);
    plForm->addRow(QString(), m_pointLightEnabled);
    m_pointLightCastShadows = new QCheckBox(i18n("Cast Shadows"), m_pointLightGroup);
    plForm->addRow(QString(), m_pointLightCastShadows);
    m_pointLightColor = new KColorButton(Qt::white, m_pointLightGroup);
    plForm->addRow(i18n("Color"), m_pointLightColor);
    m_pointLightIntensity = createSpinBox(1.0, 0.1);
    m_pointLightIntensity->setRange(0.0, 20.0);
    plForm->addRow(i18n("Intensity"), m_pointLightIntensity);
    m_pointLightRadius = createSpinBox(5.0, 0.25);
    m_pointLightRadius->setRange(0.01, 1000.0);
    plForm->addRow(i18n("Radius"), m_pointLightRadius);
    m_pointLightFalloff = createSpinBox(1.0, 0.1);
    m_pointLightFalloff->setRange(0.05, 10.0);
    plForm->addRow(i18n("Falloff"), m_pointLightFalloff);
    componentsLayout->addWidget(m_pointLightGroup);

    // directional light 2d section
    m_dirLightGroup = new QGroupBox(i18n("Directional Light 2D"), m_componentsContainer);
    auto *dirLightOuter = new QVBoxLayout(m_dirLightGroup);
    auto *dirLightHeader = new QHBoxLayout();
    auto *dirLightPresetBtn = new QToolButton(m_dirLightGroup);
    dirLightPresetBtn->setText(i18n("Presets"));
    dirLightPresetBtn->setIcon(QIcon::fromTheme(QStringLiteral("weather-clear")));
    dirLightPresetBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    dirLightPresetBtn->setPopupMode(QToolButton::InstantPopup);
    auto *dirLightPresetMenu = new QMenu(dirLightPresetBtn);
    connect(dirLightPresetMenu->addAction(i18n("Sunlight")), &QAction::triggered, this, [this]() {
        onApplyDirectionalLightPreset(0);
    });
    connect(dirLightPresetMenu->addAction(i18n("Moonlight")), &QAction::triggered, this, [this]() {
        onApplyDirectionalLightPreset(1);
    });
    connect(dirLightPresetMenu->addAction(i18n("Sunset")), &QAction::triggered, this, [this]() {
        onApplyDirectionalLightPreset(2);
    });
    connect(dirLightPresetMenu->addAction(i18n("Overcast")), &QAction::triggered, this, [this]() {
        onApplyDirectionalLightPreset(3);
    });
    dirLightPresetBtn->setMenu(dirLightPresetMenu);
    dirLightHeader->addWidget(dirLightPresetBtn);
    dirLightHeader->addStretch();
    dirLightHeader->addWidget(makeRemoveButton(i18n("Remove Directional Light 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::DirectionalLight2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::DirectionalLight2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::DirectionalLight2DComponent>(m_scene,
                                                                                                  m_entityId,
                                                                                                  oldVal,
                                                                                                  std::nullopt,
                                                                                                  i18n("Remove Directional Light 2D"),
                                                                                                  [this](kaira::shared::EntityId targetId) {
                                                                                                      refreshEntity(targetId);
                                                                                                  }));
        } else {
            entity->removeComponent<kaira::shared::DirectionalLight2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    dirLightOuter->addLayout(dirLightHeader);

    m_dirLightDisabledWarning = new QWidget(m_dirLightGroup);
    auto *dlWarnLayout = new QVBoxLayout(m_dirLightDisabledWarning);
    dlWarnLayout->setContentsMargins(6, 6, 6, 6);
    auto *dlWarnLabel = new QLabel(i18n("Scene 2D lighting is disabled. Lights will not render until enabled."), m_dirLightDisabledWarning);
    dlWarnLabel->setWordWrap(true);
    auto *dlEnableBtn = new QPushButton(i18n("Enable Scene Lighting"), m_dirLightDisabledWarning);
    connect(dlEnableBtn, &QPushButton::clicked, this, &InspectorWidget::onEnableSceneLighting);
    dlWarnLayout->addWidget(dlWarnLabel);
    dlWarnLayout->addWidget(dlEnableBtn);
    m_dirLightDisabledWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    dirLightOuter->addWidget(m_dirLightDisabledWarning);

    auto *dlForm = new QFormLayout();
    dirLightOuter->addLayout(dlForm);
    m_dirLightEnabled = new QCheckBox(i18n("Enabled"), m_dirLightGroup);
    dlForm->addRow(QString(), m_dirLightEnabled);
    m_dirLightColor = new KColorButton(Qt::white, m_dirLightGroup);
    dlForm->addRow(i18n("Color"), m_dirLightColor);
    m_dirLightIntensity = createSpinBox(1.0, 0.1);
    m_dirLightIntensity->setRange(0.0, 20.0);
    dlForm->addRow(i18n("Intensity"), m_dirLightIntensity);
    componentsLayout->addWidget(m_dirLightGroup);

    // light occluder 2d section
    m_occluderGroup = new QGroupBox(i18n("Light Occluder 2D"), m_componentsContainer);
    auto *occluderOuter = new QVBoxLayout(m_occluderGroup);
    auto *occluderHeader = new QHBoxLayout();
    m_occluderMatchColliderBtn = new QPushButton(i18n("Match Collider"), m_occluderGroup);
    m_occluderMatchColliderBtn->setToolTip(i18n("Copy shape, offset, and size/radius from sibling Collider 2D"));
    m_occluderMatchSpriteBtn = new QPushButton(i18n("Match Sprite"), m_occluderGroup);
    m_occluderMatchSpriteBtn->setToolTip(i18n("Set Box size from sibling Sprite"));
    occluderHeader->addWidget(m_occluderMatchColliderBtn);
    occluderHeader->addWidget(m_occluderMatchSpriteBtn);
    occluderHeader->addStretch();
    occluderHeader->addWidget(makeRemoveButton(i18n("Remove Light Occluder 2D"), [this]() {
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        auto *entity = m_scene->findEntity(m_entityId);
        if (!entity) {
            return;
        }
        const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
        if (!existing) {
            return;
        }
        const kaira::shared::LightOccluder2DComponent oldVal = *existing;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new SetComponentCommand<kaira::shared::LightOccluder2DComponent>(m_scene,
                                                                                               m_entityId,
                                                                                               oldVal,
                                                                                               std::nullopt,
                                                                                               i18n("Remove Light Occluder 2D"),
                                                                                               [this](kaira::shared::EntityId targetId) {
                                                                                                   refreshEntity(targetId);
                                                                                               }));
        } else {
            entity->removeComponent<kaira::shared::LightOccluder2DComponent>();
            refreshEntity(m_entityId);
            Q_EMIT sceneModified();
        }
    }));
    occluderOuter->addLayout(occluderHeader);

    auto *occForm = new QFormLayout();
    occluderOuter->addLayout(occForm);
    m_occluderEnabled = new QCheckBox(i18n("Enabled"), m_occluderGroup);
    occForm->addRow(QString(), m_occluderEnabled);
    m_occluderShape = new QComboBox(m_occluderGroup);
    m_occluderShape->addItem(i18n("Box"), static_cast<int>(kaira::shared::LightOccluder2DShape::Box));
    m_occluderShape->addItem(i18n("Circle"), static_cast<int>(kaira::shared::LightOccluder2DShape::Circle));
    m_occluderShape->addItem(i18n("Polygon"), static_cast<int>(kaira::shared::LightOccluder2DShape::Polygon));
    occForm->addRow(i18n("Shape"), m_occluderShape);
    occForm->addRow(i18n("Offset"), makeVec2Row(m_occluderOffsetX, m_occluderOffsetY, 0.0, 0.1));
    m_occluderSizeRow = makeVec2Row(m_occluderSizeX, m_occluderSizeY, 1.0, 0.1);
    occForm->addRow(i18n("Size"), m_occluderSizeRow);
    m_occluderRadius = createSpinBox(0.5, 0.1);
    m_occluderRadius->setRange(0.01, 1000.0);
    occForm->addRow(i18n("Radius"), m_occluderRadius);
    m_occluderClosed = new QCheckBox(i18n("Closed Loop"), m_occluderGroup);
    occForm->addRow(QString(), m_occluderClosed);

    m_occluderPolygonContainer = new QWidget(m_occluderGroup);
    auto *polyLayout = new QVBoxLayout(m_occluderPolygonContainer);
    polyLayout->setContentsMargins(0, 4, 0, 0);
    auto *polyHeader = new QHBoxLayout();
    auto *addVertBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Vertex"), m_occluderPolygonContainer);
    auto *resetSquareBtn = new QPushButton(i18n("Square"), m_occluderPolygonContainer);
    auto *reverseWindingBtn = new QPushButton(i18n("Reverse"), m_occluderPolygonContainer);
    polyHeader->addWidget(addVertBtn);
    polyHeader->addWidget(resetSquareBtn);
    polyHeader->addWidget(reverseWindingBtn);
    polyLayout->addLayout(polyHeader);
    auto *vertsListWidget = new QWidget(m_occluderPolygonContainer);
    m_occluderVerticesLayout = new QVBoxLayout(vertsListWidget);
    m_occluderVerticesLayout->setContentsMargins(0, 2, 0, 0);
    m_occluderVerticesLayout->setSpacing(2);
    polyLayout->addWidget(vertsListWidget);
    occluderOuter->addWidget(m_occluderPolygonContainer);
    componentsLayout->addWidget(m_occluderGroup);

    connect(m_occluderMatchColliderBtn, &QPushButton::clicked, this, &InspectorWidget::onMatchOccluderToCollider);
    connect(m_occluderMatchSpriteBtn, &QPushButton::clicked, this, &InspectorWidget::onMatchOccluderToSprite);
    connect(addVertBtn, &QPushButton::clicked, this, &InspectorWidget::onAddOccluderVertex);
    connect(resetSquareBtn, &QPushButton::clicked, this, &InspectorWidget::onResetOccluderSquare);
    connect(reverseWindingBtn, &QPushButton::clicked, this, &InspectorWidget::onReverseOccluderWinding);

    // signals section
    m_signalsGroup = new QGroupBox(i18n("Signals"), m_componentsContainer);
    auto *signalsOuterLayout = new QVBoxLayout(m_signalsGroup);
    m_signalsListContainer = new QWidget(m_signalsGroup);
    auto *signalsListLayout = new QVBoxLayout(m_signalsListContainer);
    signalsListLayout->setContentsMargins(0, 0, 0, 0);
    signalsListLayout->setSpacing(2);
    signalsOuterLayout->addWidget(m_signalsListContainer);

    auto *connectSignalButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Connect Signal..."), m_signalsGroup);
    connect(connectSignalButton, &QPushButton::clicked, this, &InspectorWidget::onConnectSignal);
    signalsOuterLayout->addWidget(connectSignalButton);
    componentsLayout->addWidget(m_signalsGroup);

    m_addComponentButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Component"), m_componentsContainer);
    auto *addComponentMenu = new QMenu(m_addComponentButton);
    addComponentMenu->setToolTipsVisible(true);
    connect(addComponentMenu, &QMenu::aboutToShow, this, [this, addComponentMenu]() {
        populateAddComponentMenu(addComponentMenu);
    });
    m_addComponentButton->setMenu(addComponentMenu);
    componentsLayout->addWidget(m_addComponentButton);

    m_scriptWatcher = new QFileSystemWatcher(this);
    connect(m_scriptWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &changedPath) {
        if (!changedPath.isEmpty() && QFileInfo::exists(changedPath) && !m_scriptWatcher->files().contains(changedPath)) {
            m_scriptWatcher->addPath(changedPath);
        }
        if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
            refreshEntity(m_entityId);
        }
    });

    contentLayout->addWidget(m_componentsContainer);
    contentLayout->addStretch();

    scrollArea->setWidget(scrollContent);
    rootLayout->addWidget(scrollArea);

    connect(m_areaMonitoring, &QCheckBox::toggled, this, &InspectorWidget::onAreaEdited);
    connect(m_areaMonitorable, &QCheckBox::toggled, this, &InspectorWidget::onAreaEdited);

    connect(m_cbMotionMode, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbUpX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbUpY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbFloorMaxAngle, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbFloorSnapLength, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbWallMinSlideAngle, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbSafeMargin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbFloorStopOnSlope, &QCheckBox::toggled, this, &InspectorWidget::onCharacterBodyEdited);
    connect(m_cbSlideOnCeiling, &QCheckBox::toggled, this, &InspectorWidget::onCharacterBodyEdited);

    connect(m_sbFriction, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onStaticBodyEdited);
    connect(m_sbRestitution, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onStaticBodyEdited);
    connect(m_sbConstLinX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onStaticBodyEdited);
    connect(m_sbConstLinY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onStaticBodyEdited);
    connect(m_sbConstAng, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onStaticBodyEdited);

    connect(m_abFriction, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onAnimatableBodyEdited);
    connect(m_abRestitution, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onAnimatableBodyEdited);
    connect(m_abSyncToPhysics, &QCheckBox::toggled, this, &InspectorWidget::onAnimatableBodyEdited);

    connect(m_rbGravityScale, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbMass, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbLinearDamping, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbAngularDamping, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbFriction, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbRestitution, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbInertia, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbFixedRotation, &QCheckBox::toggled, this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbCanSleep, &QCheckBox::toggled, this, &InspectorWidget::onRigidBodyEdited);
    connect(m_rbContinuousCollision, &QCheckBox::toggled, this, &InspectorWidget::onRigidBodyEdited);

    connect(m_audioPathEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onAudioSourceEdited);
    connect(browseAudioButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseAudio);
    connect(m_audioVolume, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onAudioSourceEdited);
    connect(m_audioPitch, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onAudioSourceEdited);
    connect(m_audioLoop, &QCheckBox::toggled, this, &InspectorWidget::onAudioSourceEdited);
    connect(m_sceneInstancePathEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onSceneInstanceEdited);
    connect(browseSceneButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseSceneInstance);
    connect(openSceneButton, &QToolButton::clicked, this, &InspectorWidget::onOpenSceneInstance);
    connect(m_audioPlayOnStart, &QCheckBox::toggled, this, &InspectorWidget::onAudioSourceEdited);

    connect(m_tilemapPathEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onTilemapEdited);
    connect(browseTilemapButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseTilemap);
    connect(openTilemapButton, &QToolButton::clicked, this, &InspectorWidget::onOpenTilemapInTiled);
    connect(m_tilemapPixelsPerUnit, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapBaseLayer, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapGenerateCollision, &QCheckBox::toggled, this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapVisible, &QCheckBox::toggled, this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapTintR, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapTintG, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapTintB, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapTintA, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTilemapEdited);
    connect(m_tilemapTextureFilter, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onTilemapEdited);

    connect(m_spriteTextureEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onSpriteEdited);
    connect(browseTexButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseTexture);
    connect(m_spriteColorR, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteColorG, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteColorB, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteColorA, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteSizeX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteSizeY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteLayer, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteFlipX, &QCheckBox::toggled, this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteFlipY, &QCheckBox::toggled, this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteVisible, &QCheckBox::toggled, this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteUseAtlas, &QCheckBox::toggled, this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteAtlasX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteAtlasY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteAtlasW, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteAtlasH, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSpriteEdited);
    connect(m_spriteSelectAtlasBtn, &QPushButton::clicked, this, &InspectorWidget::onSelectAtlasRegion);
    connect(m_spriteShaderEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onSpriteEdited);
    connect(browseShaderButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseShader);
    connect(clearShaderButton, &QToolButton::clicked, this, &InspectorWidget::onClearShader);
    connect(addShaderParamButton, &QPushButton::clicked, this, &InspectorWidget::onAddShaderParam);

    connect(m_animColumns, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorWidget::onAnimatedSpriteEdited);
    connect(m_animRows, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorWidget::onAnimatedSpriteEdited);
    connect(m_animAutoplay, &QCheckBox::toggled, this, &InspectorWidget::onAnimatedSpriteEdited);
    connect(m_animDefaultClip, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onAnimatedSpriteEdited);
    connect(addClipButton, &QPushButton::clicked, this, &InspectorWidget::onAddAnimationClip);
    connect(m_animPreviewPlayButton, &QPushButton::clicked, this, &InspectorWidget::onPreviewPlayPause);
    connect(m_animPreviewStopButton, &QPushButton::clicked, this, &InspectorWidget::onPreviewStop);

    connect(m_sceneLightingEnabled, &QCheckBox::toggled, this, &InspectorWidget::onSceneLightingEdited);
    connect(m_sceneAmbientColor, &KColorButton::changed, this, &InspectorWidget::onSceneLightingEdited);
    connect(m_sceneAmbientIntensity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onSceneLightingEdited);
    connect(m_sceneLightingQuality, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onSceneLightingEdited);

    connect(m_pointLightEnabled, &QCheckBox::toggled, this, &InspectorWidget::onPointLightEdited);
    connect(m_pointLightCastShadows, &QCheckBox::toggled, this, &InspectorWidget::onPointLightEdited);
    connect(m_pointLightColor, &KColorButton::changed, this, &InspectorWidget::onPointLightEdited);
    connect(m_pointLightIntensity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onPointLightEdited);
    connect(m_pointLightRadius, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onPointLightEdited);
    connect(m_pointLightFalloff, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onPointLightEdited);

    connect(m_dirLightEnabled, &QCheckBox::toggled, this, &InspectorWidget::onDirectionalLightEdited);
    connect(m_dirLightColor, &KColorButton::changed, this, &InspectorWidget::onDirectionalLightEdited);
    connect(m_dirLightIntensity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onDirectionalLightEdited);

    connect(m_occluderEnabled, &QCheckBox::toggled, this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderShape, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderOffsetX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderOffsetY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderSizeX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderSizeY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderRadius, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onLightOccluderEdited);
    connect(m_occluderClosed, &QCheckBox::toggled, this, &InspectorWidget::onLightOccluderEdited);
    connect(m_animPreviewTimer, &QTimer::timeout, this, &InspectorWidget::onPreviewTick);
    connect(m_animPreviewClip, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        if (m_updating || m_scene == nullptr) {
            return;
        }
        const auto *entity = m_scene->findEntity(m_entityId);
        const auto *anim = entity ? entity->getComponent<kaira::shared::AnimatedSprite2DComponent>() : nullptr;
        if (anim == nullptr) {
            return;
        }
        const QString selectedName = m_animPreviewClip->currentData().toString();
        for (const auto &clip : anim->clips) {
            if (QString::fromStdString(clip.name) == selectedName) {
                m_animPreviewFrame = clip.startFrame;
                if (m_animPreviewPlaying && clip.fps > 0.0f) {
                    m_animPreviewTimer->setInterval(std::max(16, static_cast<int>(std::lround(1000.0 / static_cast<double>(clip.fps)))));
                }
                updatePreviewFrame();
                return;
            }
        }
    });

    connect(m_camZoom, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camNear, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camFar, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camPrimary, &QCheckBox::toggled, this, &InspectorWidget::onCameraEdited);
    connect(m_camIgnoreRotation, &QCheckBox::toggled, this, &InspectorWidget::onCameraEdited);
    connect(m_camFollowTarget, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camSmoothingEnabled, &QCheckBox::toggled, this, [this](bool checked) {
        m_camSmoothingSpeed->setEnabled(checked);
        onCameraEdited();
    });
    connect(m_camSmoothingSpeed, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camFollowOffsetX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camFollowOffsetY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camLimitsEnabled, &QCheckBox::toggled, this, [this](bool checked) {
        m_camLimitLeft->setEnabled(checked);
        m_camLimitRight->setEnabled(checked);
        m_camLimitBottom->setEnabled(checked);
        m_camLimitTop->setEnabled(checked);
        onCameraEdited();
    });
    connect(m_camLimitLeft, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camLimitRight, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camLimitBottom, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camLimitTop, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camShakeMaxOffset, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camShakeMaxRotation, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);
    connect(m_camShakeDecay, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onCameraEdited);

    connect(m_colShape, qOverload<int>(&QComboBox::currentIndexChanged), this, &InspectorWidget::onColliderEdited);
    connect(m_colOffsetX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onColliderEdited);
    connect(m_colOffsetY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onColliderEdited);
    connect(m_colSizeX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onColliderEdited);
    connect(m_colSizeY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onColliderEdited);
    connect(m_colRadius, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onColliderEdited);
    connect(m_colIsTrigger, &QCheckBox::toggled, this, &InspectorWidget::onColliderEdited);
    connect(m_colUseDebugColor, &QCheckBox::toggled, this, [this](bool checked) {
        m_colDebugColor->setEnabled(checked);
        onColliderEdited();
    });
    connect(m_colDebugColor, &KColorButton::changed, this, [this]() {
        onColliderEdited();
    });

    connect(m_nameEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onNameEdited);
    connect(m_scriptEdit, &QLineEdit::editingFinished, this, &InspectorWidget::onScriptEdited);
    connect(browseButton, &QToolButton::clicked, this, &InspectorWidget::onBrowseScript);
    connect(openButton, &QToolButton::clicked, this, &InspectorWidget::onOpenScript);
    connect(clearButton, &QToolButton::clicked, this, &InspectorWidget::onClearScript);

    const auto connectSpin = [this](QDoubleSpinBox *box) {
        connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTransformEdited);
    };
    connectSpin(m_posX);
    connectSpin(m_posY);
    connectSpin(m_rot);
    connectSpin(m_scaleX);
    connectSpin(m_scaleY);

    applyMode(Mode::None);
}

QDoubleSpinBox *InspectorWidget::createSpinBox(double value, double step)
{
    auto *box = new QDoubleSpinBox(m_editorContainer);
    box->setRange(-100000.0, 100000.0);
    box->setDecimals(3);
    box->setSingleStep(step);
    box->setValue(value);
    return box;
}

void InspectorWidget::applyMode(Mode mode)
{
    m_mode = mode;
    const bool visible = mode != Mode::None;
    m_emptyLabel->setVisible(!visible);
    m_editorContainer->setVisible(visible);
    m_sceneLightingGroup->setVisible(mode == Mode::Scene);
    m_componentsContainer->setVisible(mode == Mode::Entity);

    if (!visible) {
        return;
    }

    const bool isEntity = mode == Mode::Entity;
    const bool isScene = mode == Mode::Scene;
    m_form->setRowVisible(m_idLabel, isEntity);
    m_form->setRowVisible(m_parentLabel, isEntity);
    m_form->setRowVisible(m_posRow, isEntity);
    m_form->setRowVisible(m_rot, isEntity);
    m_form->setRowVisible(m_scaleRow, isEntity);
    m_form->setRowVisible(m_scriptRow, isEntity);
    m_form->setRowVisible(m_entityCountLabel, isScene);
}

void InspectorWidget::setProjectRoot(const QString &path)
{
    m_projectRoot = path;
}

void InspectorWidget::setEntity(kaira::shared::EntityId id)
{
    if (m_entityId != id) {
        stopParticlePreview();
    }
    m_entityId = id;
    if (m_scene == nullptr || id == kaira::shared::kInvalidEntityId) {
        applyMode(Mode::None);
        return;
    }

    const auto *entity = m_scene->findEntity(id);
    if (entity == nullptr) {
        m_entityId = kaira::shared::kInvalidEntityId;
        applyMode(Mode::None);
        return;
    }

    m_updating = true;
    m_nameEdit->setText(QString::fromStdString(entity->name));
    m_idLabel->setText(QString::number(entity->id));

    if (entity->parent == kaira::shared::kInvalidEntityId) {
        m_parentLabel->setText(i18n("None"));
    } else if (const auto *parent = m_scene->findEntity(entity->parent)) {
        m_parentLabel->setText(QString::fromStdString(parent->name));
    } else {
        m_parentLabel->setText(i18n("None"));
    }

    const auto &p = entity->transform.position;
    m_posX->setValue(p.x);
    m_posY->setValue(p.y);

    m_rot->setValue(glm::degrees(entity->transform.rotation));

    const auto &s = entity->transform.scale;
    m_scaleX->setValue(s.x);
    m_scaleY->setValue(s.y);

    const auto *script = entity->getComponent<kaira::shared::ScriptComponent>();
    m_scriptEdit->setText(script ? QString::fromStdString(script->scriptPath) : QString());

    updateComponentSections(entity);
    m_updating = false;

    applyMode(Mode::Entity);
}

template<typename T>
void InspectorWidget::addComponentToSelected(const QString &label)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr || entity->hasComponent<T>()) {
        return;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<T>(m_scene, m_entityId, std::nullopt, T{}, i18n("Add %1", label), [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
        }));
    } else {
        entity->setComponent(T{});
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::populateAddComponentMenu(QMenu *menu)
{
    menu->clear();
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    const auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    auto addAction = [this, menu, entity]<typename T>(const QString &label) {
        QAction *action = menu->addAction(label);
        if (entity->hasComponent<T>()) {
            action->setEnabled(false);
            action->setToolTip(i18n("Already attached to this node"));
            return;
        }
        connect(action, &QAction::triggered, this, [this, label]() {
            addComponentToSelected<T>(label);
        });
    };

    const bool entityHasBody = hasPhysicsBody(*entity);
    auto addBodyAction = [this, menu, entity, entityHasBody]<typename T>(const QString &label) {
        QAction *action = menu->addAction(label);
        if (entity->hasComponent<T>()) {
            action->setEnabled(false);
            action->setToolTip(i18n("Already attached to this node"));
            return;
        }
        if (entityHasBody) {
            action->setEnabled(false);
            action->setToolTip(i18n("Only one physics body type can be attached per node"));
            return;
        }
        connect(action, &QAction::triggered, this, [this, label]() {
            addComponentToSelected<T>(label);
        });
    };

    addAction.template operator()<kaira::shared::SpriteComponent>(i18n("Sprite"));
    addAction.template operator()<kaira::shared::AnimatedSprite2DComponent>(i18n("Animated Sprite 2D"));
    addAction.template operator()<kaira::shared::AnimationPlayerComponent>(i18n("Animation Player"));
    addAction.template operator()<kaira::shared::Camera2DComponent>(i18n("Camera 2D"));
    addAction.template operator()<kaira::shared::AudioSourceComponent>(i18n("Audio Source"));
    addAction.template operator()<kaira::shared::TilemapComponent>(i18n("Tilemap"));
    addAction.template operator()<kaira::shared::ParticleEmitter2DComponent>(i18n("Particle Emitter 2D"));

    menu->addSeparator();

    addAction.template operator()<kaira::shared::PointLight2DComponent>(i18n("Point Light 2D"));
    addAction.template operator()<kaira::shared::DirectionalLight2DComponent>(i18n("Directional Light 2D"));
    addAction.template operator()<kaira::shared::LightOccluder2DComponent>(i18n("Light Occluder 2D"));

    menu->addSeparator();

    addAction.template operator()<kaira::shared::Collider2DComponent>(i18n("Collider 2D"));
    addBodyAction.template operator()<kaira::shared::Area2DComponent>(i18n("Area 2D"));
    addBodyAction.template operator()<kaira::shared::CharacterBody2DComponent>(i18n("Character Body 2D"));
    addBodyAction.template operator()<kaira::shared::StaticBody2DComponent>(i18n("Static Body 2D"));
    addBodyAction.template operator()<kaira::shared::AnimatableBody2DComponent>(i18n("Animatable Body 2D"));
    addBodyAction.template operator()<kaira::shared::RigidBody2DComponent>(i18n("Rigid Body 2D"));

    menu->addSeparator();

    addAction.template operator()<kaira::shared::SceneInstanceComponent>(i18n("Scene Instance"));
    QAction *scriptAction = menu->addAction(i18n("Script"));
    if (const auto *existingScript = entity->getComponent<kaira::shared::ScriptComponent>(); existingScript != nullptr && !existingScript->scriptPath.empty()) {
        scriptAction->setEnabled(false);
        scriptAction->setToolTip(i18n("Already attached to this node"));
    } else {
        connect(scriptAction, &QAction::triggered, this, &InspectorWidget::onBrowseScript);
    }
}

void InspectorWidget::updateComponentSections(const kaira::shared::Entity *entity)
{
    if (entity == nullptr) {
        stopPreviewTimer();
        m_spriteGroup->setVisible(false);
        m_animSpriteGroup->setVisible(false);
        m_animPlayerGroup->setVisible(false);
        m_cameraGroup->setVisible(false);
        m_colliderGroup->setVisible(false);
        m_areaGroup->setVisible(false);
        m_characterBodyGroup->setVisible(false);
        m_staticBodyGroup->setVisible(false);
        m_animatableBodyGroup->setVisible(false);
        m_rigidBodyGroup->setVisible(false);
        m_audioSourceGroup->setVisible(false);
        m_sceneInstanceGroup->setVisible(false);
        m_tilemapGroup->setVisible(false);
        m_scriptPropsGroup->setVisible(false);
        m_signalsGroup->setVisible(false);
        setWatchedFiles({});
        return;
    }

    const auto *sprite = entity->getComponent<kaira::shared::SpriteComponent>();
    m_spriteGroup->setVisible(sprite != nullptr);
    if (sprite != nullptr) {
        m_spriteTextureEdit->setText(QString::fromStdString(sprite->texturePath));
        m_spriteColorR->setValue(sprite->color.x);
        m_spriteColorG->setValue(sprite->color.y);
        m_spriteColorB->setValue(sprite->color.z);
        m_spriteColorA->setValue(sprite->color.w);
        m_spriteSizeX->setValue(sprite->size.x);
        m_spriteSizeY->setValue(sprite->size.y);
        m_spriteLayer->setValue(sprite->layer);
        m_spriteFlipX->setChecked(sprite->flipX);
        m_spriteFlipY->setChecked(sprite->flipY);
        m_spriteVisible->setChecked(sprite->visible);
        m_spriteUseAtlas->setChecked(sprite->useAtlas);
        m_spriteAtlasX->setValue(sprite->atlasRegion.x);
        m_spriteAtlasY->setValue(sprite->atlasRegion.y);
        m_spriteAtlasW->setValue(sprite->atlasRegion.width);
        m_spriteAtlasH->setValue(sprite->atlasRegion.height);
        m_spriteAtlasRow->setVisible(sprite->useAtlas);
        m_spriteShaderEdit->setText(QString::fromStdString(sprite->shaderPath));
        rebuildShaderParamsList(*sprite);
    }

    updateAnimatedSpriteSection(entity);
    updateAnimationPlayerSection(entity);

    const auto *camera = entity->getComponent<kaira::shared::Camera2DComponent>();
    m_cameraGroup->setVisible(camera != nullptr);
    if (camera != nullptr) {
        m_camZoom->setValue(camera->zoom);
        m_camNear->setValue(camera->nearPlane);
        m_camFar->setValue(camera->farPlane);
        m_camPrimary->setChecked(camera->primary);
        m_camIgnoreRotation->setChecked(camera->ignoreRotation);
        m_camFollowTarget->clear();
        m_camFollowTarget->addItem(i18n("(None)"), QVariant::fromValue<qulonglong>(kaira::shared::kInvalidEntityId));
        for (const auto &candidate : m_scene->entities) {
            if (candidate.id == m_entityId) {
                continue;
            }
            const QString label = i18n("%1 (#%2)", QString::fromStdString(candidate.name), candidate.id);
            m_camFollowTarget->addItem(label, QVariant::fromValue<qulonglong>(candidate.id));
        }
        const int targetIdx = m_camFollowTarget->findData(QVariant::fromValue<qulonglong>(camera->followTarget));
        m_camFollowTarget->setCurrentIndex(targetIdx >= 0 ? targetIdx : 0);
        m_camSmoothingEnabled->setChecked(camera->positionSmoothingEnabled);
        m_camSmoothingSpeed->setValue(camera->positionSmoothingSpeed);
        m_camSmoothingSpeed->setEnabled(camera->positionSmoothingEnabled);
        m_camFollowOffsetX->setValue(camera->followOffset.x);
        m_camFollowOffsetY->setValue(camera->followOffset.y);
        m_camLimitsEnabled->setChecked(camera->limitsEnabled);
        m_camLimitLeft->setValue(camera->limitLeft);
        m_camLimitRight->setValue(camera->limitRight);
        m_camLimitBottom->setValue(camera->limitBottom);
        m_camLimitTop->setValue(camera->limitTop);
        m_camLimitLeft->setEnabled(camera->limitsEnabled);
        m_camLimitRight->setEnabled(camera->limitsEnabled);
        m_camLimitBottom->setEnabled(camera->limitsEnabled);
        m_camLimitTop->setEnabled(camera->limitsEnabled);
        m_camShakeMaxOffset->setValue(camera->shakeMaxOffset);
        m_camShakeMaxRotation->setValue(camera->shakeMaxRotation);
        m_camShakeDecay->setValue(camera->shakeDecay);
    }

    const auto *collider = entity->getComponent<kaira::shared::Collider2DComponent>();
    m_colliderGroup->setVisible(collider != nullptr);
    if (collider != nullptr) {
        const int shapeIdx = m_colShape->findData(static_cast<int>(collider->shape));
        if (shapeIdx >= 0) {
            m_colShape->setCurrentIndex(shapeIdx);
        }
        m_colOffsetX->setValue(collider->offset.x);
        m_colOffsetY->setValue(collider->offset.y);
        m_colSizeX->setValue(collider->size.x);
        m_colSizeY->setValue(collider->size.y);
        m_colRadius->setValue(collider->radius);
        m_colIsTrigger->setChecked(collider->isTrigger);
        m_colUseDebugColor->setChecked(collider->hasDebugColor);
        m_colDebugColor->setEnabled(collider->hasDebugColor);
        m_colDebugColor->setColor(QColor::fromRgbF(collider->debugColor.r, collider->debugColor.g, collider->debugColor.b, collider->debugColor.a));

        bool hasParentBody = false;
        if (entity->parent != kaira::shared::kInvalidEntityId) {
            if (const auto *parent = m_scene->findEntity(entity->parent)) {
                hasParentBody = hasPhysicsBody(*parent);
            }
        }
        m_colNoBodyWarning->setVisible(!hasPhysicsBody(*entity) && !hasParentBody);
    }

    bool hasChildCollider = false;
    for (const auto &candidate : m_scene->entities) {
        if (candidate.parent == m_entityId && candidate.getComponent<kaira::shared::Collider2DComponent>() != nullptr) {
            hasChildCollider = true;
            break;
        }
    }

    const auto *area = entity->getComponent<kaira::shared::Area2DComponent>();
    m_areaGroup->setVisible(area != nullptr);
    if (area != nullptr) {
        m_areaMonitoring->setChecked(area->monitoring);
        m_areaMonitorable->setChecked(area->monitorable);
        m_areaNoColliderWarning->setVisible(collider == nullptr && !hasChildCollider);
    }

    const auto *cb = entity->getComponent<kaira::shared::CharacterBody2DComponent>();
    m_characterBodyGroup->setVisible(cb != nullptr);
    if (cb != nullptr) {
        const int modeIdx = m_cbMotionMode->findData(static_cast<int>(cb->motionMode));
        if (modeIdx >= 0) {
            m_cbMotionMode->setCurrentIndex(modeIdx);
        }
        m_cbUpX->setValue(cb->upDirection.x);
        m_cbUpY->setValue(cb->upDirection.y);
        m_cbFloorMaxAngle->setValue(cb->floorMaxAngle);
        m_cbFloorSnapLength->setValue(cb->floorSnapLength);
        m_cbWallMinSlideAngle->setValue(cb->wallMinSlideAngle);
        m_cbSafeMargin->setValue(cb->safeMargin);
        m_cbFloorStopOnSlope->setChecked(cb->floorStopOnSlope);
        m_cbSlideOnCeiling->setChecked(cb->slideOnCeiling);
        m_cbNoColliderWarning->setVisible(collider == nullptr && !hasChildCollider);
    }

    const auto *sb = entity->getComponent<kaira::shared::StaticBody2DComponent>();
    m_staticBodyGroup->setVisible(sb != nullptr);
    if (sb != nullptr) {
        m_sbFriction->setValue(sb->friction);
        m_sbRestitution->setValue(sb->restitution);
        m_sbConstLinX->setValue(sb->constantLinearVelocity.x);
        m_sbConstLinY->setValue(sb->constantLinearVelocity.y);
        m_sbConstAng->setValue(sb->constantAngularVelocity);
        m_sbNoColliderWarning->setVisible(collider == nullptr && !hasChildCollider);
    }

    const auto *ab = entity->getComponent<kaira::shared::AnimatableBody2DComponent>();
    m_animatableBodyGroup->setVisible(ab != nullptr);
    if (ab != nullptr) {
        m_abFriction->setValue(ab->friction);
        m_abRestitution->setValue(ab->restitution);
        m_abSyncToPhysics->setChecked(ab->syncToPhysics);
        m_abNoColliderWarning->setVisible(collider == nullptr && !hasChildCollider);
    }

    const auto *rb = entity->getComponent<kaira::shared::RigidBody2DComponent>();
    m_rigidBodyGroup->setVisible(rb != nullptr);
    if (rb != nullptr) {
        m_rbGravityScale->setValue(rb->gravityScale);
        m_rbMass->setValue(rb->mass);
        m_rbLinearDamping->setValue(rb->linearDamping);
        m_rbAngularDamping->setValue(rb->angularDamping);
        m_rbFriction->setValue(rb->friction);
        m_rbRestitution->setValue(rb->restitution);
        m_rbInertia->setValue(rb->inertia);
        m_rbFixedRotation->setChecked(rb->fixedRotation);
        m_rbCanSleep->setChecked(rb->canSleep);
        m_rbContinuousCollision->setChecked(rb->continuousCollision);
        m_rbNoColliderWarning->setVisible(collider == nullptr && !hasChildCollider);
    }

    const auto *audio = entity->getComponent<kaira::shared::AudioSourceComponent>();
    m_audioSourceGroup->setVisible(audio != nullptr);
    if (audio != nullptr) {
        m_audioPathEdit->setText(QString::fromStdString(audio->audioPath));
        m_audioVolume->setValue(audio->volume);
        m_audioPitch->setValue(audio->pitch);
        m_audioLoop->setChecked(audio->loop);
        m_audioPlayOnStart->setChecked(audio->playOnStart);
    }

    const auto *script = entity->getComponent<kaira::shared::ScriptComponent>();
    updateScriptPropertiesSection(script);
    updateSignalsSection(entity);

    QStringList watchPaths;
    if (script != nullptr && !script->scriptPath.empty()) {
        QString resolvedPath = QString::fromStdString(script->scriptPath);
        if (!QFileInfo(resolvedPath).isAbsolute() && !m_projectRoot.isEmpty()) {
            resolvedPath = QDir(m_projectRoot).filePath(resolvedPath);
        }
        watchPaths.append(resolvedPath);
    }

    const auto *sceneInstance = entity->getComponent<kaira::shared::SceneInstanceComponent>();
    m_sceneInstanceGroup->setVisible(sceneInstance != nullptr);
    if (sceneInstance != nullptr) {
        m_sceneInstancePathEdit->setText(QString::fromStdString(sceneInstance->scenePath));
        rebuildSceneInstanceOverridesList(*sceneInstance);
        updateSceneInstanceScriptOverrides(*sceneInstance, watchPaths);
    }

    const auto *tilemap = entity->getComponent<kaira::shared::TilemapComponent>();
    m_tilemapGroup->setVisible(tilemap != nullptr);
    if (tilemap != nullptr) {
        m_tilemapPathEdit->setText(QString::fromStdString(tilemap->mapPath));
        m_tilemapPixelsPerUnit->setValue(tilemap->pixelsPerUnit);
        m_tilemapBaseLayer->setValue(tilemap->baseLayer);
        m_tilemapGenerateCollision->setChecked(tilemap->generateCollision);
        m_tilemapVisible->setChecked(tilemap->visible);
        m_tilemapTintR->setValue(tilemap->tint.x);
        m_tilemapTintG->setValue(tilemap->tint.y);
        m_tilemapTintB->setValue(tilemap->tint.z);
        m_tilemapTintA->setValue(tilemap->tint.w);
        const int filterIdx = m_tilemapTextureFilter->findData(static_cast<int>(tilemap->textureFilter));
        m_tilemapTextureFilter->setCurrentIndex(filterIdx >= 0 ? filterIdx : 0);
    }

    const auto *emitter = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>();
    m_particleGroup->setVisible(emitter != nullptr);
    if (emitter != nullptr) {
        m_particleEmitting->setChecked(emitter->emitting);
        m_particleOneShot->setChecked(emitter->oneShot);
        m_particleLocalSpace->setChecked(emitter->localSpace);
        m_particleAdditive->setChecked(emitter->additive);
        m_particleMaxParticles->setValue(emitter->maxParticles);
        m_particleEmissionRate->setValue(emitter->emissionRate);
        m_particleBurstCount->setValue(emitter->burstCount);
        m_particleLifetimeMin->setValue(emitter->lifetimeMin);
        m_particleLifetimeMax->setValue(emitter->lifetimeMax);
        m_particleOffsetX->setValue(emitter->spawnOffset.x);
        m_particleOffsetY->setValue(emitter->spawnOffset.y);
        m_particleAreaX->setValue(emitter->spawnArea.x);
        m_particleAreaY->setValue(emitter->spawnArea.y);
        m_particleDirection->setValue(emitter->directionAngle);
        m_particleSpread->setValue(emitter->spreadAngle);
        m_particleSpeedMin->setValue(emitter->speedMin);
        m_particleSpeedMax->setValue(emitter->speedMax);
        m_particleGravityX->setValue(emitter->gravity.x);
        m_particleGravityY->setValue(emitter->gravity.y);
        m_particleDamping->setValue(emitter->damping);
        m_particleRotationMin->setValue(emitter->rotationMin);
        m_particleRotationMax->setValue(emitter->rotationMax);
        m_particleAngVelMin->setValue(emitter->angularVelocityMin);
        m_particleAngVelMax->setValue(emitter->angularVelocityMax);
        m_particleSizeStart->setValue(emitter->sizeStart);
        m_particleSizeEnd->setValue(emitter->sizeEnd);
        m_particleColorStart->setColor(QColor::fromRgbF(std::clamp(emitter->colorStart.x, 0.0f, 1.0f),
                                                        std::clamp(emitter->colorStart.y, 0.0f, 1.0f),
                                                        std::clamp(emitter->colorStart.z, 0.0f, 1.0f),
                                                        std::clamp(emitter->colorStart.w, 0.0f, 1.0f)));
        m_particleColorEnd->setColor(QColor::fromRgbF(std::clamp(emitter->colorEnd.x, 0.0f, 1.0f),
                                                      std::clamp(emitter->colorEnd.y, 0.0f, 1.0f),
                                                      std::clamp(emitter->colorEnd.z, 0.0f, 1.0f),
                                                      std::clamp(emitter->colorEnd.w, 0.0f, 1.0f)));
        m_particleLayer->setValue(emitter->layer);
        m_particleTextureEdit->setText(QString::fromStdString(emitter->texturePath));
    }

    const bool sceneLightingOn = (m_scene != nullptr && m_scene->lightingEnabled);

    const auto *pointLight = entity->getComponent<kaira::shared::PointLight2DComponent>();
    m_pointLightGroup->setVisible(pointLight != nullptr);
    if (pointLight != nullptr) {
        m_pointLightDisabledWarning->setVisible(!sceneLightingOn);
        m_pointLightEnabled->setChecked(pointLight->enabled);
        m_pointLightCastShadows->setChecked(pointLight->castShadows);
        m_pointLightColor->setColor(QColor::fromRgbF(std::clamp(pointLight->color.x, 0.0f, 1.0f),
                                                     std::clamp(pointLight->color.y, 0.0f, 1.0f),
                                                     std::clamp(pointLight->color.z, 0.0f, 1.0f)));
        m_pointLightIntensity->setValue(pointLight->intensity);
        m_pointLightRadius->setValue(pointLight->radius);
        m_pointLightFalloff->setValue(pointLight->falloff);
    }

    const auto *dirLight = entity->getComponent<kaira::shared::DirectionalLight2DComponent>();
    m_dirLightGroup->setVisible(dirLight != nullptr);
    if (dirLight != nullptr) {
        m_dirLightDisabledWarning->setVisible(!sceneLightingOn);
        m_dirLightEnabled->setChecked(dirLight->enabled);
        m_dirLightColor->setColor(
            QColor::fromRgbF(std::clamp(dirLight->color.x, 0.0f, 1.0f), std::clamp(dirLight->color.y, 0.0f, 1.0f), std::clamp(dirLight->color.z, 0.0f, 1.0f)));
        m_dirLightIntensity->setValue(dirLight->intensity);
    }

    const auto *occluder = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    m_occluderGroup->setVisible(occluder != nullptr);
    m_colliderCreateOccluderBtn->setVisible(occluder == nullptr);
    if (occluder != nullptr) {
        m_occluderMatchColliderBtn->setEnabled(entity->hasComponent<kaira::shared::Collider2DComponent>());
        m_occluderMatchSpriteBtn->setEnabled(entity->hasComponent<kaira::shared::SpriteComponent>());
        m_occluderEnabled->setChecked(occluder->enabled);
        const int shapeIdx = m_occluderShape->findData(static_cast<int>(occluder->shape));
        m_occluderShape->setCurrentIndex(shapeIdx >= 0 ? shapeIdx : 0);
        m_occluderOffsetX->setValue(occluder->offset.x);
        m_occluderOffsetY->setValue(occluder->offset.y);
        m_occluderSizeX->setValue(occluder->size.x);
        m_occluderSizeY->setValue(occluder->size.y);
        m_occluderRadius->setValue(occluder->radius);
        m_occluderClosed->setChecked(occluder->closed);
        m_occluderSizeRow->setVisible(occluder->shape == kaira::shared::LightOccluder2DShape::Box);
        m_occluderRadius->setVisible(occluder->shape == kaira::shared::LightOccluder2DShape::Circle);
        m_occluderClosed->setVisible(occluder->shape == kaira::shared::LightOccluder2DShape::Polygon);
        m_occluderPolygonContainer->setVisible(occluder->shape == kaira::shared::LightOccluder2DShape::Polygon);
        if (occluder->shape == kaira::shared::LightOccluder2DShape::Polygon) {
            rebuildOccluderVerticesList(*occluder);
        }
    }
    setWatchedFiles(watchPaths);
}

void InspectorWidget::rebuildSceneInstanceOverridesList(const kaira::shared::SceneInstanceComponent &sceneInstance)
{
    std::size_t totalOverrides = 0;
    for (const auto &entityOverride : sceneInstance.overrides) {
        totalOverrides += entityOverride.properties.size();
    }
    m_sceneInstanceOverrideCount->setText(QString::number(totalOverrides));

    auto *listLayout = qobject_cast<QVBoxLayout *>(m_sceneInstanceOverridesList->layout());
    if (listLayout == nullptr) {
        return;
    }

    while (QLayoutItem *existingItem = listLayout->takeAt(0)) {
        delete existingItem->widget();
        delete existingItem;
    }

    for (std::size_t overrideIndex = 0; overrideIndex < sceneInstance.overrides.size(); ++overrideIndex) {
        const auto &entityOverride = sceneInstance.overrides[overrideIndex];
        QStringList pathParts;
        for (std::uint64_t id : entityOverride.targetPath) {
            pathParts.append(QString::number(id));
        }
        const QString targetPathLabel = pathParts.join(QLatin1Char('/'));

        for (std::size_t propertyIndex = 0; propertyIndex < entityOverride.properties.size(); ++propertyIndex) {
            const auto &propertyOverride = entityOverride.properties[propertyIndex];
            auto *rowWidget = new QWidget(m_sceneInstanceOverridesList);
            auto *rowLayout = new QHBoxLayout(rowWidget);
            rowLayout->setContentsMargins(0, 0, 0, 0);

            const QString rowText = QStringLiteral("%1 · %2").arg(targetPathLabel, QString::fromStdString(propertyOverride.property));
            auto *propertyLabel = new QLabel(rowText, rowWidget);
            rowLayout->addWidget(propertyLabel, 1);

            auto *revertButton = new QToolButton(rowWidget);
            revertButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
            revertButton->setToolTip(i18n("Revert override"));
            revertButton->setAutoRaise(true);
            connect(revertButton, &QToolButton::clicked, this, [this, overrideIndex, propertyIndex]() {
                revertSceneInstanceOverride(overrideIndex, propertyIndex);
            });
            rowLayout->addWidget(revertButton);
            listLayout->addWidget(rowWidget);
        }
    }
}

void InspectorWidget::revertSceneInstanceOverride(std::size_t overrideIndex, std::size_t propertyIndex)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existingInstance = entity->getComponent<kaira::shared::SceneInstanceComponent>();
    if (existingInstance == nullptr || overrideIndex >= existingInstance->overrides.size()) {
        return;
    }
    if (propertyIndex >= existingInstance->overrides[overrideIndex].properties.size()) {
        return;
    }

    const kaira::shared::SceneInstanceComponent previousInstance = *existingInstance;
    kaira::shared::SceneInstanceComponent updatedInstance = *existingInstance;
    auto &properties = updatedInstance.overrides[overrideIndex].properties;
    properties.erase(properties.begin() + static_cast<std::ptrdiff_t>(propertyIndex));
    if (properties.empty()) {
        updatedInstance.overrides.erase(updatedInstance.overrides.begin() + static_cast<std::ptrdiff_t>(overrideIndex));
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         previousInstance,
                                                                                         updatedInstance,
                                                                                         i18n("Revert Scene Override"),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             refreshEntity(targetId);
                                                                                         }));
        return;
    }

    entity->setComponent(updatedInstance);
    refreshEntity(m_entityId);
    Q_EMIT sceneModified();
}

void InspectorWidget::setSceneSelected()
{
    stopParticlePreview();
    m_entityId = kaira::shared::kInvalidEntityId;
    if (m_scene == nullptr) {
        applyMode(Mode::None);
        return;
    }

    m_updating = true;
    m_nameEdit->setText(QString::fromStdString(m_scene->name));
    m_entityCountLabel->setText(QString::number(m_scene->entities.size()));
    m_sceneLightingEnabled->setChecked(m_scene->lightingEnabled);
    m_sceneAmbientColor->setColor(QColor::fromRgbF(std::clamp(m_scene->ambientColor.x, 0.0f, 1.0f),
                                                   std::clamp(m_scene->ambientColor.y, 0.0f, 1.0f),
                                                   std::clamp(m_scene->ambientColor.z, 0.0f, 1.0f)));
    m_sceneAmbientIntensity->setValue(m_scene->ambientIntensity);
    const int qualIdx = m_sceneLightingQuality->findData(static_cast<int>(m_scene->lightingQuality));
    m_sceneLightingQuality->setCurrentIndex(qualIdx >= 0 ? qualIdx : 0);
    m_updating = false;

    applyMode(Mode::Scene);
}

void InspectorWidget::refreshEntity(kaira::shared::EntityId id)
{
    if (m_mode == Mode::Entity && id == m_entityId) {
        setEntity(id);
    } else if (m_mode == Mode::Scene) {
        setSceneSelected();
    }
}

void InspectorWidget::refresh()
{
    if (m_mode == Mode::Scene) {
        setSceneSelected();
    } else if (m_mode == Mode::Entity) {
        setEntity(m_entityId);
    }
}

void InspectorWidget::onNameEdited()
{
    if (m_updating || m_scene == nullptr || m_mode == Mode::None) {
        return;
    }

    const std::string newName = m_nameEdit->text().trimmed().toStdString();

    if (m_mode == Mode::Scene) {
        if (newName.empty()) {
            m_updating = true;
            m_nameEdit->setText(QString::fromStdString(m_scene->name));
            m_updating = false;
            return;
        }
        if (m_scene->name == newName) {
            return;
        }
        const std::string oldName = m_scene->name;
        if (m_undoStack != nullptr) {
            m_undoStack->push(new RenameSceneCommand(m_scene, oldName, newName, [this](kaira::shared::EntityId) {
                if (m_mode == Mode::Scene) {
                    setSceneSelected();
                }
                Q_EMIT sceneRenamed();
            }));
            return;
        }
        m_scene->name = newName;
        Q_EMIT sceneRenamed();
        Q_EMIT sceneModified();
        return;
    }

    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    if (newName.empty()) {
        m_updating = true;
        m_nameEdit->setText(QString::fromStdString(entity->name));
        m_updating = false;
        return;
    }
    if (entity->name == newName) {
        return;
    }
    const std::string oldName = entity->name;
    if (m_undoStack != nullptr) {
        m_undoStack->push(new RenameEntityCommand(m_scene, m_entityId, oldName, newName, [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
            Q_EMIT entityRenamed(targetId);
        }));
        return;
    }
    entity->name = newName;
    Q_EMIT entityRenamed(m_entityId);
    Q_EMIT sceneModified();
}

void InspectorWidget::onTransformEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    const kaira::shared::Transform oldTransform = entity->transform;
    kaira::shared::Transform newTransform;
    newTransform.position = {
        static_cast<float>(m_posX->value()),
        static_cast<float>(m_posY->value()),
    };
    newTransform.rotation = glm::radians(static_cast<float>(m_rot->value()));
    newTransform.scale = {
        static_cast<float>(m_scaleX->value()),
        static_cast<float>(m_scaleY->value()),
    };

    if (oldTransform.position == newTransform.position && oldTransform.rotation == newTransform.rotation && oldTransform.scale == newTransform.scale) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetTransformCommand(m_scene, m_entityId, oldTransform, newTransform, [this](kaira::shared::EntityId targetId) {
            refreshEntity(targetId);
        }));
    } else {
        entity->transform = newTransform;
        Q_EMIT sceneModified();
    }
}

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

void InspectorWidget::onAreaEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::Area2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::Area2DComponent oldVal = *existing;
    kaira::shared::Area2DComponent newVal = oldVal;
    newVal.monitoring = m_areaMonitoring->isChecked();
    newVal.monitorable = m_areaMonitorable->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::Area2DComponent>(m_scene,
                                                                                  m_entityId,
                                                                                  oldVal,
                                                                                  newVal,
                                                                                  i18n("Edit Area 2D"),
                                                                                  [this](kaira::shared::EntityId targetId) {
                                                                                      refreshEntity(targetId);
                                                                                  }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onCharacterBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::CharacterBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::CharacterBody2DComponent oldVal = *existing;
    kaira::shared::CharacterBody2DComponent newVal = oldVal;
    newVal.motionMode = static_cast<kaira::shared::CharacterBody2DMotionMode>(m_cbMotionMode->currentData().toInt());
    newVal.upDirection.x = static_cast<float>(m_cbUpX->value());
    newVal.upDirection.y = static_cast<float>(m_cbUpY->value());
    newVal.floorMaxAngle = static_cast<float>(m_cbFloorMaxAngle->value());
    newVal.floorSnapLength = static_cast<float>(m_cbFloorSnapLength->value());
    newVal.wallMinSlideAngle = static_cast<float>(m_cbWallMinSlideAngle->value());
    newVal.safeMargin = static_cast<float>(m_cbSafeMargin->value());
    newVal.floorStopOnSlope = m_cbFloorStopOnSlope->isChecked();
    newVal.slideOnCeiling = m_cbSlideOnCeiling->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::CharacterBody2DComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           newVal,
                                                                                           i18n("Edit Character Body 2D"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onStaticBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::StaticBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::StaticBody2DComponent oldVal = *existing;
    kaira::shared::StaticBody2DComponent newVal = oldVal;
    newVal.friction = static_cast<float>(m_sbFriction->value());
    newVal.restitution = static_cast<float>(m_sbRestitution->value());
    newVal.constantLinearVelocity.x = static_cast<float>(m_sbConstLinX->value());
    newVal.constantLinearVelocity.y = static_cast<float>(m_sbConstLinY->value());
    newVal.constantAngularVelocity = static_cast<float>(m_sbConstAng->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::StaticBody2DComponent>(m_scene,
                                                                                        m_entityId,
                                                                                        oldVal,
                                                                                        newVal,
                                                                                        i18n("Edit Static Body 2D"),
                                                                                        [this](kaira::shared::EntityId targetId) {
                                                                                            refreshEntity(targetId);
                                                                                        }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onAnimatableBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::AnimatableBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::AnimatableBody2DComponent oldVal = *existing;
    kaira::shared::AnimatableBody2DComponent newVal = oldVal;
    newVal.friction = static_cast<float>(m_abFriction->value());
    newVal.restitution = static_cast<float>(m_abRestitution->value());
    newVal.syncToPhysics = m_abSyncToPhysics->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::AnimatableBody2DComponent>(m_scene,
                                                                                            m_entityId,
                                                                                            oldVal,
                                                                                            newVal,
                                                                                            i18n("Edit Animatable Body 2D"),
                                                                                            [this](kaira::shared::EntityId targetId) {
                                                                                                refreshEntity(targetId);
                                                                                            }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onRigidBodyEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::RigidBody2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::RigidBody2DComponent oldVal = *existing;
    kaira::shared::RigidBody2DComponent newVal = oldVal;
    newVal.gravityScale = static_cast<float>(m_rbGravityScale->value());
    newVal.mass = static_cast<float>(m_rbMass->value());
    newVal.linearDamping = static_cast<float>(m_rbLinearDamping->value());
    newVal.angularDamping = static_cast<float>(m_rbAngularDamping->value());
    newVal.friction = static_cast<float>(m_rbFriction->value());
    newVal.restitution = static_cast<float>(m_rbRestitution->value());
    newVal.inertia = static_cast<float>(m_rbInertia->value());
    newVal.fixedRotation = m_rbFixedRotation->isChecked();
    newVal.canSleep = m_rbCanSleep->isChecked();
    newVal.continuousCollision = m_rbContinuousCollision->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::RigidBody2DComponent>(m_scene,
                                                                                       m_entityId,
                                                                                       oldVal,
                                                                                       newVal,
                                                                                       i18n("Edit Rigid Body 2D"),
                                                                                       [this](kaira::shared::EntityId targetId) {
                                                                                           refreshEntity(targetId);
                                                                                       }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onTilemapEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::TilemapComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::TilemapComponent oldVal = *existing;
    kaira::shared::TilemapComponent newVal;
    newVal.mapPath = m_tilemapPathEdit->text().trimmed().toStdString();
    newVal.pixelsPerUnit = static_cast<float>(m_tilemapPixelsPerUnit->value());
    newVal.baseLayer = m_tilemapBaseLayer->value();
    newVal.generateCollision = m_tilemapGenerateCollision->isChecked();
    newVal.visible = m_tilemapVisible->isChecked();
    newVal.tint = {
        static_cast<float>(m_tilemapTintR->value()),
        static_cast<float>(m_tilemapTintG->value()),
        static_cast<float>(m_tilemapTintB->value()),
        static_cast<float>(m_tilemapTintA->value()),
    };
    newVal.textureFilter = static_cast<kaira::shared::TextureFilterOverride>(m_tilemapTextureFilter->currentData().toInt());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::TilemapComponent>(m_scene,
                                                                                   m_entityId,
                                                                                   oldVal,
                                                                                   newVal,
                                                                                   i18n("Edit Tilemap"),
                                                                                   [this](kaira::shared::EntityId targetId) {
                                                                                       refreshEntity(targetId);
                                                                                   }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseTilemap()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Select Tiled Map"), m_projectRoot, i18n("Tiled Maps (*.tmx)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this, i18n("Tilemap files must be located inside the current project folder."), i18n("Select Tiled Map"));
            return;
        }
        storedPath = relative;
    }
    m_tilemapPathEdit->setText(storedPath);
    onTilemapEdited();
}

void InspectorWidget::onOpenTilemapInTiled()
{
    QString mapPath = m_tilemapPathEdit->text().trimmed();
    if (mapPath.isEmpty()) {
        return;
    }
    if (!QFileInfo(mapPath).isAbsolute() && !m_projectRoot.isEmpty()) {
        mapPath = QDir(m_projectRoot).filePath(mapPath);
    }
    if (!QFileInfo::exists(mapPath)) {
        KMessageBox::error(this, i18n("Could not find tilemap file: %1", mapPath), i18n("Open Tilemap"));
        return;
    }
    auto *job = new KIO::OpenUrlJob(QUrl::fromLocalFile(mapPath));
    job->start();
}

void InspectorWidget::onAudioSourceEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::AudioSourceComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::AudioSourceComponent oldVal = *existing;
    kaira::shared::AudioSourceComponent newVal;
    newVal.audioPath = m_audioPathEdit->text().trimmed().toStdString();
    newVal.volume = static_cast<float>(m_audioVolume->value());
    newVal.pitch = static_cast<float>(m_audioPitch->value());
    newVal.loop = m_audioLoop->isChecked();
    newVal.playOnStart = m_audioPlayOnStart->isChecked();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::AudioSourceComponent>(m_scene,
                                                                                       m_entityId,
                                                                                       oldVal,
                                                                                       newVal,
                                                                                       i18n("Edit Audio Source"),
                                                                                       [this](kaira::shared::EntityId targetId) {
                                                                                           refreshEntity(targetId);
                                                                                       }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseAudio()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Select Audio File"), m_projectRoot, i18n("Audio Files (*.wav *.ogg *.mp3 *.flac)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this, i18n("Audio files must be located inside the current project folder."), i18n("Select Audio File"));
            return;
        }
        storedPath = relative;
    }
    m_audioPathEdit->setText(storedPath);
    onAudioSourceEdited();
}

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
        nameEdit->setPlaceholderText(i18n("param name"));

        auto *typeCombo = new QComboBox(row);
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

        auto *valLine = new QHBoxLayout();
        valLine->setContentsMargins(0, 0, 0, 0);
        auto makeParamSpin = [row](double value) {
            auto *spin = new QDoubleSpinBox(row);
            spin->setRange(-100000.0, 100000.0);
            spin->setDecimals(3);
            spin->setSingleStep(0.1);
            spin->setValue(value);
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
                    auto *s0 = makeParamSpin(v.x);
                    auto *s1 = makeParamSpin(v.y);
                    auto *s2 = makeParamSpin(v.z);
                    auto *s3 = makeParamSpin(v.w);
                    valLine->addWidget(s0);
                    valLine->addWidget(s1);
                    valLine->addWidget(s2);
                    valLine->addWidget(s3);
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

        rowLayout->addLayout(valLine);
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

void InspectorWidget::stopPreviewTimer()
{
    m_animPreviewPlaying = false;
    if (m_animPreviewTimer != nullptr) {
        m_animPreviewTimer->stop();
    }
    if (m_animPreviewPlayButton != nullptr) {
        m_animPreviewPlayButton->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
        m_animPreviewPlayButton->setText(i18n("Play"));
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
        startSpin->setPrefix(i18n("From "));
        startSpin->setValue(std::clamp(clip.startFrame, 0, maxFrame));
        paramsLine->addWidget(startSpin);

        auto *endSpin = new QSpinBox(rowFrame);
        endSpin->setRange(0, maxFrame);
        endSpin->setPrefix(i18n("To "));
        endSpin->setValue(std::clamp(clip.endFrame, 0, maxFrame));
        paramsLine->addWidget(endSpin);

        auto *fpsSpin = new QDoubleSpinBox(rowFrame);
        fpsSpin->setRange(0.1, 240.0);
        fpsSpin->setSingleStep(1.0);
        fpsSpin->setDecimals(1);
        fpsSpin->setSuffix(i18n(" fps"));
        fpsSpin->setValue(clip.fps);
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
    m_animPreviewPlayButton->setText(i18n("Pause"));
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

void InspectorWidget::onCameraEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::Camera2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::Camera2DComponent oldVal = *existing;
    kaira::shared::Camera2DComponent newVal;
    newVal.zoom = static_cast<float>(m_camZoom->value());
    newVal.nearPlane = static_cast<float>(m_camNear->value());
    newVal.farPlane = static_cast<float>(m_camFar->value());
    newVal.primary = m_camPrimary->isChecked();
    newVal.ignoreRotation = m_camIgnoreRotation->isChecked();
    newVal.followTarget = m_camFollowTarget->currentData().toULongLong();
    newVal.positionSmoothingEnabled = m_camSmoothingEnabled->isChecked();
    newVal.positionSmoothingSpeed = static_cast<float>(m_camSmoothingSpeed->value());
    newVal.followOffset = {static_cast<float>(m_camFollowOffsetX->value()), static_cast<float>(m_camFollowOffsetY->value())};
    newVal.limitsEnabled = m_camLimitsEnabled->isChecked();
    newVal.limitLeft = static_cast<float>(m_camLimitLeft->value());
    newVal.limitRight = static_cast<float>(m_camLimitRight->value());
    newVal.limitBottom = static_cast<float>(m_camLimitBottom->value());
    newVal.limitTop = static_cast<float>(m_camLimitTop->value());
    newVal.shakeMaxOffset = static_cast<float>(m_camShakeMaxOffset->value());
    newVal.shakeMaxRotation = static_cast<float>(m_camShakeMaxRotation->value());
    newVal.shakeDecay = static_cast<float>(m_camShakeDecay->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::Camera2DComponent>(m_scene,
                                                                                    m_entityId,
                                                                                    oldVal,
                                                                                    newVal,
                                                                                    i18n("Edit Camera 2D"),
                                                                                    [this](kaira::shared::EntityId targetId) {
                                                                                        refreshEntity(targetId);
                                                                                    }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onColliderEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::Collider2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::Collider2DComponent oldVal = *existing;
    kaira::shared::Collider2DComponent newVal;
    newVal.shape = static_cast<kaira::shared::Collider2DShape>(m_colShape->currentData().toInt());
    newVal.offset = {
        static_cast<float>(m_colOffsetX->value()),
        static_cast<float>(m_colOffsetY->value()),
    };
    newVal.size = {
        static_cast<float>(m_colSizeX->value()),
        static_cast<float>(m_colSizeY->value()),
    };
    newVal.radius = static_cast<float>(m_colRadius->value());
    newVal.isTrigger = m_colIsTrigger->isChecked();
    newVal.hasDebugColor = m_colUseDebugColor->isChecked();
    const QColor dbgColor = m_colDebugColor->color();
    newVal.debugColor = {
        static_cast<float>(dbgColor.redF()),
        static_cast<float>(dbgColor.greenF()),
        static_cast<float>(dbgColor.blueF()),
        static_cast<float>(dbgColor.alphaF()),
    };

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::Collider2DComponent>(m_scene,
                                                                                      m_entityId,
                                                                                      oldVal,
                                                                                      newVal,
                                                                                      i18n("Edit Collider 2D"),
                                                                                      [this](kaira::shared::EntityId targetId) {
                                                                                          refreshEntity(targetId);
                                                                                      }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onSceneInstanceEdited()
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
    newVal.scenePath = m_sceneInstancePathEdit->text().trimmed().toStdString();
    if (newVal.scenePath == oldVal.scenePath) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         oldVal,
                                                                                         newVal,
                                                                                         i18n("Edit Scene Instance"),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             refreshEntity(targetId);
                                                                                         }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseSceneInstance()
{
    const QString startDir = m_projectRoot.isEmpty() ? QString() : m_projectRoot;
    const QString path = QFileDialog::getOpenFileName(this, i18n("Select Scene File"), startDir, i18n("Kaira Scene Files (*.kscene);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QString storedPath = path;
    if (!m_projectRoot.isEmpty()) {
        const QString canonicalRoot = QFileInfo(m_projectRoot).canonicalFilePath();
        const QString canonicalFile = QFileInfo(path).canonicalFilePath();
        const QString relative = QDir(canonicalRoot).relativeFilePath(canonicalFile);
        if (relative.startsWith(QStringLiteral("..")) || QFileInfo(relative).isAbsolute()) {
            KMessageBox::error(this, i18n("Scene files must be located inside the current project folder."), i18n("Select Scene File"));
            return;
        }
        storedPath = relative;
    }
    m_sceneInstancePathEdit->setText(storedPath);
    onSceneInstanceEdited();
}

void InspectorWidget::onOpenSceneInstance()
{
    const QString scenePath = m_sceneInstancePathEdit->text().trimmed();
    if (scenePath.isEmpty()) {
        return;
    }
    Q_EMIT openSceneRequested(scenePath);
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
        for (auto *s : {xSpin, ySpin, zSpin, wSpin}) {
            QObject::connect(s, &QAbstractSpinBox::editingFinished, parent, emitVec4);
            rowLayout->addWidget(s, 1);
        }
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
        containerLayout->addWidget(entityHeader);

        auto *form = new QFormLayout();
        form->setContentsMargins(6, 0, 0, 0);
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

namespace
{

QStringList availableSignalsForEntity(const kaira::shared::Entity *entity)
{
    QStringList signalsList;
    if (entity == nullptr) {
        return signalsList;
    }
    if (entity->hasComponent<kaira::shared::Area2DComponent>()) {
        signalsList << QStringLiteral("body_entered") << QStringLiteral("body_exited") << QStringLiteral("area_entered") << QStringLiteral("area_exited");
    }
    if (entity->hasComponent<kaira::shared::ParticleEmitter2DComponent>()) {
        signalsList << QStringLiteral("particles_finished");
    }
    return signalsList;
}

QString resolveEntityScriptPath(const QString &projectRoot, const kaira::shared::Entity *entity)
{
    if (entity == nullptr) {
        return {};
    }
    const auto *script = entity->getComponent<kaira::shared::ScriptComponent>();
    if (script == nullptr || script->scriptPath.empty()) {
        return {};
    }
    QString fullPath = QString::fromStdString(script->scriptPath);
    if (!projectRoot.isEmpty() && QDir::isRelativePath(fullPath)) {
        fullPath = QDir(projectRoot).filePath(fullPath);
    }
    return fullPath;
}

QStringList extractLuaFunctionNames(const QString &projectRoot, const kaira::shared::Entity *targetEntity)
{
    QStringList functions;
    const QString fullPath = resolveEntityScriptPath(projectRoot, targetEntity);
    if (fullPath.isEmpty()) {
        return functions;
    }
    QFile file(fullPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return functions;
    }
    const QString content = QString::fromUtf8(file.readAll());
    static const QRegularExpression re(QStringLiteral(R"(^\s*function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\()"), QRegularExpression::MultilineOption);
    auto it = re.globalMatch(content);
    while (it.hasNext()) {
        const QString name = it.next().captured(1);
        if (!functions.contains(name)) {
            functions.append(name);
        }
    }
    return functions;
}

QString signalStubParameters(const QString &signalName)
{
    if (signalName == QLatin1String("body_entered") || signalName == QLatin1String("body_exited")) {
        return QStringLiteral("body");
    }
    if (signalName == QLatin1String("area_entered") || signalName == QLatin1String("area_exited")) {
        return QStringLiteral("area");
    }
    return {};
}

QString defaultSignalMethodName(const QString &emitterName, const QString &signalName)
{
    QString raw = QStringLiteral("on_%1_%2").arg(emitterName, signalName).toLower();
    static const QRegularExpression nonIdent(QStringLiteral(R"([^a-z0-9_]+)"));
    raw.replace(nonIdent, QStringLiteral("_"));
    raw.remove(QRegularExpression(QStringLiteral(R"(^_+|_+$)")));
    if (raw.isEmpty() || raw.at(0).isDigit()) {
        raw.prepend(QStringLiteral("on_"));
    }
    return raw;
}

bool appendLuaSignalStub(const QString &fullPath, const QString &signalName, const QString &methodName, QString &outError)
{
    static const QRegularExpression validIdent(QStringLiteral(R"(^[A-Za-z_][A-Za-z0-9_]*$)"));
    if (!validIdent.match(methodName).hasMatch()) {
        outError = i18n("'%1' is not a valid Lua function name.", methodName);
        return false;
    }

    QFile file(fullPath);
    if (!file.open(QIODevice::ReadWrite | QIODevice::Text)) {
        outError = i18n("Could not open '%1' for writing: %2", fullPath, file.errorString());
        return false;
    }

    const QByteArray existing = file.readAll();
    QString prefix;
    if (!existing.isEmpty()) {
        if (existing.endsWith("\n\n")) {
            prefix = QString();
        } else if (existing.endsWith('\n')) {
            prefix = QStringLiteral("\n");
        } else {
            prefix = QStringLiteral("\n\n");
        }
    }

    const QString params = signalStubParameters(signalName);
    const QString stub = QStringLiteral("%1function %2(%3)\n    \nend\n").arg(prefix, methodName, params);
    if (file.write(stub.toUtf8()) < 0) {
        outError = i18n("Failed to write stub to '%1': %2", fullPath, file.errorString());
        return false;
    }
    return true;
}

} // namespace

void InspectorWidget::updateSignalsSection(const kaira::shared::Entity *entity)
{
    m_signalsGroup->setVisible(entity != nullptr);
    auto *listLayout = qobject_cast<QVBoxLayout *>(m_signalsListContainer->layout());
    while (QLayoutItem *item = listLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
    if (entity == nullptr) {
        return;
    }

    if (entity->signalConnections.empty()) {
        auto *emptyLabel = new QLabel(i18n("No connections"), m_signalsListContainer);
        emptyLabel->setEnabled(false);
        listLayout->addWidget(emptyLabel);
        return;
    }

    for (std::size_t i = 0; i < entity->signalConnections.size(); ++i) {
        const auto &conn = entity->signalConnections[i];
        QString targetName = QStringLiteral("#%1").arg(conn.target);
        if (m_scene != nullptr) {
            if (const auto *target = m_scene->findEntity(conn.target)) {
                targetName = QString::fromStdString(target->name);
            }
        }
        const QString suffix = conn.oneShot ? i18n(" (one-shot)") : QString();
        const QString labelText =
            QStringLiteral("%1 -> %2.%3()%4").arg(QString::fromStdString(conn.signal), targetName, QString::fromStdString(conn.method), suffix);

        auto *row = new QWidget(m_signalsListContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto *label = new QLabel(labelText, row);
        label->setWordWrap(true);
        auto *removeButton = new QToolButton(row);
        removeButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        removeButton->setToolTip(i18n("Disconnect signal"));
        removeButton->setAutoRaise(true);
        connect(removeButton, &QToolButton::clicked, this, [this, i]() {
            disconnectSignalAt(i);
        });
        rowLayout->addWidget(label, 1);
        rowLayout->addWidget(removeButton);
        listLayout->addWidget(row);
    }
}

void InspectorWidget::onConnectSignal()
{
    if (m_scene == nullptr || m_undoStack == nullptr || m_mode != Mode::Entity) {
        return;
    }
    const auto *emitter = m_scene->findEntity(m_entityId);
    if (emitter == nullptr) {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(i18n("Connect Signal"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout();

    auto *signalCombo = new QComboBox(&dialog);
    signalCombo->setEditable(true);
    signalCombo->addItems(availableSignalsForEntity(emitter));
    form->addRow(i18n("Signal"), signalCombo);

    auto *targetCombo = new QComboBox(&dialog);
    for (const auto &entity : m_scene->entities) {
        const auto *script = entity.getComponent<kaira::shared::ScriptComponent>();
        if (script == nullptr || script->scriptPath.empty()) {
            continue;
        }
        targetCombo->addItem(QStringLiteral("%1 (#%2)").arg(QString::fromStdString(entity.name)).arg(entity.id), static_cast<qulonglong>(entity.id));
    }
    if (targetCombo->count() == 0) {
        KMessageBox::information(this, i18n("Attach a Lua script to at least one node before connecting a signal."), i18n("Connect Signal"));
        return;
    }
    form->addRow(i18n("Target"), targetCombo);

    auto *methodCombo = new QComboBox(&dialog);
    methodCombo->setEditable(true);
    auto populateMethods = [this, targetCombo, methodCombo]() {
        const auto targetId = static_cast<kaira::shared::EntityId>(targetCombo->currentData().toULongLong());
        const QString currentText = methodCombo->currentText();
        methodCombo->clear();
        if (m_scene != nullptr) {
            methodCombo->addItems(extractLuaFunctionNames(m_projectRoot, m_scene->findEntity(targetId)));
        }
        methodCombo->setEditText(currentText);
    };
    connect(targetCombo, &QComboBox::currentIndexChanged, &dialog, populateMethods);
    populateMethods();

    const QString initialSignal = signalCombo->currentText().trimmed();
    if (!initialSignal.isEmpty()) {
        methodCombo->setEditText(defaultSignalMethodName(QString::fromStdString(emitter->name), initialSignal));
    }
    connect(signalCombo, &QComboBox::currentTextChanged, &dialog, [emitter, methodCombo](const QString &sig) {
        const QString trimmed = sig.trimmed();
        if (!trimmed.isEmpty()) {
            methodCombo->setEditText(defaultSignalMethodName(QString::fromStdString(emitter->name), trimmed));
        }
    });
    form->addRow(i18n("Method"), methodCombo);

    auto *generateStubCheck = new QCheckBox(i18n("Generate function stub in target script if missing"), &dialog);
    generateStubCheck->setChecked(true);
    form->addRow(i18n("Stub"), generateStubCheck);

    auto *oneShotCheck = new QCheckBox(i18n("Disconnect after first emission"), &dialog);
    form->addRow(i18n("One-Shot"), oneShotCheck);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString signalName = signalCombo->currentText().trimmed();
    const QString methodName = methodCombo->currentText().trimmed();
    const auto targetId = static_cast<kaira::shared::EntityId>(targetCombo->currentData().toULongLong());
    if (signalName.isEmpty() || methodName.isEmpty() || targetId == kaira::shared::kInvalidEntityId) {
        return;
    }

    if (generateStubCheck->isChecked()) {
        const auto *targetEntity = m_scene->findEntity(targetId);
        const QStringList existingFunctions = extractLuaFunctionNames(m_projectRoot, targetEntity);
        if (!existingFunctions.contains(methodName)) {
            const QString scriptPath = resolveEntityScriptPath(m_projectRoot, targetEntity);
            QString stubError;
            if (!appendLuaSignalStub(scriptPath, signalName, methodName, stubError)) {
                const auto choice =
                    KMessageBox::warningTwoActions(this, stubError, i18n("Connect Signal"), KStandardGuiItem::cont(), KStandardGuiItem::cancel());
                if (choice != KMessageBox::PrimaryAction) {
                    return;
                }
            } else {
                Q_EMIT openScriptRequested(scriptPath);
            }
        }
    }

    auto oldConnections = emitter->signalConnections;
    auto newConnections = oldConnections;
    newConnections.push_back(kaira::shared::SignalConnection{
        .signal = signalName.toStdString(),
        .target = targetId,
        .method = methodName.toStdString(),
        .oneShot = oneShotCheck->isChecked(),
    });

    m_undoStack->push(new SetSignalConnectionsCommand(m_scene,
                                                      m_entityId,
                                                      std::move(oldConnections),
                                                      std::move(newConnections),
                                                      i18n("Connect Signal"),
                                                      [this](kaira::shared::EntityId id) {
                                                          refreshEntity(id);
                                                          Q_EMIT sceneModified();
                                                      }));
}

void InspectorWidget::disconnectSignalAt(std::size_t index)
{
    if (m_scene == nullptr || m_undoStack == nullptr || m_mode != Mode::Entity) {
        return;
    }
    const auto *emitter = m_scene->findEntity(m_entityId);
    if (emitter == nullptr || index >= emitter->signalConnections.size()) {
        return;
    }

    auto oldConnections = emitter->signalConnections;
    auto newConnections = oldConnections;
    newConnections.erase(newConnections.begin() + static_cast<std::ptrdiff_t>(index));

    m_undoStack->push(new SetSignalConnectionsCommand(m_scene,
                                                      m_entityId,
                                                      std::move(oldConnections),
                                                      std::move(newConnections),
                                                      i18n("Disconnect Signal"),
                                                      [this](kaira::shared::EntityId id) {
                                                          refreshEntity(id);
                                                          Q_EMIT sceneModified();
                                                      }));
}

namespace
{

kaira::shared::ParticleEmitter2DComponent makeParticlePreset(int presetId, const kaira::shared::ParticleEmitter2DComponent &current)
{
    kaira::shared::ParticleEmitter2DComponent p;
    p.layer = current.layer;
    p.texturePath = current.texturePath;

    switch (presetId) {
    case 0: // Fire
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = true;
        p.maxParticles = 180;
        p.emissionRate = 60.0f;
        p.burstCount = 0;
        p.lifetimeMin = 0.35f;
        p.lifetimeMax = 0.8f;
        p.spawnArea = {0.6f, 0.1f};
        p.directionAngle = 90.0f;
        p.spreadAngle = 28.0f;
        p.speedMin = 1.5f;
        p.speedMax = 3.2f;
        p.gravity = {0.0f, 1.8f};
        p.damping = 0.4f;
        p.rotationMin = -25.0f;
        p.rotationMax = 25.0f;
        p.angularVelocityMin = -45.0f;
        p.angularVelocityMax = 45.0f;
        p.sizeStart = 0.45f;
        p.sizeEnd = 0.05f;
        p.colorStart = {1.0f, 0.65f, 0.15f, 0.95f};
        p.colorEnd = {0.9f, 0.1f, 0.02f, 0.0f};
        break;
    case 1: // Smoke
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = false;
        p.maxParticles = 120;
        p.emissionRate = 18.0f;
        p.burstCount = 0;
        p.lifetimeMin = 1.2f;
        p.lifetimeMax = 2.4f;
        p.spawnArea = {0.5f, 0.2f};
        p.directionAngle = 90.0f;
        p.spreadAngle = 36.0f;
        p.speedMin = 0.5f;
        p.speedMax = 1.2f;
        p.gravity = {0.2f, 0.5f};
        p.damping = 0.2f;
        p.rotationMin = -180.0f;
        p.rotationMax = 180.0f;
        p.angularVelocityMin = -30.0f;
        p.angularVelocityMax = 30.0f;
        p.sizeStart = 0.35f;
        p.sizeEnd = 1.1f;
        p.colorStart = {0.55f, 0.55f, 0.58f, 0.55f};
        p.colorEnd = {0.3f, 0.3f, 0.34f, 0.0f};
        break;
    case 2: // Sparks
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = true;
        p.maxParticles = 200;
        p.emissionRate = 45.0f;
        p.burstCount = 24;
        p.lifetimeMin = 0.25f;
        p.lifetimeMax = 0.7f;
        p.spawnArea = {0.0f, 0.0f};
        p.directionAngle = 90.0f;
        p.spreadAngle = 140.0f;
        p.speedMin = 3.0f;
        p.speedMax = 7.5f;
        p.gravity = {0.0f, -11.0f};
        p.damping = 0.5f;
        p.rotationMin = 0.0f;
        p.rotationMax = 360.0f;
        p.angularVelocityMin = -180.0f;
        p.angularVelocityMax = 180.0f;
        p.sizeStart = 0.14f;
        p.sizeEnd = 0.02f;
        p.colorStart = {1.0f, 0.92f, 0.5f, 1.0f};
        p.colorEnd = {1.0f, 0.3f, 0.05f, 0.0f};
        break;
    case 3: // Rain
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = false;
        p.maxParticles = 400;
        p.emissionRate = 120.0f;
        p.burstCount = 0;
        p.lifetimeMin = 1.0f;
        p.lifetimeMax = 1.6f;
        p.spawnArea = {14.0f, 0.2f};
        p.directionAngle = -80.0f;
        p.spreadAngle = 6.0f;
        p.speedMin = 8.0f;
        p.speedMax = 11.0f;
        p.gravity = {0.0f, -4.0f};
        p.damping = 0.0f;
        p.sizeStart = 0.09f;
        p.sizeEnd = 0.09f;
        p.colorStart = {0.55f, 0.78f, 1.0f, 0.75f};
        p.colorEnd = {0.55f, 0.78f, 1.0f, 0.1f};
        break;
    case 4: // Snow
        p.emitting = true;
        p.oneShot = false;
        p.localSpace = false;
        p.additive = false;
        p.maxParticles = 300;
        p.emissionRate = 40.0f;
        p.burstCount = 0;
        p.lifetimeMin = 3.0f;
        p.lifetimeMax = 5.0f;
        p.spawnArea = {14.0f, 0.4f};
        p.directionAngle = -90.0f;
        p.spreadAngle = 35.0f;
        p.speedMin = 0.6f;
        p.speedMax = 1.4f;
        p.gravity = {0.15f, -0.35f};
        p.damping = 0.15f;
        p.rotationMin = 0.0f;
        p.rotationMax = 360.0f;
        p.angularVelocityMin = -40.0f;
        p.angularVelocityMax = 40.0f;
        p.sizeStart = 0.16f;
        p.sizeEnd = 0.12f;
        p.colorStart = {0.95f, 0.97f, 1.0f, 0.9f};
        p.colorEnd = {0.95f, 0.97f, 1.0f, 0.0f};
        break;
    case 5: // Explosion
        p.emitting = true;
        p.oneShot = true;
        p.localSpace = false;
        p.additive = true;
        p.maxParticles = 256;
        p.emissionRate = 0.0f;
        p.burstCount = 64;
        p.lifetimeMin = 0.35f;
        p.lifetimeMax = 0.95f;
        p.spawnArea = {0.2f, 0.2f};
        p.directionAngle = 0.0f;
        p.spreadAngle = 360.0f;
        p.speedMin = 2.0f;
        p.speedMax = 8.0f;
        p.gravity = {0.0f, -6.0f};
        p.damping = 1.6f;
        p.rotationMin = 0.0f;
        p.rotationMax = 360.0f;
        p.angularVelocityMin = -240.0f;
        p.angularVelocityMax = 240.0f;
        p.sizeStart = 0.45f;
        p.sizeEnd = 0.02f;
        p.colorStart = {1.0f, 0.85f, 0.3f, 1.0f};
        p.colorEnd = {0.85f, 0.12f, 0.05f, 0.0f};
        break;
    default:
        break;
    }
    return p;
}

} // namespace

void InspectorWidget::onParticleEmitterEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::ParticleEmitter2DComponent oldVal = *existing;
    kaira::shared::ParticleEmitter2DComponent newVal;
    newVal.emitting = m_particleEmitting->isChecked();
    newVal.oneShot = m_particleOneShot->isChecked();
    newVal.localSpace = m_particleLocalSpace->isChecked();
    newVal.additive = m_particleAdditive->isChecked();
    newVal.maxParticles = m_particleMaxParticles->value();
    newVal.emissionRate = static_cast<float>(m_particleEmissionRate->value());
    newVal.burstCount = m_particleBurstCount->value();
    newVal.lifetimeMin = static_cast<float>(m_particleLifetimeMin->value());
    newVal.lifetimeMax = static_cast<float>(m_particleLifetimeMax->value());
    newVal.spawnOffset = {static_cast<float>(m_particleOffsetX->value()), static_cast<float>(m_particleOffsetY->value())};
    newVal.spawnArea = {static_cast<float>(m_particleAreaX->value()), static_cast<float>(m_particleAreaY->value())};
    newVal.directionAngle = static_cast<float>(m_particleDirection->value());
    newVal.spreadAngle = static_cast<float>(m_particleSpread->value());
    newVal.speedMin = static_cast<float>(m_particleSpeedMin->value());
    newVal.speedMax = static_cast<float>(m_particleSpeedMax->value());
    newVal.gravity = {static_cast<float>(m_particleGravityX->value()), static_cast<float>(m_particleGravityY->value())};
    newVal.damping = static_cast<float>(m_particleDamping->value());
    newVal.rotationMin = static_cast<float>(m_particleRotationMin->value());
    newVal.rotationMax = static_cast<float>(m_particleRotationMax->value());
    newVal.angularVelocityMin = static_cast<float>(m_particleAngVelMin->value());
    newVal.angularVelocityMax = static_cast<float>(m_particleAngVelMax->value());
    newVal.sizeStart = static_cast<float>(m_particleSizeStart->value());
    newVal.sizeEnd = static_cast<float>(m_particleSizeEnd->value());

    const QColor cStart = m_particleColorStart->color();
    const QColor cEnd = m_particleColorEnd->color();
    newVal.colorStart = {
        static_cast<float>(cStart.redF()),
        static_cast<float>(cStart.greenF()),
        static_cast<float>(cStart.blueF()),
        static_cast<float>(cStart.alphaF()),
    };
    newVal.colorEnd = {
        static_cast<float>(cEnd.redF()),
        static_cast<float>(cEnd.greenF()),
        static_cast<float>(cEnd.blueF()),
        static_cast<float>(cEnd.alphaF()),
    };
    newVal.layer = m_particleLayer->value();
    newVal.texturePath = m_particleTextureEdit->text().trimmed().toStdString();

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::ParticleEmitter2DComponent>(m_scene,
                                                                                             m_entityId,
                                                                                             oldVal,
                                                                                             newVal,
                                                                                             i18n("Edit Particle Emitter 2D"),
                                                                                             [this](kaira::shared::EntityId id) {
                                                                                                 refreshEntity(id);
                                                                                                 Q_EMIT sceneModified();
                                                                                             }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onBrowseParticleTexture()
{
    if (m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    const QString startDir = m_projectRoot.isEmpty() ? QDir::homePath() : m_projectRoot;
    const QString chosen = QFileDialog::getOpenFileName(this, i18n("Select Particle Texture"), startDir, i18n("Images (*.png *.jpg *.jpeg *.bmp *.webp)"));
    if (chosen.isEmpty()) {
        return;
    }

    QString relativePath = chosen;
    if (!m_projectRoot.isEmpty()) {
        const QString rel = QDir(m_projectRoot).relativeFilePath(chosen);
        if (rel.startsWith(QStringLiteral("..")) || QDir::isAbsolutePath(rel)) {
            KMessageBox::error(this, i18n("Texture files must be located inside the current project folder."), i18n("Select Particle Texture"));
            return;
        }
        relativePath = QDir::cleanPath(rel);
    }
    m_particleTextureEdit->setText(relativePath);
    onParticleEmitterEdited();
}

void InspectorWidget::onClearParticleTexture()
{
    m_particleTextureEdit->clear();
    onParticleEmitterEdited();
}

void InspectorWidget::onApplyParticlePreset(int presetId)
{
    if (m_scene == nullptr || m_mode != Mode::Entity) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::ParticleEmitter2DComponent>();
    if (existing == nullptr) {
        return;
    }

    const kaira::shared::ParticleEmitter2DComponent oldVal = *existing;
    const kaira::shared::ParticleEmitter2DComponent newVal = makeParticlePreset(presetId, oldVal);
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::ParticleEmitter2DComponent>(m_scene,
                                                                                             m_entityId,
                                                                                             oldVal,
                                                                                             newVal,
                                                                                             i18n("Apply Particle Preset"),
                                                                                             [this](kaira::shared::EntityId id) {
                                                                                                 refreshEntity(id);
                                                                                                 Q_EMIT sceneModified();
                                                                                             }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
    if (m_particlePreviewActive) {
        Q_EMIT particlePreviewRestartRequested(m_entityId);
    }
}

void InspectorWidget::onParticlePreviewToggled(bool active)
{
    if (m_entityId == kaira::shared::kInvalidEntityId) {
        stopParticlePreview();
        return;
    }
    m_particlePreviewActive = active;
    m_particlePreviewToggle->setIcon(QIcon::fromTheme(active ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start")));
    m_particlePreviewToggle->setText(active ? i18n("Previewing") : i18n("Preview"));
    Q_EMIT particlePreviewChanged(m_entityId, active);
}

void InspectorWidget::onParticlePreviewRestart()
{
    if (m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (!m_particlePreviewActive) {
        QSignalBlocker blocker(m_particlePreviewToggle);
        m_particlePreviewActive = true;
        m_particlePreviewToggle->setChecked(true);
        m_particlePreviewToggle->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
        m_particlePreviewToggle->setText(i18n("Previewing"));
    }
    Q_EMIT particlePreviewRestartRequested(m_entityId);
}

void InspectorWidget::onParticlePreviewBurst()
{
    if (m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    if (!m_particlePreviewActive) {
        QSignalBlocker blocker(m_particlePreviewToggle);
        m_particlePreviewActive = true;
        m_particlePreviewToggle->setChecked(true);
        m_particlePreviewToggle->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
        m_particlePreviewToggle->setText(i18n("Previewing"));
    }
    Q_EMIT particlePreviewBurstRequested(m_entityId);
}

void InspectorWidget::onParticlePreviewClear()
{
    stopParticlePreview();
}

void InspectorWidget::stopParticlePreview()
{
    const bool wasActive = m_particlePreviewActive;
    m_particlePreviewActive = false;
    if (m_particlePreviewToggle != nullptr) {
        QSignalBlocker blocker(m_particlePreviewToggle);
        m_particlePreviewToggle->setChecked(false);
        m_particlePreviewToggle->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
        m_particlePreviewToggle->setText(i18n("Preview"));
    }
    if (wasActive) {
        Q_EMIT particlePreviewCleared();
    }
}

void InspectorWidget::onSceneLightingEdited()
{
    if (m_updating || m_scene == nullptr) {
        return;
    }
    const SceneLightingState oldState{m_scene->lightingEnabled, m_scene->ambientColor, m_scene->ambientIntensity, m_scene->lightingQuality};
    const QColor c = m_sceneAmbientColor->color();
    SceneLightingState newState;
    newState.enabled = m_sceneLightingEnabled->isChecked();
    newState.ambientColor = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f};
    newState.ambientIntensity = static_cast<float>(m_sceneAmbientIntensity->value());
    newState.quality = static_cast<kaira::shared::LightingQuality>(m_sceneLightingQuality->currentData().toInt());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetSceneLightingCommand(m_scene, oldState, newState, i18n("Edit 2D Lighting"), [this]() {
            if (m_mode == Mode::Scene) {
                setSceneSelected();
            } else if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
                refreshEntity(m_entityId);
            }
            Q_EMIT sceneModified();
        }));
    } else {
        m_scene->lightingEnabled = newState.enabled;
        m_scene->ambientColor = newState.ambientColor;
        m_scene->ambientIntensity = newState.ambientIntensity;
        m_scene->lightingQuality = newState.quality;
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onApplySceneLightingPreset(int presetId)
{
    if (m_scene == nullptr) {
        return;
    }
    const SceneLightingState oldState{m_scene->lightingEnabled, m_scene->ambientColor, m_scene->ambientIntensity, m_scene->lightingQuality};
    SceneLightingState newState = oldState;
    newState.enabled = true;
    switch (presetId) {
    case 0: // daylight
        newState.ambientColor = {0.95f, 0.96f, 1.0f, 1.0f};
        newState.ambientIntensity = 1.0f;
        break;
    case 1: // overcast
        newState.ambientColor = {0.65f, 0.68f, 0.75f, 1.0f};
        newState.ambientIntensity = 0.9f;
        break;
    case 2: // sunset / dusk
        newState.ambientColor = {0.75f, 0.45f, 0.35f, 1.0f};
        newState.ambientIntensity = 0.65f;
        break;
    case 3: // night
        newState.ambientColor = {0.10f, 0.13f, 0.25f, 1.0f};
        newState.ambientIntensity = 1.0f;
        break;
    case 4: // cave / dungeon
        newState.ambientColor = {0.06f, 0.06f, 0.09f, 1.0f};
        newState.ambientIntensity = 1.0f;
        break;
    case 5: // neon / cyberpunk
        newState.ambientColor = {0.12f, 0.06f, 0.22f, 1.0f};
        newState.ambientIntensity = 0.9f;
        break;
    default:
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetSceneLightingCommand(m_scene, oldState, newState, i18n("Apply Lighting Mood"), [this]() {
            if (m_mode == Mode::Scene) {
                setSceneSelected();
            } else if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
                refreshEntity(m_entityId);
            }
            Q_EMIT sceneModified();
        }));
    } else {
        m_scene->lightingEnabled = newState.enabled;
        m_scene->ambientColor = newState.ambientColor;
        m_scene->ambientIntensity = newState.ambientIntensity;
        setSceneSelected();
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onEnableSceneLighting()
{
    if (m_scene == nullptr || m_scene->lightingEnabled) {
        return;
    }
    const SceneLightingState oldState{m_scene->lightingEnabled, m_scene->ambientColor, m_scene->ambientIntensity, m_scene->lightingQuality};
    SceneLightingState newState = oldState;
    newState.enabled = true;
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetSceneLightingCommand(m_scene, oldState, newState, i18n("Enable Scene Lighting"), [this]() {
            if (m_mode == Mode::Entity && m_entityId != kaira::shared::kInvalidEntityId) {
                refreshEntity(m_entityId);
            } else if (m_mode == Mode::Scene) {
                setSceneSelected();
            }
            Q_EMIT sceneModified();
        }));
    } else {
        m_scene->lightingEnabled = true;
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onPointLightEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::PointLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::PointLight2DComponent oldVal = *existing;
    kaira::shared::PointLight2DComponent newVal = oldVal;
    const QColor c = m_pointLightColor->color();
    newVal.enabled = m_pointLightEnabled->isChecked();
    newVal.castShadows = m_pointLightCastShadows->isChecked();
    newVal.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f};
    newVal.intensity = static_cast<float>(m_pointLightIntensity->value());
    newVal.radius = static_cast<float>(m_pointLightRadius->value());
    newVal.falloff = static_cast<float>(m_pointLightFalloff->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::PointLight2DComponent>(m_scene,
                                                                                        m_entityId,
                                                                                        oldVal,
                                                                                        newVal,
                                                                                        i18n("Edit Point Light 2D"),
                                                                                        [this](kaira::shared::EntityId targetId) {
                                                                                            refreshEntity(targetId);
                                                                                        }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onApplyPointLightPreset(int presetId)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::PointLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::PointLight2DComponent oldVal = *existing;
    kaira::shared::PointLight2DComponent newVal;
    newVal.enabled = true;
    switch (presetId) {
    case 0: // torch / campfire
        newVal.color = {1.0f, 0.55f, 0.20f, 1.0f};
        newVal.intensity = 1.8f;
        newVal.radius = 5.5f;
        newVal.falloff = 1.6f;
        newVal.castShadows = true;
        break;
    case 1: // lantern / lamp
        newVal.color = {1.0f, 0.85f, 0.55f, 1.0f};
        newVal.intensity = 1.5f;
        newVal.radius = 7.5f;
        newVal.falloff = 1.2f;
        newVal.castShadows = true;
        break;
    case 2: // flashlight
        newVal.color = {0.92f, 0.96f, 1.0f, 1.0f};
        newVal.intensity = 2.2f;
        newVal.radius = 9.0f;
        newVal.falloff = 2.2f;
        newVal.castShadows = true;
        break;
    case 3: // neon cyan glow
        newVal.color = {0.15f, 0.95f, 1.0f, 1.0f};
        newVal.intensity = 1.6f;
        newVal.radius = 4.5f;
        newVal.falloff = 1.4f;
        newVal.castShadows = false;
        break;
    case 4: // magic / portal
        newVal.color = {0.75f, 0.30f, 1.0f, 1.0f};
        newVal.intensity = 1.9f;
        newVal.radius = 5.0f;
        newVal.falloff = 1.3f;
        newVal.castShadows = false;
        break;
    case 5: // item pickup
        newVal.color = {1.0f, 0.92f, 0.45f, 1.0f};
        newVal.intensity = 1.2f;
        newVal.radius = 2.5f;
        newVal.falloff = 1.8f;
        newVal.castShadows = false;
        break;
    default:
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::PointLight2DComponent>(m_scene,
                                                                                        m_entityId,
                                                                                        oldVal,
                                                                                        newVal,
                                                                                        i18n("Apply Point Light Preset"),
                                                                                        [this](kaira::shared::EntityId targetId) {
                                                                                            refreshEntity(targetId);
                                                                                        }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onDirectionalLightEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::DirectionalLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::DirectionalLight2DComponent oldVal = *existing;
    kaira::shared::DirectionalLight2DComponent newVal = oldVal;
    const QColor c = m_dirLightColor->color();
    newVal.enabled = m_dirLightEnabled->isChecked();
    newVal.color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1.0f};
    newVal.intensity = static_cast<float>(m_dirLightIntensity->value());

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::DirectionalLight2DComponent>(m_scene,
                                                                                              m_entityId,
                                                                                              oldVal,
                                                                                              newVal,
                                                                                              i18n("Edit Directional Light 2D"),
                                                                                              [this](kaira::shared::EntityId targetId) {
                                                                                                  refreshEntity(targetId);
                                                                                              }));
    } else {
        entity->setComponent(newVal);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::onApplyDirectionalLightPreset(int presetId)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::DirectionalLight2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::DirectionalLight2DComponent oldVal = *existing;
    kaira::shared::DirectionalLight2DComponent newVal;
    newVal.enabled = true;
    switch (presetId) {
    case 0: // sunlight
        newVal.color = {1.0f, 0.96f, 0.88f, 1.0f};
        newVal.intensity = 1.0f;
        break;
    case 1: // moonlight
        newVal.color = {0.45f, 0.58f, 0.95f, 1.0f};
        newVal.intensity = 0.35f;
        break;
    case 2: // sunset
        newVal.color = {1.0f, 0.55f, 0.30f, 1.0f};
        newVal.intensity = 0.7f;
        break;
    case 3: // overcast
        newVal.color = {0.72f, 0.76f, 0.82f, 1.0f};
        newVal.intensity = 0.5f;
        break;
    default:
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::DirectionalLight2DComponent>(m_scene,
                                                                                              m_entityId,
                                                                                              oldVal,
                                                                                              newVal,
                                                                                              i18n("Apply Directional Light Preset"),
                                                                                              [this](kaira::shared::EntityId targetId) {
                                                                                                  refreshEntity(targetId);
                                                                                              }));
    } else {
        entity->setComponent(newVal);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::applyLightOccluderValue(const kaira::shared::LightOccluder2DComponent &oldVal,
                                              const kaira::shared::LightOccluder2DComponent &newVal,
                                              const QString &undoLabel)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::LightOccluder2DComponent>(m_scene,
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

void InspectorWidget::onLightOccluderEdited()
{
    if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing) {
        return;
    }
    const kaira::shared::LightOccluder2DComponent oldVal = *existing;
    kaira::shared::LightOccluder2DComponent newVal = oldVal;
    newVal.enabled = m_occluderEnabled->isChecked();
    newVal.shape = static_cast<kaira::shared::LightOccluder2DShape>(m_occluderShape->currentData().toInt());
    newVal.offset = {static_cast<float>(m_occluderOffsetX->value()), static_cast<float>(m_occluderOffsetY->value())};
    newVal.size = {static_cast<float>(m_occluderSizeX->value()), static_cast<float>(m_occluderSizeY->value())};
    newVal.radius = static_cast<float>(m_occluderRadius->value());
    newVal.closed = m_occluderClosed->isChecked();
    if (newVal.shape == kaira::shared::LightOccluder2DShape::Polygon && newVal.polygon.empty()) {
        newVal.polygon = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    }
    applyLightOccluderValue(oldVal, newVal, i18n("Edit Light Occluder 2D"));
}

void InspectorWidget::onMatchOccluderToCollider()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    const auto *collider = entity->getComponent<kaira::shared::Collider2DComponent>();
    if (!existing || !collider) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    newVal.offset = collider->offset;
    if (collider->shape == kaira::shared::Collider2DShape::Circle) {
        newVal.shape = kaira::shared::LightOccluder2DShape::Circle;
        newVal.radius = collider->radius;
    } else {
        newVal.shape = kaira::shared::LightOccluder2DShape::Box;
        newVal.size = collider->size;
    }
    applyLightOccluderValue(*existing, newVal, i18n("Match Occluder to Collider"));
}

void InspectorWidget::onMatchOccluderToSprite()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    const auto *sprite = entity->getComponent<kaira::shared::SpriteComponent>();
    if (!existing || !sprite) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    newVal.shape = kaira::shared::LightOccluder2DShape::Box;
    newVal.size = sprite->size;
    applyLightOccluderValue(*existing, newVal, i18n("Match Occluder to Sprite"));
}

void InspectorWidget::onAddOccluderVertex()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    const kaira::shared::Vec2 nextVert = newVal.polygon.empty() ? kaira::shared::Vec2{0.0f, 0.0f} : (newVal.polygon.back() + kaira::shared::Vec2{0.5f, 0.0f});
    newVal.polygon.push_back(nextVert);
    applyLightOccluderValue(*existing, newVal, i18n("Add Occluder Vertex"));
}

void InspectorWidget::onResetOccluderSquare()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    newVal.polygon = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
    newVal.closed = true;
    applyLightOccluderValue(*existing, newVal, i18n("Reset Occluder Polygon"));
}

void InspectorWidget::onReverseOccluderWinding()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity) {
        return;
    }
    const auto *existing = entity->getComponent<kaira::shared::LightOccluder2DComponent>();
    if (!existing || existing->polygon.size() < 2) {
        return;
    }
    kaira::shared::LightOccluder2DComponent newVal = *existing;
    std::reverse(newVal.polygon.begin(), newVal.polygon.end());
    applyLightOccluderValue(*existing, newVal, i18n("Reverse Occluder Winding"));
}

void InspectorWidget::onCreateOccluderFromCollider()
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (!entity || entity->hasComponent<kaira::shared::LightOccluder2DComponent>()) {
        return;
    }
    const auto *collider = entity->getComponent<kaira::shared::Collider2DComponent>();
    if (!collider) {
        return;
    }
    kaira::shared::LightOccluder2DComponent occluder;
    occluder.enabled = true;
    occluder.offset = collider->offset;
    if (collider->shape == kaira::shared::Collider2DShape::Circle) {
        occluder.shape = kaira::shared::LightOccluder2DShape::Circle;
        occluder.radius = collider->radius;
    } else {
        occluder.shape = kaira::shared::LightOccluder2DShape::Box;
        occluder.size = collider->size;
    }
    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::LightOccluder2DComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           std::nullopt,
                                                                                           occluder,
                                                                                           i18n("Create Occluder from Collider"),
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                           }));
    } else {
        entity->setComponent(occluder);
        refreshEntity(m_entityId);
        Q_EMIT sceneModified();
    }
}

void InspectorWidget::rebuildOccluderVerticesList(const kaira::shared::LightOccluder2DComponent &occluder)
{
    if (m_occluderVerticesLayout == nullptr) {
        return;
    }
    while (QLayoutItem *item = m_occluderVerticesLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    for (std::size_t i = 0; i < occluder.polygon.size(); ++i) {
        auto *row = new QWidget(m_occluderPolygonContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);
        auto *idxLabel = new QLabel(QString::number(i), row);
        idxLabel->setMinimumWidth(18);
        auto *xSpin = createSpinBox(occluder.polygon[i].x, 0.1);
        xSpin->setRange(-10000.0, 10000.0);
        auto *ySpin = createSpinBox(occluder.polygon[i].y, 0.1);
        ySpin->setRange(-10000.0, 10000.0);
        auto *removeBtn = new QToolButton(row);
        removeBtn->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
        removeBtn->setAutoRaise(true);
        removeBtn->setToolTip(i18n("Remove vertex"));
        rowLayout->addWidget(idxLabel);
        rowLayout->addWidget(xSpin);
        rowLayout->addWidget(ySpin);
        rowLayout->addWidget(removeBtn);

        auto commitVert = [this, i, xSpin, ySpin]() {
            if (m_updating || m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            const auto *existing = entity ? entity->getComponent<kaira::shared::LightOccluder2DComponent>() : nullptr;
            if (!existing || i >= existing->polygon.size()) {
                return;
            }
            kaira::shared::LightOccluder2DComponent newVal = *existing;
            newVal.polygon[i] = {static_cast<float>(xSpin->value()), static_cast<float>(ySpin->value())};
            applyLightOccluderValue(*existing, newVal, i18n("Move Occluder Vertex"));
        };
        connect(xSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, commitVert);
        connect(ySpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, commitVert);
        connect(removeBtn, &QToolButton::clicked, this, [this, i]() {
            if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
                return;
            }
            auto *entity = m_scene->findEntity(m_entityId);
            const auto *existing = entity ? entity->getComponent<kaira::shared::LightOccluder2DComponent>() : nullptr;
            if (!existing || i >= existing->polygon.size()) {
                return;
            }
            kaira::shared::LightOccluder2DComponent newVal = *existing;
            newVal.polygon.erase(newVal.polygon.begin() + static_cast<std::ptrdiff_t>(i));
            applyLightOccluderValue(*existing, newVal, i18n("Remove Occluder Vertex"));
        });

        m_occluderVerticesLayout->addWidget(row);
    }
}
