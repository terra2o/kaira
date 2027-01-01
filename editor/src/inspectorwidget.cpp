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
#include <array>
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

template<typename... Ts>
struct ComponentOverloaded : Ts... {
    using Ts::operator()...;
};

std::string overrideComponentTypeName(const kaira::shared::OverrideComponentData &data)
{
    using namespace kaira::shared;
    return std::visit(ComponentOverloaded{
                          [](const SpriteComponent &) {
                              return std::string("sprite");
                          },
                          [](const AnimatedSprite2DComponent &) {
                              return std::string("animated_sprite2d");
                          },
                          [](const AnimationPlayerComponent &) {
                              return std::string("animation_player");
                          },
                          [](const Camera2DComponent &) {
                              return std::string("camera2d");
                          },
                          [](const Collider2DComponent &) {
                              return std::string("collider2d");
                          },
                          [](const Area2DComponent &) {
                              return std::string("area2d");
                          },
                          [](const StaticBody2DComponent &) {
                              return std::string("static_body2d");
                          },
                          [](const AnimatableBody2DComponent &) {
                              return std::string("animatable_body2d");
                          },
                          [](const CharacterBody2DComponent &) {
                              return std::string("character_body2d");
                          },
                          [](const RigidBody2DComponent &) {
                              return std::string("rigid_body2d");
                          },
                          [](const AudioSourceComponent &) {
                              return std::string("audio_source");
                          },
                          [](const ScriptComponent &) {
                              return std::string("script");
                          },
                          [](const TilemapComponent &) {
                              return std::string("tilemap");
                          },
                          [](const ParticleEmitter2DComponent &) {
                              return std::string("particle_emitter2d");
                          },
                          [](const PointLight2DComponent &) {
                              return std::string("point_light2d");
                          },
                          [](const DirectionalLight2DComponent &) {
                              return std::string("directional_light2d");
                          },
                          [](const LightOccluder2DComponent &) {
                              return std::string("light_occluder2d");
                          },
                      },
                      data);
}

QString resolveInstancePath(const QString &projectRoot, const std::string &path)
{
    const QString qpath = QString::fromStdString(path);
    if (QFileInfo(qpath).isAbsolute() || projectRoot.isEmpty()) {
        return qpath;
    }
    return QDir(projectRoot).filePath(qpath);
}

std::vector<std::uint64_t> parseTargetPathData(const QVariant &data)
{
    std::vector<std::uint64_t> result;
    const QString encoded = data.toString();
    if (encoded.isEmpty()) {
        return result;
    }
    const QStringList parts = encoded.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    result.reserve(static_cast<std::size_t>(parts.size()));
    for (const QString &part : parts) {
        bool ok = false;
        const std::uint64_t id = part.toULongLong(&ok);
        if (ok) {
            result.push_back(id);
        }
    }
    return result;
}

QString encodeTargetPathData(const std::vector<std::uint64_t> &path)
{
    QStringList parts;
    parts.reserve(static_cast<qsizetype>(path.size()));
    for (const std::uint64_t id : path) {
        parts.append(QString::number(id));
    }
    return parts.join(QLatin1Char('/'));
}

void pruneEmptyEntityOverride(kaira::shared::SceneInstanceComponent &instance, std::size_t overrideIndex)
{
    if (overrideIndex >= instance.overrides.size()) {
        return;
    }
    const auto &ov = instance.overrides[overrideIndex];
    if (ov.properties.empty() && ov.removedComponents.empty() && ov.addedComponents.empty()) {
        instance.overrides.erase(instance.overrides.begin() + static_cast<std::ptrdiff_t>(overrideIndex));
    }
}

