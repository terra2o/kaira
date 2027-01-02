// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "viewporttools.h"

#include <kaira/runtime/engine.hpp>
#include <kaira/shared/scene.hpp>

#include <QElapsedTimer>
#include <QPointF>
#include <QString>
#include <QWindow>

#include <vector>

class KDirWatch;
class QUndoStack;

class ViewportWindow : public QWindow
{
    Q_OBJECT

public:
    explicit ViewportWindow(QWindow *parent = nullptr);
    ~ViewportWindow() override;

    /// sets a non-owning pointer to the scene rendered and edited in the viewport
    void setScene(kaira::shared::Scene *scene);
    /// sets the undo stack used for committed transform gizmo edits
    void setUndoStack(QUndoStack *undoStack);
    /// sets the project root directory used to resolve relative asset paths
    void setProjectRoot(const QString &path);
    /// sets the default texture sampling filter used when loading textures
    void setDefaultTextureFilter(kaira::shared::TextureFilter filter);
    /// sets the default 2D physics world gravity in m/s^2
    void setGravity(kaira::shared::Vec2 gravity);
    /// registers a callback receiving Lua script log and error messages
    void setScriptLogCallback(kaira::runtime::ScriptEngine::LogCallback callback);
    /// updates collision debug visualization options for the viewport
    void setCollisionDebugOptions(const kaira::runtime::CollisionDebugOptions &options);
    /// returns the currently active viewport manipulation tool
    [[nodiscard]] ViewportTool activeTool() const;

public Q_SLOTS:
    /// updates the currently selected entity displayed with selection outlines and gizmos
    void setSelectedEntity(kaira::shared::EntityId id);
    /// updates the currently selected entities displayed with selection outlines and shared gizmo
    void setSelectedEntities(const std::vector<kaira::shared::EntityId> &ids);
    /// switches the active viewport manipulation tool
    void setActiveTool(ViewportTool tool);
    /// applies a non-destructive property animation preview pose on top of the rendered runtime scene
    void setPropertyAnimationPreview(kaira::shared::EntityId ownerEntityId, const QString &clipName, double time);
    /// clears any active property animation preview pose
    void clearPropertyAnimationPreview();
    /// toggles live non-destructive simulation preview for a `ParticleEmitter2DComponent` entity
    void setParticlePreviewActive(kaira::shared::EntityId entityId, bool active);
    /// clears live particles and restarts the particle preview on `entityId`
    void restartParticlePreview(kaira::shared::EntityId entityId);
    /// fires an immediate burst in the particle preview on `entityId`
    void burstParticlePreview(kaira::shared::EntityId entityId);
    /// clears live particles and disables particle preview
    void clearParticlePreview();
    /// reloads a compiled SPIR-V shader in place and redraws the viewport
    void reloadShader(const QString &spvPath);
    /// enables or disables 2D lighting preview in the viewport without mutating the scene file
    void setLightingPreviewEnabled(bool enabled);

Q_SIGNALS:
    /// emitted when the user clicks an entity in the viewport, or `kInvalidEntityId` on empty space
    void entitySelected(kaira::shared::EntityId id);
    /// emitted when selection changes via click, modifier click, or marquee box selection
    void entitiesSelected(const std::vector<kaira::shared::EntityId> &ids);
    /// emitted during or after a gizmo drag so the inspector stays in sync
    void entityTransformChanged(kaira::shared::EntityId id);
    /// emitted during or after a multi-entity gizmo drag so the inspector stays in sync
    void entitiesTransformChanged(const std::vector<kaira::shared::EntityId> &ids);
    /// emitted when a gizmo edit is committed, undone, or redone
    void sceneModified();

protected:
    void exposeEvent(QExposeEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool event(QEvent *event) override;

private:
    bool initEngine();
    void instantiateCurrentScene();
    kaira::runtime::NativeWindowHandle nativeHandle() const;
    void renderNow();
    void panByPixels(const QPointF &pixelDelta);
    void zoomAt(const QPointF &pixelPos, float factor);
    kaira::shared::Vec2 screenToWorld(const QPointF &pixelPos) const;
    void cancelGizmoDrag();
    void commitGizmoDrag();
    void cancelMarquee();
    void applySingleClickSelection(kaira::shared::EntityId picked, Qt::KeyboardModifiers modifiers);
    void applyMarqueeSelection(const QPointF &startPos, const QPointF &endPos, Qt::KeyboardModifiers modifiers);
    void updateHoverCursor();
    void onWatchedFileChanged(const QString &path);
    void applyPropertyAnimationPreview();
    void applyParticlePreview();
    kaira::shared::EntityId pickEntityAt(const QPointF &pixelPos) const;

    struct PropertyAnimationPreviewState {
        bool active = false;
        kaira::shared::EntityId ownerEntityId = kaira::shared::kInvalidEntityId;
        std::string clipName;
        double time = 0.0;
    };

    struct ParticlePreviewState {
        bool active = false;
        kaira::shared::EntityId entityId = kaira::shared::kInvalidEntityId;
        kaira::runtime::ParticleEmitter2DComponent simState{};
        bool initialized = false;
        bool restartPending = false;
        bool burstPending = false;
        QElapsedTimer timer;
    };

    kaira::runtime::Engine m_engine;
    kaira::shared::Scene *m_scene = nullptr;
    QUndoStack *m_undoStack = nullptr;
    KDirWatch *m_mapWatch = nullptr;
    QString m_projectRoot;
    kaira::runtime::ScriptEngine::LogCallback m_scriptLogCallback;
    kaira::runtime::CollisionDebugOptions m_collisionDebugOptions{};
    kaira::shared::Vec2 m_gravity = kaira::shared::kDefaultGravity;
    std::vector<kaira::shared::EntityId> m_selectedEntityIds;
    PropertyAnimationPreviewState m_animPreview{};
    ParticlePreviewState m_particlePreview{};
    ViewportTool m_activeTool = ViewportTool::Select;
    GizmoHandle m_hoveredHandle = GizmoHandle::None;
    MultiGizmoDragState m_dragState{};
    bool m_isDraggingGizmo = false;
    bool m_marqueePending = false;
    bool m_isMarqueeSelecting = false;
    QPointF m_marqueeStartPos;
    QPointF m_marqueeCurrentPos;
    Qt::KeyboardModifiers m_marqueeModifiers = Qt::NoModifier;
    QPointF m_lastMousePos;
    bool m_hasLastMousePos = false;
    bool m_isPanning = false;
    bool m_spaceHeld = false;
    bool m_lightingPreviewEnabled = true;
    bool m_initFailed = false;
};
