// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "atlasregiondialog.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

class AtlasCanvasWidget : public QWidget
{
    Q_OBJECT

public:
    explicit AtlasCanvasWidget(const QImage &image, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_image(image)
    {
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        updateWidgetSize();
    }

    void setZoom(double zoom)
    {
        m_zoom = std::clamp(zoom, 0.25, 16.0);
        updateWidgetSize();
        update();
    }

    [[nodiscard]] double zoom() const
    {
        return m_zoom;
    }

    void setSelection(const QRect &rect)
    {
        m_selection = clampToImage(rect);
        update();
    }

    [[nodiscard]] QRect selection() const
    {
        return m_selection;
    }

    void setGrid(bool enabled, int cellW, int cellH)
    {
        m_snapToGrid = enabled;
        m_gridW = std::max(1, cellW);
        m_gridH = std::max(1, cellH);
        update();
    }

Q_SIGNALS:
    void selectionChanged(const QRect &rect);
    void zoomStepRequested(int deltaSteps);

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

        const int drawW = static_cast<int>(std::lround(m_image.width() * m_zoom));
        const int drawH = static_cast<int>(std::lround(m_image.height() * m_zoom));
        const QRect imageRect(0, 0, drawW, drawH);

        // checkerboard backing for transparent spritesheet regions
        const int tileSize = 10;
        const QColor lightTile(210, 210, 210);
        const QColor darkTile(165, 165, 165);
        for (int y = 0; y < drawH; y += tileSize) {
            for (int x = 0; x < drawW; x += tileSize) {
                const bool isLight = ((x / tileSize) + (y / tileSize)) % 2 == 0;
                painter.fillRect(x, y, std::min(tileSize, drawW - x), std::min(tileSize, drawH - y), isLight ? lightTile : darkTile);
            }
        }

        painter.drawImage(imageRect, m_image);

        if (m_snapToGrid) {
            QPen gridPen(QColor(255, 255, 255, 90), 1.0, Qt::DotLine);
            painter.setPen(gridPen);
            for (int gx = m_gridW; gx < m_image.width(); gx += m_gridW) {
                const int px = static_cast<int>(std::lround(gx * m_zoom));
                painter.drawLine(px, 0, px, drawH);
            }
            for (int gy = m_gridH; gy < m_image.height(); gy += m_gridH) {
                const int py = static_cast<int>(std::lround(gy * m_zoom));
                painter.drawLine(0, py, drawW, py);
            }
        }

        if (m_selection.isValid() && !m_selection.isEmpty()) {
            const QRect selRect(static_cast<int>(std::lround(m_selection.x() * m_zoom)),
                                static_cast<int>(std::lround(m_selection.y() * m_zoom)),
                                static_cast<int>(std::lround(m_selection.width() * m_zoom)),
                                static_cast<int>(std::lround(m_selection.height() * m_zoom)));

            // dim unselected areas so the picked sprite pops out
            const QColor dimColor(0, 0, 0, 120);
            painter.fillRect(QRect(0, 0, drawW, selRect.top()), dimColor);
            painter.fillRect(QRect(0, selRect.bottom() + 1, drawW, drawH - selRect.bottom() - 1), dimColor);
            painter.fillRect(QRect(0, selRect.top(), selRect.left(), selRect.height()), dimColor);
            painter.fillRect(QRect(selRect.right() + 1, selRect.top(), drawW - selRect.right() - 1, selRect.height()), dimColor);

            painter.setPen(QPen(QColor(0, 0, 0, 200), 2.0));
            painter.drawRect(selRect.adjusted(0, 0, -1, -1));
            painter.setPen(QPen(palette().highlight().color(), 1.0, Qt::DashLine));
            painter.drawRect(selRect.adjusted(0, 0, -1, -1));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || m_image.isNull()) {
            QWidget::mousePressEvent(event);
            return;
        }
        m_dragging = true;
        m_dragAnchor = widgetToImagePixel(event->position());
        updateDragSelection(m_dragAnchor);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_dragging) {
            QWidget::mouseMoveEvent(event);
            return;
        }
        updateDragSelection(widgetToImagePixel(event->position()));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_dragging) {
            m_dragging = false;
            updateDragSelection(widgetToImagePixel(event->position()));
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        if (event->angleDelta().y() != 0) {
            Q_EMIT zoomStepRequested(event->angleDelta().y() > 0 ? 1 : -1);
            event->accept();
            return;
        }
        QWidget::wheelEvent(event);
    }