kaira::shared::EntityOverride &ensureEntityOverride(kaira::shared::SceneInstanceComponent &instance, const std::vector<std::uint64_t> &targetPath)
{
    for (auto &ov : instance.overrides) {
        if (ov.targetPath == targetPath) {
            return ov;
        }
    }
    kaira::shared::EntityOverride created;
    created.targetPath = targetPath;
    instance.overrides.push_back(std::move(created));
    return instance.overrides.back();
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
    configureCompactForm(m_form);

    m_nameEdit = new QLineEdit(m_editorContainer);
    makeCompactLineEdit(m_nameEdit);
    m_form->addRow(i18n("Name"), m_nameEdit);

    m_idLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("ID"), m_idLabel);

    m_parentLabel = new QLabel(m_editorContainer);
    m_parentLabel->setWordWrap(true);
    m_form->addRow(i18n("Parent"), m_parentLabel);

    m_entityFlagsRow = new QWidget(m_editorContainer);
    auto *entityFlagsLayout = new QHBoxLayout(m_entityFlagsRow);
    entityFlagsLayout->setContentsMargins(0, 0, 0, 0);
    m_entityVisibleCheck = new QCheckBox(i18n("Visible"), m_entityFlagsRow);
    m_entityEnabledCheck = new QCheckBox(i18n("Enabled"), m_entityFlagsRow);
    entityFlagsLayout->addWidget(m_entityVisibleCheck);
    entityFlagsLayout->addWidget(m_entityEnabledCheck);
    entityFlagsLayout->addStretch();
    m_form->addRow(i18n("State"), m_entityFlagsRow);
    connect(m_entityVisibleCheck, &QCheckBox::toggled, this, &InspectorWidget::onEntityFlagsEdited);
    connect(m_entityEnabledCheck, &QCheckBox::toggled, this, &InspectorWidget::onEntityFlagsEdited);

    m_entityCountLabel = new QLabel(m_editorContainer);
    m_form->addRow(i18n("Entities"), m_entityCountLabel);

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
    makeCompactLineEdit(m_scriptEdit);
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
    configureCompactForm(sceneLightingForm);
    sceneLightingOuter->addLayout(sceneLightingForm);
    m_sceneLightingEnabled = new QCheckBox(i18n("Enable 2D Lighting"), m_sceneLightingGroup);
    sceneLightingForm->addRow(QString(), m_sceneLightingEnabled);
    m_sceneAmbientColor = new KColorButton(QColor(38, 38, 51), m_sceneLightingGroup);
    sceneLightingForm->addRow(i18n("Ambient Color"), m_sceneAmbientColor);
    m_sceneAmbientIntensity = createSpinBox(1.0, 0.05);
    m_sceneAmbientIntensity->setRange(0.0, 10.0);
    sceneLightingForm->addRow(i18n("Ambient Intensity"), m_sceneAmbientIntensity);
    m_sceneLightingQuality = new QComboBox(m_sceneLightingGroup);
    makeCompactComboBox(m_sceneLightingQuality);
    m_sceneLightingQuality->addItem(i18n("Quality (HDR)"), static_cast<int>(kaira::shared::LightingQuality::Quality));
    m_sceneLightingQuality->addItem(i18n("Performance (Half)"), static_cast<int>(kaira::shared::LightingQuality::Performance));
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
    configureCompactForm(spriteForm);
    auto *texRow = new QWidget(m_spriteGroup);
    auto *texLayout = new QHBoxLayout(texRow);
    texLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteTextureEdit = new QLineEdit(texRow);
    makeCompactLineEdit(m_spriteTextureEdit);
    m_spriteTextureEdit->setPlaceholderText(i18n("textures/sprite.png"));
    auto *browseTexButton = new QToolButton(texRow);
    browseTexButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    browseTexButton->setToolTip(i18n("Browse texture image"));
    texLayout->addWidget(m_spriteTextureEdit);
    texLayout->addWidget(browseTexButton);
    spriteForm->addRow(i18n("Texture"), texRow);

    auto *colorRow = new QWidget(m_spriteGroup);
    auto *colorLayout = new QVBoxLayout(colorRow);
    colorLayout->setContentsMargins(0, 0, 0, 0);
    colorLayout->setSpacing(2);
    m_spriteColorR = createSpinBox(1.0, 0.05);
    m_spriteColorG = createSpinBox(1.0, 0.05);
    m_spriteColorB = createSpinBox(1.0, 0.05);
    m_spriteColorA = createSpinBox(1.0, 0.05);
    const std::array<std::pair<QString, QDoubleSpinBox *>, 4> spriteColorFields{{
        {i18n("R"), m_spriteColorR},
        {i18n("G"), m_spriteColorG},
        {i18n("B"), m_spriteColorB},
        {i18n("A"), m_spriteColorA},
    }};
    for (const auto &[label, spin] : spriteColorFields) {
        spin->setRange(0.0, 1.0);
        spin->setDecimals(2);
        colorLayout->addWidget(makeLabeledRow(label, spin, colorRow));
    }
    spriteForm->addRow(i18n("Color (RGBA)"), colorRow);

    auto *spriteSizeRow = makeVec2Row(m_spriteSizeX, m_spriteSizeY, 1.0, 0.1);
    spriteForm->addRow(i18n("Size"), spriteSizeRow);

    m_spriteLayer = new QSpinBox(m_spriteGroup);
    m_spriteLayer->setRange(-1000, 1000);
    makeCompactSpinBox(m_spriteLayer);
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
    auto *atlasCoordsLayout = new QVBoxLayout();
    atlasCoordsLayout->setContentsMargins(0, 0, 0, 0);
    atlasCoordsLayout->setSpacing(2);
    m_spriteAtlasX = createSpinBox(0.0, 1.0);
    m_spriteAtlasY = createSpinBox(0.0, 1.0);
    m_spriteAtlasW = createSpinBox(0.0, 1.0);
    m_spriteAtlasH = createSpinBox(0.0, 1.0);
    const std::array<std::pair<QString, QDoubleSpinBox *>, 4> atlasFields{{
        {i18n("X"), m_spriteAtlasX},
        {i18n("Y"), m_spriteAtlasY},
        {i18n("W"), m_spriteAtlasW},
        {i18n("H"), m_spriteAtlasH},
    }};
    for (const auto &[label, spin] : atlasFields) {
        spin->setRange(0.0, 16384.0);
        spin->setDecimals(0);
        atlasCoordsLayout->addWidget(makeLabeledRow(label, spin, m_spriteAtlasRow));
    }
    atlasLayout->addLayout(atlasCoordsLayout);
    m_spriteSelectAtlasBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("select-rectangular")), i18n("Select Region..."), m_spriteAtlasRow);
    atlasLayout->addWidget(m_spriteSelectAtlasBtn);
    spriteForm->addRow(i18n("Atlas (px)"), m_spriteAtlasRow);

    auto *shaderRow = new QWidget(m_spriteGroup);
    auto *shaderLayout = new QHBoxLayout(shaderRow);
    shaderLayout->setContentsMargins(0, 0, 0, 0);
    m_spriteShaderEdit = new QLineEdit(shaderRow);
    makeCompactLineEdit(m_spriteShaderEdit);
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
    auto *animWarnLabel = new QLabel(i18n("No Sprite component found on this entity. Add a Sprite with a texture to display frames."), m_animNoSpriteWarning);
    animWarnLabel->setWordWrap(true);
    animWarnLayout->addWidget(animWarnLabel);
    m_animNoSpriteWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    animOuterLayout->addWidget(m_animNoSpriteWarning);

    auto *animForm = new QFormLayout();
    configureCompactForm(animForm);
    animOuterLayout->addLayout(animForm);
    m_animColumns = new QSpinBox(m_animSpriteGroup);
    m_animColumns->setRange(1, 256);
    makeCompactSpinBox(m_animColumns);
    animForm->addRow(i18n("Columns"), m_animColumns);

    m_animRows = new QSpinBox(m_animSpriteGroup);
    m_animRows->setRange(1, 256);
    makeCompactSpinBox(m_animRows);
    animForm->addRow(i18n("Rows"), m_animRows);

    m_animAutoplay = new QCheckBox(i18n("Autoplay"), m_animSpriteGroup);
    animForm->addRow(QString(), m_animAutoplay);

    m_animDefaultClip = new QComboBox(m_animSpriteGroup);
    makeCompactComboBox(m_animDefaultClip);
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
    makeCompactComboBox(m_animPreviewClip);
    previewControls->addWidget(m_animPreviewClip, 1);
    m_animPreviewPlayButton = new QToolButton(previewBox);
    m_animPreviewPlayButton->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
    m_animPreviewPlayButton->setToolTip(i18n("Play"));
    m_animPreviewPlayButton->setAutoRaise(true);
    previewControls->addWidget(m_animPreviewPlayButton);
    m_animPreviewStopButton = new QToolButton(previewBox);
    m_animPreviewStopButton->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-stop")));
    m_animPreviewStopButton->setToolTip(i18n("Stop"));
    m_animPreviewStopButton->setAutoRaise(true);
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
    configureCompactForm(apForm);
    m_animPlayerAutoplay = new QCheckBox(i18n("Autoplay"), m_animPlayerGroup);
    apForm->addRow(QString(), m_animPlayerAutoplay);
    m_animPlayerDefaultClip = new QComboBox(m_animPlayerGroup);
    makeCompactComboBox(m_animPlayerDefaultClip);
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
    configureCompactForm(camForm);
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
    makeCompactComboBox(m_camFollowTarget);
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
    camForm->addRow(i18n("Shake Rot."), m_camShakeMaxRotation);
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
    auto *colWarnLabel =
        new QLabel(i18n("No parent physics body entity found. This collider only defines a shape and will not simulate or collide on its own."),
                   m_colNoBodyWarning);
    colWarnLabel->setWordWrap(true);
    colWarnLayout->addWidget(colWarnLabel);
    m_colNoBodyWarning->setStyleSheet(
        QStringLiteral("background-color: rgba(245, 194, 17, 0.18); border: 1px solid rgba(245, 194, 17, 0.5); border-radius: 4px;"));
    colOuterLayout->addWidget(m_colNoBodyWarning);
    auto *colForm = new QFormLayout();
    configureCompactForm(colForm);
    colOuterLayout->addLayout(colForm);
    m_colShape = new QComboBox(m_colliderGroup);
    makeCompactComboBox(m_colShape);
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
    auto *areaWarnLabel = new QLabel(i18n("No Collider 2D child entity attached. This area will not detect overlaps."), m_areaNoColliderWarning);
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
    configureCompactForm(areaForm);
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
    auto *cbWarnLabel = new QLabel(i18n("No Collider 2D child entity attached. This body will not collide with anything."), m_cbNoColliderWarning);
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
    configureCompactForm(cbForm);
    m_cbMotionMode = new QComboBox(m_characterBodyGroup);
    makeCompactComboBox(m_cbMotionMode);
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
    cbForm->addRow(i18n("Wall Angle"), m_cbWallMinSlideAngle);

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
    auto *sbWarnLabel = new QLabel(i18n("No Collider 2D child entity attached. This body will not collide with anything."), m_sbNoColliderWarning);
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
    configureCompactForm(sbForm);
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
    sbForm->addRow(i18n("Linear Vel"), sbLinRow);
    m_sbConstAng = createSpinBox(0.0, 0.1);
    sbForm->addRow(i18n("Angular Vel"), m_sbConstAng);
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
    auto *abWarnLabel = new QLabel(i18n("No Collider 2D child entity attached. This body will not collide with anything."), m_abNoColliderWarning);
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
    configureCompactForm(abForm);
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
    auto *warnLabel = new QLabel(i18n("No Collider 2D child entity attached. This body will not collide with anything."), m_rbNoColliderWarning);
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
    configureCompactForm(rbForm);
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
    configureCompactForm(audioForm);
    auto *audioPathRow = new QWidget(m_audioSourceGroup);
    auto *audioPathLayout = new QHBoxLayout(audioPathRow);
    audioPathLayout->setContentsMargins(0, 0, 0, 0);
    m_audioPathEdit = new QLineEdit(audioPathRow);
    makeCompactLineEdit(m_audioPathEdit);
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
    configureCompactForm(sceneInstForm);
    auto *sceneInstPathRow = new QWidget(m_sceneInstanceGroup);
    auto *sceneInstPathLayout = new QHBoxLayout(sceneInstPathRow);
    sceneInstPathLayout->setContentsMargins(0, 0, 0, 0);
    m_sceneInstancePathEdit = new QLineEdit(sceneInstPathRow);
    makeCompactLineEdit(m_sceneInstancePathEdit);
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

    m_sceneInstanceStructuralWidget = new QWidget(m_sceneInstanceGroup);
    auto *structuralLayout = new QVBoxLayout(m_sceneInstanceStructuralWidget);
    structuralLayout->setContentsMargins(0, 4, 0, 0);
    structuralLayout->setSpacing(4);
    auto *structuralTitle = new QLabel(i18n("Structural Overrides"), m_sceneInstanceStructuralWidget);
    QFont structuralTitleFont = structuralTitle->font();
    structuralTitleFont.setBold(true);
    structuralTitle->setFont(structuralTitleFont);
    structuralLayout->addWidget(structuralTitle);

    m_sceneInstanceTargetCombo = new QComboBox(m_sceneInstanceStructuralWidget);
    makeCompactComboBox(m_sceneInstanceTargetCombo);
    structuralLayout->addWidget(m_sceneInstanceTargetCombo);

    auto *structuralButtonsLayout = new QHBoxLayout();
    structuralButtonsLayout->setContentsMargins(0, 0, 0, 0);
    auto *addCompOverrideBtn = new QToolButton(m_sceneInstanceStructuralWidget);
    addCompOverrideBtn->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    addCompOverrideBtn->setToolTip(i18n("Add component override"));
    addCompOverrideBtn->setAutoRaise(true);
    addCompOverrideBtn->setPopupMode(QToolButton::InstantPopup);
    auto *addCompOverrideMenu = new QMenu(addCompOverrideBtn);
    auto registerAddOverride = [this, addCompOverrideMenu](const QString &label, kaira::shared::OverrideComponentData sample) {
        QAction *action = addCompOverrideMenu->addAction(label);
        connect(action, &QAction::triggered, this, [this, label, sample = std::move(sample)]() {
            const auto targetPath = parseTargetPathData(m_sceneInstanceTargetCombo->currentData());
            if (!targetPath.empty()) {
                addSceneInstanceComponentOverride(targetPath, sample, label);
            }
        });
    };
    registerAddOverride(i18n("Sprite"), kaira::shared::SpriteComponent{});
    registerAddOverride(i18n("Animated Sprite 2D"), kaira::shared::AnimatedSprite2DComponent{});
    registerAddOverride(i18n("Animation Player"), kaira::shared::AnimationPlayerComponent{});
    registerAddOverride(i18n("Camera 2D"), kaira::shared::Camera2DComponent{});
    registerAddOverride(i18n("Collider 2D"), kaira::shared::Collider2DComponent{});
    registerAddOverride(i18n("Area 2D"), kaira::shared::Area2DComponent{});
    registerAddOverride(i18n("Static Body 2D"), kaira::shared::StaticBody2DComponent{});
    registerAddOverride(i18n("Animatable Body 2D"), kaira::shared::AnimatableBody2DComponent{});
    registerAddOverride(i18n("Character Body 2D"), kaira::shared::CharacterBody2DComponent{});
    registerAddOverride(i18n("Rigid Body 2D"), kaira::shared::RigidBody2DComponent{});
    registerAddOverride(i18n("Audio Source"), kaira::shared::AudioSourceComponent{});
    registerAddOverride(i18n("Script"), kaira::shared::ScriptComponent{});
    registerAddOverride(i18n("Tilemap"), kaira::shared::TilemapComponent{});
    registerAddOverride(i18n("Particle Emitter 2D"), kaira::shared::ParticleEmitter2DComponent{});
    registerAddOverride(i18n("Point Light 2D"), kaira::shared::PointLight2DComponent{});
    registerAddOverride(i18n("Directional Light 2D"), kaira::shared::DirectionalLight2DComponent{});
    registerAddOverride(i18n("Light Occluder 2D"), kaira::shared::LightOccluder2DComponent{});
    addCompOverrideBtn->setMenu(addCompOverrideMenu);

    auto *removeCompOverrideBtn = new QToolButton(m_sceneInstanceStructuralWidget);
    removeCompOverrideBtn->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
    removeCompOverrideBtn->setToolTip(i18n("Remove component override"));
    removeCompOverrideBtn->setAutoRaise(true);
    removeCompOverrideBtn->setPopupMode(QToolButton::InstantPopup);
    m_sceneInstanceRemoveCompMenu = new QMenu(removeCompOverrideBtn);
    removeCompOverrideBtn->setMenu(m_sceneInstanceRemoveCompMenu);

    connect(m_sceneInstanceRemoveCompMenu, &QMenu::aboutToShow, this, [this]() {
        m_sceneInstanceRemoveCompMenu->clear();
        if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
            return;
        }
        const auto *entity = m_scene->findEntity(m_entityId);
        const auto *sceneInstance = entity ? entity->getComponent<kaira::shared::SceneInstanceComponent>() : nullptr;
        if (sceneInstance == nullptr || sceneInstance->scenePath.empty()) {
            return;
        }
        const auto targetPath = parseTargetPathData(m_sceneInstanceTargetCombo->currentData());
        if (targetPath.empty()) {
            return;
        }

        kaira::shared::Scene tempRoot;
        tempRoot.name = "OverridePreview";
        auto &tempInst = tempRoot.createEntity("Instance");
        tempInst.setComponent(*sceneInstance);
        const auto loader = [this](const std::string &path, kaira::shared::Scene &outScene) {
            return kaira::shared::loadScene(resolveInstancePath(m_projectRoot, path).toStdString(), outScene);
        };
        const auto resolved = kaira::shared::resolveScene(tempRoot, loader);
        if (!resolved.ok) {
            return;
        }
        const kaira::shared::Entity *targetEntity = nullptr;
        for (const auto &candidate : resolved.resolved.scene.entities) {
            const auto it = resolved.resolved.provenance.find(candidate.id);
            if (it != resolved.resolved.provenance.end() && it->second.localPath == targetPath) {
                targetEntity = &candidate;
                break;
            }
        }
        if (targetEntity == nullptr) {
            return;
        }
        bool addedAny = false;
        for (const auto &comp : targetEntity->components) {
            std::visit(
                [this, &targetPath, &addedAny](const auto &inner) {
                    using T = std::decay_t<decltype(inner)>;
                    if constexpr (!std::is_same_v<T, kaira::shared::SceneInstanceComponent>) {
                        const std::string typeName = overrideComponentTypeName(inner);
                        const QString qTypeName = QString::fromStdString(typeName);
                        QAction *action = m_sceneInstanceRemoveCompMenu->addAction(qTypeName);
                        connect(action, &QAction::triggered, this, [this, targetPath, typeName, qTypeName]() {
                            removeSceneInstanceComponentOverride(targetPath, typeName, qTypeName);
                        });
                        addedAny = true;
                    }
                },
                comp);
        }
        if (!addedAny) {
            QAction *emptyAction = m_sceneInstanceRemoveCompMenu->addAction(i18n("No removable components"));
            emptyAction->setEnabled(false);
        }
    });

    structuralButtonsLayout->addWidget(addCompOverrideBtn);
    structuralButtonsLayout->addWidget(removeCompOverrideBtn);
    structuralButtonsLayout->addStretch();
    structuralLayout->addLayout(structuralButtonsLayout);
    m_sceneInstanceStructuralWidget->setVisible(false);
    sceneInstOuterLayout->addWidget(m_sceneInstanceStructuralWidget);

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
    configureCompactForm(tilemapForm);
    auto *tilemapPathRow = new QWidget(m_tilemapGroup);
    auto *tilemapPathLayout = new QHBoxLayout(tilemapPathRow);
    tilemapPathLayout->setContentsMargins(0, 0, 0, 0);
    m_tilemapPathEdit = new QLineEdit(tilemapPathRow);
    makeCompactLineEdit(m_tilemapPathEdit);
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
    m_tilemapPixelsPerUnit->setSpecialValueText(i18n("Auto"));
    m_tilemapPixelsPerUnit->setToolTip(i18n("0 uses the map tile width automatically"));
    tilemapForm->addRow(i18n("Pixels / Unit"), m_tilemapPixelsPerUnit);

    m_tilemapBaseLayer = new QSpinBox(m_tilemapGroup);
    m_tilemapBaseLayer->setRange(-1000, 1000);
    makeCompactSpinBox(m_tilemapBaseLayer);
    tilemapForm->addRow(i18n("Base Layer"), m_tilemapBaseLayer);

    m_tilemapGenerateCollision = new QCheckBox(i18n("Generate Collision"), m_tilemapGroup);
    m_tilemapGenerateCollision->setChecked(true);
    tilemapForm->addRow(QString(), m_tilemapGenerateCollision);

    m_tilemapVisible = new QCheckBox(i18n("Visible"), m_tilemapGroup);
    m_tilemapVisible->setChecked(true);
    tilemapForm->addRow(QString(), m_tilemapVisible);

    auto *tilemapTintRow = new QWidget(m_tilemapGroup);
    auto *tilemapTintLayout = new QVBoxLayout(tilemapTintRow);
    tilemapTintLayout->setContentsMargins(0, 0, 0, 0);
    tilemapTintLayout->setSpacing(2);
    m_tilemapTintR = createSpinBox(1.0, 0.05);
    m_tilemapTintG = createSpinBox(1.0, 0.05);
    m_tilemapTintB = createSpinBox(1.0, 0.05);
    m_tilemapTintA = createSpinBox(1.0, 0.05);
    const std::array<std::pair<QString, QDoubleSpinBox *>, 4> tilemapTintFields{{
        {i18n("R"), m_tilemapTintR},
        {i18n("G"), m_tilemapTintG},
        {i18n("B"), m_tilemapTintB},
        {i18n("A"), m_tilemapTintA},
    }};
    for (const auto &[label, box] : tilemapTintFields) {
        box->setRange(0.0, 1.0);
        tilemapTintLayout->addWidget(makeLabeledRow(label, box, tilemapTintRow));
    }
    tilemapForm->addRow(i18n("Tint (RGBA)"), tilemapTintRow);

    m_tilemapTextureFilter = new QComboBox(m_tilemapGroup);
    makeCompactComboBox(m_tilemapTextureFilter);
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
    configureCompactForm(emissionForm);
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
    makeCompactSpinBox(m_particleMaxParticles);
    emissionForm->addRow(i18n("Max Particles"), m_particleMaxParticles);

    m_particleEmissionRate = createSpinBox(20.0, 1.0);
    m_particleEmissionRate->setRange(0.0, 2000.0);
    emissionForm->addRow(i18n("Emission Rate"), m_particleEmissionRate);

    m_particleBurstCount = new QSpinBox(emissionGroup);
    m_particleBurstCount->setRange(0, 4096);
    makeCompactSpinBox(m_particleBurstCount);
    emissionForm->addRow(i18n("Burst Count"), m_particleBurstCount);

    emissionForm->addRow(i18n("Lifetime"), makeParticlePair(m_particleLifetimeMin, m_particleLifetimeMax, 0.5, 1.0, 0.05, i18n(" s")));
    m_particleLifetimeMin->setRange(0.01, 60.0);
    m_particleLifetimeMax->setRange(0.01, 60.0);
    particleOuterLayout->addWidget(emissionGroup);

    // spawn & motion subgroup
    auto *motionGroup = new QGroupBox(i18n("Spawn & Motion"), m_particleGroup);
    auto *motionForm = new QFormLayout(motionGroup);
    configureCompactForm(motionForm);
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

    motionForm->addRow(i18n("Rotation"), makeParticlePair(m_particleRotationMin, m_particleRotationMax, 0.0, 0.0, 5.0, QStringLiteral("°")));
    motionForm->addRow(i18n("Ang. Vel"), makeParticlePair(m_particleAngVelMin, m_particleAngVelMax, 0.0, 0.0, 5.0, QStringLiteral("°/s")));
    particleOuterLayout->addWidget(motionGroup);

    // appearance subgroup
    auto *appearanceGroup = new QGroupBox(i18n("Appearance"), m_particleGroup);
    auto *appearanceForm = new QFormLayout(appearanceGroup);
    configureCompactForm(appearanceForm);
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
    makeCompactSpinBox(m_particleLayer);
    appearanceForm->addRow(i18n("Layer"), m_particleLayer);

    auto *particleTexRow = new QWidget(appearanceGroup);
    auto *particleTexLayout = new QHBoxLayout(particleTexRow);
    particleTexLayout->setContentsMargins(0, 0, 0, 0);
    m_particleTextureEdit = new QLineEdit(particleTexRow);
    makeCompactLineEdit(m_particleTextureEdit);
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
    configureCompactForm(m_scriptPropsForm);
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
    configureCompactForm(plForm);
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
    configureCompactForm(dlForm);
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
    m_occluderMatchColliderBtn = new QToolButton(m_occluderGroup);
    m_occluderMatchColliderBtn->setIcon(QIcon::fromTheme(QStringLiteral("snap-bounding-box")));
    m_occluderMatchColliderBtn->setAutoRaise(true);
    m_occluderMatchColliderBtn->setToolTip(i18n("Match Collider: copy shape, offset, and size/radius from sibling Collider 2D"));
    m_occluderMatchSpriteBtn = new QToolButton(m_occluderGroup);
    m_occluderMatchSpriteBtn->setIcon(QIcon::fromTheme(QStringLiteral("insert-image")));
    m_occluderMatchSpriteBtn->setAutoRaise(true);
    m_occluderMatchSpriteBtn->setToolTip(i18n("Match Sprite: set Box size from sibling Sprite"));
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
    configureCompactForm(occForm);
    occluderOuter->addLayout(occForm);
    m_occluderEnabled = new QCheckBox(i18n("Enabled"), m_occluderGroup);
    occForm->addRow(QString(), m_occluderEnabled);
    m_occluderShape = new QComboBox(m_occluderGroup);
    makeCompactComboBox(m_occluderShape);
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
    auto *addVertBtn = new QToolButton(m_occluderPolygonContainer);
    addVertBtn->setIcon(QIcon::fromTheme(QStringLiteral("polygon-add-nodes"), QIcon::fromTheme(QStringLiteral("list-add"))));
    addVertBtn->setAutoRaise(true);
    addVertBtn->setToolTip(i18n("Add vertex"));
    auto *resetSquareBtn = new QToolButton(m_occluderPolygonContainer);
    resetSquareBtn->setIcon(QIcon::fromTheme(QStringLiteral("draw-rectangle")));
    resetSquareBtn->setAutoRaise(true);
    resetSquareBtn->setToolTip(i18n("Reset polygon to square"));
    auto *reverseWindingBtn = new QToolButton(m_occluderPolygonContainer);
    reverseWindingBtn->setIcon(QIcon::fromTheme(QStringLiteral("path-reverse"), QIcon::fromTheme(QStringLiteral("reverse"))));
    reverseWindingBtn->setAutoRaise(true);
    reverseWindingBtn->setToolTip(i18n("Reverse polygon winding"));
    polyHeader->addWidget(addVertBtn);
    polyHeader->addWidget(resetSquareBtn);
    polyHeader->addWidget(reverseWindingBtn);
    polyHeader->addStretch();
    polyLayout->addLayout(polyHeader);
    auto *vertsListWidget = new QWidget(m_occluderPolygonContainer);
    m_occluderVerticesLayout = new QVBoxLayout(vertsListWidget);
    m_occluderVerticesLayout->setContentsMargins(0, 2, 0, 0);
    m_occluderVerticesLayout->setSpacing(2);
    polyLayout->addWidget(vertsListWidget);
    occluderOuter->addWidget(m_occluderPolygonContainer);
    componentsLayout->addWidget(m_occluderGroup);

    connect(m_occluderMatchColliderBtn, &QToolButton::clicked, this, &InspectorWidget::onMatchOccluderToCollider);
    connect(m_occluderMatchSpriteBtn, &QToolButton::clicked, this, &InspectorWidget::onMatchOccluderToSprite);
    connect(addVertBtn, &QToolButton::clicked, this, &InspectorWidget::onAddOccluderVertex);
    connect(resetSquareBtn, &QToolButton::clicked, this, &InspectorWidget::onResetOccluderSquare);
    connect(reverseWindingBtn, &QToolButton::clicked, this, &InspectorWidget::onReverseOccluderWinding);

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
    connect(m_animPreviewPlayButton, &QToolButton::clicked, this, &InspectorWidget::onPreviewPlayPause);
    connect(m_animPreviewStopButton, &QToolButton::clicked, this, &InspectorWidget::onPreviewStop);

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

