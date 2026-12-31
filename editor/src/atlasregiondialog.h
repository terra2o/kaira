// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/shared/components.hpp>

#include <QDialog>
#include <QImage>
#include <QRect>

class QCheckBox;
class QComboBox;
class QLabel;
class QScrollArea;
class QSpinBox;

class AtlasCanvasWidget;

class AtlasRegionDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AtlasRegionDialog(const QImage &image, const kaira::shared::SpriteAtlasRegion &initialRegion, QWidget *parent = nullptr);

    [[nodiscard]] kaira::shared::SpriteAtlasRegion selectedRegion() const;

private Q_SLOTS:
    void onSpinBoxChanged();
    void onCanvasSelectionChanged(const QRect &rect);
    void onGridSettingsChanged();
    void onZoomChanged(int index);
    void onSelectFullTexture();

private:
    void syncSpinBoxesFromRect(const QRect &rect);
    void updateStatusLabel(const QRect &rect);
    void applyZoom();

    QImage m_image;
    AtlasCanvasWidget *m_canvas = nullptr;
    QScrollArea *m_scrollArea = nullptr;
    QComboBox *m_zoomCombo = nullptr;
    QSpinBox *m_xSpin = nullptr;
    QSpinBox *m_ySpin = nullptr;
    QSpinBox *m_wSpin = nullptr;
    QSpinBox *m_hSpin = nullptr;
    QCheckBox *m_snapCheck = nullptr;
    QSpinBox *m_gridWSpin = nullptr;
    QSpinBox *m_gridHSpin = nullptr;
    QLabel *m_statusLabel = nullptr;
    bool m_updating = false;
};