private:
    void updateWidgetSize()
    {
        if (m_image.isNull()) {
            setFixedSize(1, 1);
            return;
        }
        setFixedSize(std::max(1, static_cast<int>(std::lround(m_image.width() * m_zoom))),
                     std::max(1, static_cast<int>(std::lround(m_image.height() * m_zoom))));
    }

    [[nodiscard]] QPoint widgetToImagePixel(const QPointF &pos) const
    {
        const int px = static_cast<int>(std::floor(pos.x() / m_zoom));
        const int py = static_cast<int>(std::floor(pos.y() / m_zoom));
        return QPoint(std::clamp(px, 0, std::max(0, m_image.width() - 1)), std::clamp(py, 0, std::max(0, m_image.height() - 1)));
    }

    [[nodiscard]] QRect clampToImage(const QRect &rect) const
    {
        if (m_image.isNull() || rect.width() <= 0 || rect.height() <= 0) {
            return {};
        }
        const int x = std::clamp(rect.x(), 0, m_image.width() - 1);
        const int y = std::clamp(rect.y(), 0, m_image.height() - 1);
        const int w = std::clamp(rect.width(), 1, m_image.width() - x);
        const int h = std::clamp(rect.height(), 1, m_image.height() - y);
        return QRect(x, y, w, h);
    }

    void updateDragSelection(const QPoint &currentPixel)
    {
        QRect raw;
        if (m_snapToGrid) {
            const int cellX0 = (m_dragAnchor.x() / m_gridW) * m_gridW;
            const int cellY0 = (m_dragAnchor.y() / m_gridH) * m_gridH;
            const int cellX1 = (currentPixel.x() / m_gridW) * m_gridW;
            const int cellY1 = (currentPixel.y() / m_gridH) * m_gridH;
            const int left = std::min(cellX0, cellX1);
            const int top = std::min(cellY0, cellY1);
            const int right = std::max(cellX0, cellX1) + m_gridW;
            const int bottom = std::max(cellY0, cellY1) + m_gridH;
            raw = QRect(left, top, right - left, bottom - top);
        } else {
            const int left = std::min(m_dragAnchor.x(), currentPixel.x());
            const int top = std::min(m_dragAnchor.y(), currentPixel.y());
            const int right = std::max(m_dragAnchor.x(), currentPixel.x()) + 1;
            const int bottom = std::max(m_dragAnchor.y(), currentPixel.y()) + 1;
            raw = QRect(left, top, right - left, bottom - top);
        }
        const QRect clamped = clampToImage(raw);
        if (clamped != m_selection) {
            m_selection = clamped;
            update();
            Q_EMIT selectionChanged(m_selection);
        }
    }

    QImage m_image;
    double m_zoom = 2.0;
    QRect m_selection;
    bool m_dragging = false;
    QPoint m_dragAnchor;
    bool m_snapToGrid = false;
    int m_gridW = 16;
    int m_gridH = 16;
};