void InspectorWidget::makeCompactSpinBox(QAbstractSpinBox *box, int minWidth)
{
    // qt spin boxes ignore setMinimumWidth() as a shrink override unless policy is Ignored
    box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    box->setMinimumWidth(minWidth);
}

void InspectorWidget::makeCompactComboBox(QComboBox *combo, int minWidth)
{
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(6);
    combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    combo->setMinimumWidth(minWidth);
}

void InspectorWidget::makeCompactLineEdit(QLineEdit *edit, int minWidth)
{
    edit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    edit->setMinimumWidth(minWidth);
}

void InspectorWidget::configureCompactForm(QFormLayout *form)
{
    form->setHorizontalSpacing(6);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
}

QWidget *InspectorWidget::makeLabeledRow(const QString &labelText, QWidget *field, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    auto *label = new QLabel(labelText, row);
    label->setMinimumWidth(14);
    layout->addWidget(label);
    layout->addWidget(field, 1);
    return row;
}

QDoubleSpinBox *InspectorWidget::createSpinBox(double value, double step)
{
    auto *box = new QDoubleSpinBox(m_editorContainer);
    box->setRange(-100000.0, 100000.0);
    box->setDecimals(3);
    box->setSingleStep(step);
    box->setValue(value);
    makeCompactSpinBox(box);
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
    m_form->setRowVisible(m_entityFlagsRow, isEntity);
    m_form->setRowVisible(m_posRow, isEntity);
    m_form->setRowVisible(m_rot, isEntity);
    m_form->setRowVisible(m_scaleRow, isEntity);
    m_form->setRowVisible(m_scriptRow, isEntity);
    m_form->setRowVisible(m_entityCountLabel, isScene);
}

void InspectorWidget::setUndoStack(QUndoStack *undoStack)
{
    m_undoStack = undoStack;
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
    m_entityVisibleCheck->setChecked(entity->visible);
    m_entityEnabledCheck->setChecked(entity->enabled);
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
            action->setToolTip(i18n("Already attached to this entity"));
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
            action->setToolTip(i18n("Already attached to this entity"));
            return;
        }
        if (entityHasBody) {
            action->setEnabled(false);
            action->setToolTip(i18n("Only one physics body type can be attached per entity"));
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
        scriptAction->setToolTip(i18n("Already attached to this entity"));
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
        updateSceneInstanceStructuralControls(*sceneInstance);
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
        totalOverrides += entityOverride.properties.size() + entityOverride.removedComponents.size() + entityOverride.addedComponents.size();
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

    const auto addOverrideRow = [this, listLayout](const QString &rowText, const QString &tooltip, std::function<void()> onRevert) {
        auto *rowWidget = new QWidget(m_sceneInstanceOverridesList);
        auto *rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);

        auto *label = new QLabel(rowText, rowWidget);
        label->setWordWrap(true);
        rowLayout->addWidget(label, 1);

        auto *revertButton = new QToolButton(rowWidget);
        revertButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
        revertButton->setToolTip(tooltip);
        revertButton->setAutoRaise(true);
        connect(revertButton, &QToolButton::clicked, this, std::move(onRevert));
        rowLayout->addWidget(revertButton);
        listLayout->addWidget(rowWidget);
    };

    for (std::size_t overrideIndex = 0; overrideIndex < sceneInstance.overrides.size(); ++overrideIndex) {
        const auto &entityOverride = sceneInstance.overrides[overrideIndex];
        const QString targetPathLabel = encodeTargetPathData(entityOverride.targetPath);

        for (std::size_t removedIndex = 0; removedIndex < entityOverride.removedComponents.size(); ++removedIndex) {
            const auto &typeName = entityOverride.removedComponents[removedIndex];
            const QString rowText = QStringLiteral("%1 · -%2").arg(targetPathLabel, QString::fromStdString(typeName));
            addOverrideRow(rowText, i18n("Revert removed component override"), [this, overrideIndex, removedIndex]() {
                revertSceneInstanceRemovedComponent(overrideIndex, removedIndex);
            });
        }

        for (std::size_t addedIndex = 0; addedIndex < entityOverride.addedComponents.size(); ++addedIndex) {
            const std::string typeName = overrideComponentTypeName(entityOverride.addedComponents[addedIndex]);
            const QString rowText = QStringLiteral("%1 · +%2").arg(targetPathLabel, QString::fromStdString(typeName));
            addOverrideRow(rowText, i18n("Revert added component override"), [this, overrideIndex, addedIndex]() {
                revertSceneInstanceAddedComponent(overrideIndex, addedIndex);
            });
        }

        for (std::size_t propertyIndex = 0; propertyIndex < entityOverride.properties.size(); ++propertyIndex) {
            const auto &propertyOverride = entityOverride.properties[propertyIndex];
            const QString rowText = QStringLiteral("%1 · %2").arg(targetPathLabel, QString::fromStdString(propertyOverride.property));
            addOverrideRow(rowText, i18n("Revert override"), [this, overrideIndex, propertyIndex]() {
                revertSceneInstanceOverride(overrideIndex, propertyIndex);
            });
        }
    }
}