AtlasRegionDialog::AtlasRegionDialog(const QImage &image, const kaira::shared::SpriteAtlasRegion &initialRegion, QWidget *parent)
    : QDialog(parent)
    , m_image(image)
{
    setWindowTitle(i18n("Select Atlas Region"));
    resize(780, 560);

    auto *mainLayout = new QVBoxLayout(this);

    auto *topBar = new QHBoxLayout();
    topBar->addWidget(new QLabel(i18n("Zoom:"), this));
    m_zoomCombo = new QComboBox(this);
    m_zoomCombo->addItem(i18n("Fit"), 0.0);
    m_zoomCombo->addItem(i18n("100%"), 1.0);
    m_zoomCombo->addItem(i18n("200%"), 2.0);
    m_zoomCombo->addItem(i18n("400%"), 4.0);
    m_zoomCombo->addItem(i18n("800%"), 8.0);
    m_zoomCombo->setCurrentIndex(2);
    topBar->addWidget(m_zoomCombo);

    topBar->addSpacing(12);
    m_snapCheck = new QCheckBox(i18n("Snap to Grid"), this);
    topBar->addWidget(m_snapCheck);

    topBar->addWidget(new QLabel(i18n("Cell W:"), this));
    m_gridWSpin = new QSpinBox(this);
    m_gridWSpin->setRange(1, std::max(1, m_image.width()));
    m_gridWSpin->setValue(std::min(32, std::max(1, m_image.width())));
    m_gridWSpin->setEnabled(false);
    topBar->addWidget(m_gridWSpin);

    topBar->addWidget(new QLabel(i18n("Cell H:"), this));
    m_gridHSpin = new QSpinBox(this);
    m_gridHSpin->setRange(1, std::max(1, m_image.height()));
    m_gridHSpin->setValue(std::min(32, std::max(1, m_image.height())));
    m_gridHSpin->setEnabled(false);
    topBar->addWidget(m_gridHSpin);

    topBar->addStretch();
    auto *fullBtn = new QPushButton(i18n("Full Texture"), this);
    topBar->addWidget(fullBtn);
    mainLayout->addLayout(topBar);

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setAlignment(Qt::AlignCenter);
    m_scrollArea->setBackgroundRole(QPalette::Dark);
    m_canvas = new AtlasCanvasWidget(m_image, m_scrollArea);
    m_scrollArea->setWidget(m_canvas);
    mainLayout->addWidget(m_scrollArea, 1);

    auto *regionRow = new QHBoxLayout();
    const int maxW = std::max(1, m_image.width());
    const int maxH = std::max(1, m_image.height());

    regionRow->addWidget(new QLabel(i18n("X:"), this));
    m_xSpin = new QSpinBox(this);
    m_xSpin->setRange(0, maxW - 1);
    regionRow->addWidget(m_xSpin);

    regionRow->addWidget(new QLabel(i18n("Y:"), this));
    m_ySpin = new QSpinBox(this);
    m_ySpin->setRange(0, maxH - 1);
    regionRow->addWidget(m_ySpin);

    regionRow->addWidget(new QLabel(i18n("W:"), this));
    m_wSpin = new QSpinBox(this);
    m_wSpin->setRange(1, maxW);
    regionRow->addWidget(m_wSpin);

    regionRow->addWidget(new QLabel(i18n("H:"), this));
    m_hSpin = new QSpinBox(this);
    m_hSpin->setRange(1, maxH);
    regionRow->addWidget(m_hSpin);

    regionRow->addStretch();
    m_statusLabel = new QLabel(this);
    regionRow->addWidget(m_statusLabel);
    mainLayout->addLayout(regionRow);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    mainLayout->addWidget(buttons);

    QRect initialRect(0, 0, maxW, maxH);
    if (initialRegion.width > 0.0f && initialRegion.height > 0.0f) {
        initialRect = QRect(static_cast<int>(std::lround(initialRegion.x)),
                            static_cast<int>(std::lround(initialRegion.y)),
                            static_cast<int>(std::lround(initialRegion.width)),
                            static_cast<int>(std::lround(initialRegion.height)));
    }
    m_canvas->setSelection(initialRect);
    syncSpinBoxesFromRect(m_canvas->selection());
    updateStatusLabel(m_canvas->selection());

    connect(m_canvas, &AtlasCanvasWidget::selectionChanged, this, &AtlasRegionDialog::onCanvasSelectionChanged);
    connect(m_canvas, &AtlasCanvasWidget::zoomStepRequested, this, [this](int deltaSteps) {
        const int nextIndex = std::clamp(m_zoomCombo->currentIndex() + deltaSteps, 1, m_zoomCombo->count() - 1);
        m_zoomCombo->setCurrentIndex(nextIndex);
    });
    connect(m_zoomCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &AtlasRegionDialog::onZoomChanged);
    connect(m_snapCheck, &QCheckBox::toggled, this, &AtlasRegionDialog::onGridSettingsChanged);
    connect(m_gridWSpin, qOverload<int>(&QSpinBox::valueChanged), this, &AtlasRegionDialog::onGridSettingsChanged);
    connect(m_gridHSpin, qOverload<int>(&QSpinBox::valueChanged), this, &AtlasRegionDialog::onGridSettingsChanged);
    connect(m_xSpin, qOverload<int>(&QSpinBox::valueChanged), this, &AtlasRegionDialog::onSpinBoxChanged);
    connect(m_ySpin, qOverload<int>(&QSpinBox::valueChanged), this, &AtlasRegionDialog::onSpinBoxChanged);
    connect(m_wSpin, qOverload<int>(&QSpinBox::valueChanged), this, &AtlasRegionDialog::onSpinBoxChanged);
    connect(m_hSpin, qOverload<int>(&QSpinBox::valueChanged), this, &AtlasRegionDialog::onSpinBoxChanged);
    connect(fullBtn, &QPushButton::clicked, this, &AtlasRegionDialog::onSelectFullTexture);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    applyZoom();
}