void InspectorWidget::updateSceneInstanceStructuralControls(const kaira::shared::SceneInstanceComponent &sceneInstance)
{
    const QString previousData = m_sceneInstanceTargetCombo->currentData().toString();
    m_sceneInstanceTargetCombo->clear();

    if (sceneInstance.scenePath.empty()) {
        m_sceneInstanceStructuralWidget->setVisible(false);
        return;
    }

    kaira::shared::Scene tempRoot;
    tempRoot.name = "OverrideTargets";
    auto &tempInst = tempRoot.createEntity("Instance");
    tempInst.setComponent(sceneInstance);
    const auto loader = [this](const std::string &path, kaira::shared::Scene &outScene) {
        return kaira::shared::loadScene(resolveInstancePath(m_projectRoot, path).toStdString(), outScene);
    };
    const auto resolved = kaira::shared::resolveScene(tempRoot, loader);
    if (!resolved.ok) {
        m_sceneInstanceStructuralWidget->setVisible(false);
        return;
    }

    for (const auto &resolvedEntity : resolved.resolved.scene.entities) {
        const auto provIt = resolved.resolved.provenance.find(resolvedEntity.id);
        if (provIt == resolved.resolved.provenance.end()) {
            continue;
        }
        const QString encoded = encodeTargetPathData(provIt->second.localPath);
        const QString label = QStringLiteral("%1 (%2)").arg(QString::fromStdString(resolvedEntity.name), encoded);
        m_sceneInstanceTargetCombo->addItem(label, encoded);
    }

    const int restoreIdx = m_sceneInstanceTargetCombo->findData(previousData);
    if (restoreIdx >= 0) {
        m_sceneInstanceTargetCombo->setCurrentIndex(restoreIdx);
    }
    m_sceneInstanceStructuralWidget->setVisible(m_sceneInstanceTargetCombo->count() > 0);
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
    pruneEmptyEntityOverride(updatedInstance, overrideIndex);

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

void InspectorWidget::revertSceneInstanceRemovedComponent(std::size_t overrideIndex, std::size_t removedIndex)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existingInstance = entity ? entity->getComponent<kaira::shared::SceneInstanceComponent>() : nullptr;
    if (existingInstance == nullptr || overrideIndex >= existingInstance->overrides.size()) {
        return;
    }
    if (removedIndex >= existingInstance->overrides[overrideIndex].removedComponents.size()) {
        return;
    }

    const kaira::shared::SceneInstanceComponent previousInstance = *existingInstance;
    kaira::shared::SceneInstanceComponent updatedInstance = *existingInstance;
    auto &removed = updatedInstance.overrides[overrideIndex].removedComponents;
    removed.erase(removed.begin() + static_cast<std::ptrdiff_t>(removedIndex));
    pruneEmptyEntityOverride(updatedInstance, overrideIndex);

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         previousInstance,
                                                                                         updatedInstance,
                                                                                         i18n("Revert Removed Component Override"),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             refreshEntity(targetId);
                                                                                         }));
        return;
    }

    entity->setComponent(updatedInstance);
    refreshEntity(m_entityId);
    Q_EMIT sceneModified();
}