kaira::shared::SpriteAtlasRegion AtlasRegionDialog::selectedRegion() const
{
    const QRect r = m_canvas->selection();
    return {
        static_cast<float>(r.x()),
        static_cast<float>(r.y()),
        static_cast<float>(r.width()),
        static_cast<float>(r.height()),
    };
}

void AtlasRegionDialog::onSpinBoxChanged()
{
    if (m_updating) {
        return;
    }
    const QRect rect(m_xSpin->value(), m_ySpin->value(), m_wSpin->value(), m_hSpin->value());
    m_canvas->setSelection(rect);
    const QRect clamped = m_canvas->selection();
    syncSpinBoxesFromRect(clamped);
    updateStatusLabel(clamped);
}

void AtlasRegionDialog::onCanvasSelectionChanged(const QRect &rect)
{
    syncSpinBoxesFromRect(rect);
    updateStatusLabel(rect);
}

void AtlasRegionDialog::onGridSettingsChanged()
{
    const bool enabled = m_snapCheck->isChecked();
    m_gridWSpin->setEnabled(enabled);
    m_gridHSpin->setEnabled(enabled);
    m_canvas->setGrid(enabled, m_gridWSpin->value(), m_gridHSpin->value());
}

void AtlasRegionDialog::onZoomChanged(int /*index*/)
{
    applyZoom();
}

void AtlasRegionDialog::onSelectFullTexture()
{
    const QRect full(0, 0, m_image.width(), m_image.height());
    m_canvas->setSelection(full);
    syncSpinBoxesFromRect(m_canvas->selection());
    updateStatusLabel(m_canvas->selection());
}

void AtlasRegionDialog::syncSpinBoxesFromRect(const QRect &rect)
{
    m_updating = true;
    m_xSpin->setValue(rect.x());
    m_ySpin->setValue(rect.y());
    m_wSpin->setValue(rect.width());
    m_hSpin->setValue(rect.height());
    m_updating = false;
}

void AtlasRegionDialog::updateStatusLabel(const QRect &rect)
{
    m_statusLabel->setText(i18n("Image: %1x%2 px  |  Region: %3x%4 px", m_image.width(), m_image.height(), rect.width(), rect.height()));
}

void AtlasRegionDialog::applyZoom()
{
    const double selectedZoom = m_zoomCombo->currentData().toDouble();
    if (selectedZoom <= 0.0 && !m_image.isNull()) {
        const QSize avail = m_scrollArea->viewport()->size() - QSize(16, 16);
        const double zx = static_cast<double>(std::max(1, avail.width())) / static_cast<double>(m_image.width());
        const double zy = static_cast<double>(std::max(1, avail.height())) / static_cast<double>(m_image.height());
        m_canvas->setZoom(std::min(zx, zy));
        return;
    }
    m_canvas->setZoom(selectedZoom);
}

#include "atlasregiondialog.moc"