void InspectorWidget::revertSceneInstanceAddedComponent(std::size_t overrideIndex, std::size_t addedIndex)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existingInstance = entity ? entity->getComponent<kaira::shared::SceneInstanceComponent>() : nullptr;
    if (existingInstance == nullptr || overrideIndex >= existingInstance->overrides.size()) {
        return;
    }
    if (addedIndex >= existingInstance->overrides[overrideIndex].addedComponents.size()) {
        return;
    }

    const kaira::shared::SceneInstanceComponent previousInstance = *existingInstance;
    kaira::shared::SceneInstanceComponent updatedInstance = *existingInstance;
    auto &added = updatedInstance.overrides[overrideIndex].addedComponents;
    added.erase(added.begin() + static_cast<std::ptrdiff_t>(addedIndex));
    pruneEmptyEntityOverride(updatedInstance, overrideIndex);

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         previousInstance,
                                                                                         updatedInstance,
                                                                                         i18n("Revert Added Component Override"),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             refreshEntity(targetId);
                                                                                         }));
        return;
    }

    entity->setComponent(updatedInstance);
    refreshEntity(m_entityId);
    Q_EMIT sceneModified();
}

void InspectorWidget::addSceneInstanceComponentOverride(const std::vector<std::uint64_t> &targetPath,
                                                        const kaira::shared::OverrideComponentData &data,
                                                        const QString &label)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId || targetPath.empty()) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existingInstance = entity ? entity->getComponent<kaira::shared::SceneInstanceComponent>() : nullptr;
    if (existingInstance == nullptr) {
        return;
    }

    const kaira::shared::SceneInstanceComponent previousInstance = *existingInstance;
    kaira::shared::SceneInstanceComponent updatedInstance = *existingInstance;
    auto &entityOverride = ensureEntityOverride(updatedInstance, targetPath);
    const std::string typeName = overrideComponentTypeName(data);

    std::erase(entityOverride.removedComponents, typeName);
    bool replaced = false;
    for (auto &existingAdded : entityOverride.addedComponents) {
        if (overrideComponentTypeName(existingAdded) == typeName) {
            existingAdded = data;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        entityOverride.addedComponents.push_back(data);
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         previousInstance,
                                                                                         updatedInstance,
                                                                                         i18n("Override Add %1", label),
                                                                                         [this](kaira::shared::EntityId targetId) {
                                                                                             refreshEntity(targetId);
                                                                                         }));
        return;
    }

    entity->setComponent(updatedInstance);
    refreshEntity(m_entityId);
    Q_EMIT sceneModified();
}

void InspectorWidget::removeSceneInstanceComponentOverride(const std::vector<std::uint64_t> &targetPath, const std::string &typeName, const QString &label)
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId || targetPath.empty() || typeName.empty()) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    const auto *existingInstance = entity ? entity->getComponent<kaira::shared::SceneInstanceComponent>() : nullptr;
    if (existingInstance == nullptr) {
        return;
    }

    const kaira::shared::SceneInstanceComponent previousInstance = *existingInstance;
    kaira::shared::SceneInstanceComponent updatedInstance = *existingInstance;
    auto &entityOverride = ensureEntityOverride(updatedInstance, targetPath);

    const std::size_t erasedAdded = std::erase_if(entityOverride.addedComponents, [&typeName](const kaira::shared::OverrideComponentData &added) {
        return overrideComponentTypeName(added) == typeName;
    });
    if (erasedAdded == 0) {
        if (std::find(entityOverride.removedComponents.begin(), entityOverride.removedComponents.end(), typeName) == entityOverride.removedComponents.end()) {
            entityOverride.removedComponents.push_back(typeName);
        }
    }

    for (std::size_t i = 0; i < updatedInstance.overrides.size(); ++i) {
        if (updatedInstance.overrides[i].targetPath == targetPath) {
            pruneEmptyEntityOverride(updatedInstance, i);
            break;
        }
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(new SetComponentCommand<kaira::shared::SceneInstanceComponent>(m_scene,
                                                                                         m_entityId,
                                                                                         previousInstance,
                                                                                         updatedInstance,
                                                                                         i18n("Override Remove %1", label),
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

void InspectorWidget::onEntityFlagsEdited()
{
    if (m_updating || m_scene == nullptr || m_mode != Mode::Entity || m_entityId == kaira::shared::kInvalidEntityId) {
        return;
    }
    auto *entity = m_scene->findEntity(m_entityId);
    if (entity == nullptr) {
        return;
    }

    const bool oldVisible = entity->visible;
    const bool oldEnabled = entity->enabled;
    const bool newVisible = m_entityVisibleCheck->isChecked();
    const bool newEnabled = m_entityEnabledCheck->isChecked();
    if (oldVisible == newVisible && oldEnabled == newEnabled) {
        return;
    }

    if (m_undoStack != nullptr) {
        m_undoStack->push(
            new SetEntityFlagsCommand(m_scene, m_entityId, oldVisible, oldEnabled, newVisible, newEnabled, [this](kaira::shared::EntityId targetId) {
                refreshEntity(targetId);
            }));
    } else {
        entity->visible = newVisible;
        entity->enabled = newEnabled;
        Q_EMIT sceneModified();
    }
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

    const kaira::shared::Transform2D oldTransform = entity->transform;
    kaira::shared::Transform2D newTransform;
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
