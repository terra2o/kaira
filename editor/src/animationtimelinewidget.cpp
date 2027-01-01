// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "animationtimelinewidget.h"
#include "undocommands.h"

#include <kaira/runtime/property_animation.hpp>

#include <KColorButton>
#include <KColorScheme>
#include <KLocalizedString>
#include <KMessageBox>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <variant>

namespace
{

constexpr int kRulerHeight = 26;
constexpr int kTrackRowHeight = 34;
constexpr double kPixelsPerSecond = 120.0;
constexpr double kLeftPadding = 16.0;
constexpr double kRightPadding = 40.0;
constexpr double kKeyHitRadius = 8.0;
constexpr int kPreviewTickMs = 16;

std::string makeUniqueClipName(const kaira::shared::AnimationPlayerComponent &player, const std::string &base)
{
    auto nameExists = [&player](const std::string &candidate) {
        return std::any_of(player.clips.begin(), player.clips.end(), [&candidate](const auto &clip) {
            return clip.name == candidate;
        });
    };
    if (!nameExists(base)) {
        return base;
    }
    for (int suffix = 2; suffix < 10000; ++suffix) {
        const std::string candidate = base + "_" + std::to_string(suffix);
        if (!nameExists(candidate)) {
            return candidate;
        }
    }
    return base + "_new";
}

bool isInterpolableValue(const kaira::shared::OverrideValue &value)
{
    return std::holds_alternative<float>(value) || std::holds_alternative<kaira::shared::Vec2>(value) || std::holds_alternative<kaira::shared::Vec4>(value);
}

bool isRotationPath(const std::string &path)
{
    return path == "rot";
}

// sorts keyframes by ascending time and returns the updated index for `trackedIndex`
std::size_t sortKeyframesAndTrackIndex(std::vector<kaira::shared::PropertyKeyframe> &keyframes, std::size_t trackedIndex)
{
    if (keyframes.size() <= 1) {
        return trackedIndex;
    }
    std::vector<std::size_t> order(keyframes.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::stable_sort(order.begin(), order.end(), [&keyframes](std::size_t a, std::size_t b) {
        return keyframes[a].time < keyframes[b].time;
    });

    std::vector<kaira::shared::PropertyKeyframe> sorted;
    sorted.reserve(keyframes.size());
    std::size_t newIndex = trackedIndex;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (order[i] == trackedIndex) {
            newIndex = i;
        }
        sorted.push_back(std::move(keyframes[order[i]]));
    }
    keyframes = std::move(sorted);
    return newIndex;
}

kaira::shared::OverrideValue defaultValueForTrack(const kaira::shared::Scene *scene,
                                                  kaira::shared::EntityId ownerId,
                                                  const kaira::shared::PropertyAnimationTrack &track,
                                                  float time,
                                                  kaira::shared::OverrideValue scriptFallback)
{
    if (const auto evaluated = kaira::runtime::evaluatePropertyTrack(track, time); evaluated.has_value()) {
        return *evaluated;
    }

    const kaira::shared::EntityId targetId = (track.targetEntityId == kaira::shared::kInvalidEntityId) ? ownerId : track.targetEntityId;
    const auto *entity = (scene != nullptr) ? scene->findEntity(targetId) : nullptr;
    const std::string &path = track.propertyPath;

    if (path == "pos") {
        return entity ? entity->transform.position : kaira::shared::Vec2{0.0f, 0.0f};
    }
    if (path == "rot") {
        return entity ? entity->transform.rotation : 0.0f;
    }
    if (path == "scale") {
        return entity ? entity->transform.scale : kaira::shared::Vec2{1.0f, 1.0f};
    }
    if (path == "sprite.color") {
        if (entity != nullptr) {
            if (const auto *sprite = entity->getComponent<kaira::shared::SpriteComponent>()) {
                return sprite->color;
            }
        }
        return kaira::shared::Vec4{1.0f, 1.0f, 1.0f, 1.0f};
    }
    if (path == "sprite.visible") {
        if (entity != nullptr) {
            if (const auto *sprite = entity->getComponent<kaira::shared::SpriteComponent>()) {
                return sprite->visible;
            }
        }
        return true;
    }
    return scriptFallback;
}

void clearLayoutWidgets(QVBoxLayout *layout)
{
    if (layout == nullptr) {
        return;
    }
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            // defer deletion so buttons destroyed inside their own click handler do not crash Qt event delivery
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
}

QString targetDisplayName(const kaira::shared::Scene *scene, std::uint64_t targetEntityId)
{
    if (targetEntityId == kaira::shared::kInvalidEntityId) {
        return i18n("Self");
    }
    if (scene != nullptr) {
        if (const auto *entity = scene->findEntity(targetEntityId)) {
            return QString::fromStdString(entity->name);
        }
    }
    return i18n("Missing (#%1)", targetEntityId);
}

class TimelineCanvas final : public QWidget
{
public:
    struct Callbacks {
        std::function<void(double)> onScrub;
        std::function<void(std::size_t, std::size_t)> onSelectKey;
        std::function<void(std::size_t, float)> onInsertKey;
        std::function<void(std::size_t, std::size_t, float)> onCommitKeyDrag;
        std::function<void()> onDeleteSelectedKey;
    };

    explicit TimelineCanvas(Callbacks callbacks, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_callbacks(std::move(callbacks))
    {
        setFocusPolicy(Qt::ClickFocus);
        setMouseTracking(true);
        setMinimumHeight(kRulerHeight + kTrackRowHeight);
    }

    void setData(const kaira::shared::PropertyAnimationClip *clip, double playheadTime, std::optional<std::pair<std::size_t, std::size_t>> selectedKey)
    {
        if (clip != nullptr) {
            m_clipCopy = *clip;
            m_hasClip = true;
        } else {
            m_clipCopy = {};
            m_hasClip = false;
        }
        m_playheadTime = playheadTime;
        m_selectedKey = selectedKey;
        updateGeometryFromClip();
        update();
    }

    void setPlayhead(double time)
    {
        m_playheadTime = time;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const KColorScheme viewScheme(QPalette::Active, KColorScheme::View);
        const KColorScheme windowScheme(QPalette::Active, KColorScheme::Window);
        const QColor bg = viewScheme.background(KColorScheme::NormalBackground).color();
        const QColor altBg = viewScheme.background(KColorScheme::AlternateBackground).color();
        const QColor rulerBg = windowScheme.background(KColorScheme::NormalBackground).color();
        const QColor lineCol = palette().mid().color();
        const QColor textCol = palette().text().color();
        const QColor accentCol = palette().highlight().color();

        painter.fillRect(rect(), bg);

        if (!m_hasClip) {
            return;
        }

        const double duration = std::max(0.1, static_cast<double>(m_clipCopy.duration));
        const double endX = timeToX(duration);

        // track lane backgrounds
        for (std::size_t i = 0; i < m_clipCopy.tracks.size(); ++i) {
            const int y = kRulerHeight + static_cast<int>(i) * kTrackRowHeight;
            painter.fillRect(QRect(0, y, width(), kTrackRowHeight), (i % 2 == 1) ? altBg : bg);
            painter.setPen(lineCol);
            painter.drawLine(0, y + kTrackRowHeight - 1, width(), y + kTrackRowHeight - 1);
        }

        // duration region tint past clip end
        if (endX < width()) {
            QColor beyond = windowScheme.background(KColorScheme::NormalBackground).color();
            beyond.setAlpha(150);
            painter.fillRect(QRectF(endX, kRulerHeight, width() - endX, height() - kRulerHeight), beyond);
        }

        // ruler background and ticks
        painter.fillRect(QRect(0, 0, width(), kRulerHeight), rulerBg);
        painter.setPen(lineCol);
        painter.drawLine(0, kRulerHeight - 1, width(), kRulerHeight - 1);

        const int tickCount = static_cast<int>(std::ceil(duration * 4.0));
        QFont rulerFont = font();
        rulerFont.setPointSizeF(std::max(7.0, rulerFont.pointSizeF() - 1.0));
        painter.setFont(rulerFont);
        for (int t = 0; t <= tickCount; ++t) {
            const double sec = t * 0.25;
            const double x = timeToX(sec);
            const bool isWhole = (t % 4 == 0);
            painter.setPen(lineCol);
            painter.drawLine(QPointF(x, isWhole ? 6.0 : 15.0), QPointF(x, kRulerHeight - 1));
            if (isWhole) {
                painter.setPen(textCol);
                painter.drawText(QPointF(x + 3.0, 14.0), QString::number(sec, 'f', 1) + QLatin1Char('s'));
            }
        }

        // clip duration end line
        painter.setPen(QPen(lineCol.darker(120), 1.5, Qt::DashLine));
        painter.drawLine(QPointF(endX, kRulerHeight), QPointF(endX, height()));

        // keyframe diamonds
        for (std::size_t ti = 0; ti < m_clipCopy.tracks.size(); ++ti) {
            const auto &track = m_clipCopy.tracks[ti];
            const double cy = trackCenterY(ti);
            for (std::size_t ki = 0; ki < track.keyframes.size(); ++ki) {
                const bool isDragged = m_draggingKey && m_dragTrack == ti && m_dragKey == ki;
                const double keyTime = isDragged ? m_dragTime : static_cast<double>(track.keyframes[ki].time);
                const double cx = timeToX(keyTime);
                const bool isSelected = m_selectedKey.has_value() && m_selectedKey->first == ti && m_selectedKey->second == ki;

                QPainterPath diamond;
                constexpr double r = 6.0;
                diamond.moveTo(cx, cy - r);
                diamond.lineTo(cx + r, cy);
                diamond.lineTo(cx, cy + r);
                diamond.lineTo(cx - r, cy);
                diamond.closeSubpath();

                painter.setBrush(isSelected ? accentCol : textCol);
                painter.setPen(QPen(isSelected ? accentCol.darker(140) : bg, 1.2));
                painter.drawPath(diamond);
            }
        }

        // playhead
        const double px = timeToX(m_playheadTime);
        painter.setPen(QPen(accentCol, 2.0));
        painter.drawLine(QPointF(px, 0.0), QPointF(px, height()));
        QPainterPath head;
        head.moveTo(px - 6.0, 0.0);
        head.lineTo(px + 6.0, 0.0);
        head.lineTo(px, 10.0);
        head.closeSubpath();
        painter.setBrush(accentCol);
        painter.setPen(Qt::NoPen);
        painter.drawPath(head);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (!m_hasClip || event->button() != Qt::LeftButton) {
            return;
        }
        setFocus(Qt::MouseFocusReason);

        if (event->position().y() <= kRulerHeight) {
            m_scrubbing = true;
            scrubToX(event->position().x());
            return;
        }

        const auto hit = hitTestKeyframe(event->position());
        if (hit.has_value()) {
            m_selectedKey = hit;
            m_draggingKey = true;
            m_dragTrack = hit->first;
            m_dragKey = hit->second;
            m_dragTime = static_cast<double>(m_clipCopy.tracks[m_dragTrack].keyframes[m_dragKey].time);
            m_dragMoved = false;
            if (m_callbacks.onSelectKey) {
                m_callbacks.onSelectKey(hit->first, hit->second);
            }
            update();
            return;
        }

        m_scrubbing = true;
        scrubToX(event->position().x());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_hasClip) {
            return;
        }
        if (m_scrubbing) {
            scrubToX(event->position().x());
            return;
        }
        if (m_draggingKey) {
            const double maxTime = std::max(0.0, static_cast<double>(m_clipCopy.duration));
            const double newTime = std::clamp(xToTime(event->position().x()), 0.0, maxTime);
            if (std::abs(newTime - m_dragTime) > 1e-4) {
                m_dragMoved = true;
            }
            m_dragTime = newTime;
            update();
            return;
        }
        setCursor(hitTestKeyframe(event->position()).has_value() ? Qt::SizeHorCursor : Qt::ArrowCursor);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        if (m_scrubbing) {
            m_scrubbing = false;
            return;
        }
        if (m_draggingKey) {
            m_draggingKey = false;
            if (m_dragMoved && m_callbacks.onCommitKeyDrag) {
                m_callbacks.onCommitKeyDrag(m_dragTrack, m_dragKey, static_cast<float>(m_dragTime));
            }
            update();
        }
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (!m_hasClip || event->button() != Qt::LeftButton || event->position().y() <= kRulerHeight) {
            return;
        }
        const int trackIdx = static_cast<int>((event->position().y() - kRulerHeight) / kTrackRowHeight);
        if (trackIdx < 0 || static_cast<std::size_t>(trackIdx) >= m_clipCopy.tracks.size()) {
            return;
        }
        const double maxTime = std::max(0.0, static_cast<double>(m_clipCopy.duration));
        const float time = static_cast<float>(std::clamp(xToTime(event->position().x()), 0.0, maxTime));
        if (m_callbacks.onInsertKey) {
            m_callbacks.onInsertKey(static_cast<std::size_t>(trackIdx), time);
        }
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && m_selectedKey.has_value()) {
            if (m_callbacks.onDeleteSelectedKey) {
                m_callbacks.onDeleteSelectedKey();
            }
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    static double timeToX(double time)
    {
        return kLeftPadding + time * kPixelsPerSecond;
    }

    static double xToTime(double x)
    {
        return std::max(0.0, (x - kLeftPadding) / kPixelsPerSecond);
    }

    static double trackCenterY(std::size_t trackIndex)
    {
        return kRulerHeight + (static_cast<double>(trackIndex) + 0.5) * kTrackRowHeight;
    }

    void scrubToX(double x)
    {
        const double maxTime = std::max(0.0, static_cast<double>(m_clipCopy.duration));
        const double t = std::clamp(xToTime(x), 0.0, maxTime);
        m_playheadTime = t;
        if (m_callbacks.onScrub) {
            m_callbacks.onScrub(t);
        }
        update();
    }

    std::optional<std::pair<std::size_t, std::size_t>> hitTestKeyframe(const QPointF &pos) const
    {
        for (std::size_t ti = 0; ti < m_clipCopy.tracks.size(); ++ti) {
            const double cy = trackCenterY(ti);
            if (std::abs(pos.y() - cy) > kKeyHitRadius + 4.0) {
                continue;
            }
            const auto &keys = m_clipCopy.tracks[ti].keyframes;
            for (std::size_t ki = 0; ki < keys.size(); ++ki) {
                const double cx = timeToX(static_cast<double>(keys[ki].time));
                if (std::abs(pos.x() - cx) <= kKeyHitRadius) {
                    return std::pair<std::size_t, std::size_t>{ti, ki};
                }
            }
        }
        return std::nullopt;
    }

    void updateGeometryFromClip()
    {
        const double duration = m_hasClip ? std::max(1.0, static_cast<double>(m_clipCopy.duration)) : 1.0;
        const std::size_t trackCount = m_hasClip ? std::max<std::size_t>(1, m_clipCopy.tracks.size()) : 1;
        setMinimumWidth(static_cast<int>(std::ceil(kLeftPadding + duration * kPixelsPerSecond + kRightPadding)));
        setMinimumHeight(kRulerHeight + static_cast<int>(trackCount) * kTrackRowHeight);
    }

    Callbacks m_callbacks;
    kaira::shared::PropertyAnimationClip m_clipCopy{};
    bool m_hasClip = false;
    double m_playheadTime = 0.0;
    std::optional<std::pair<std::size_t, std::size_t>> m_selectedKey;
    bool m_scrubbing = false;
    bool m_draggingKey = false;
    bool m_dragMoved = false;
    std::size_t m_dragTrack = 0;
    std::size_t m_dragKey = 0;
    double m_dragTime = 0.0;
};

} // namespace

AnimationTimelineWidget::AnimationTimelineWidget(kaira::shared::Scene *scene, QUndoStack *undoStack, QWidget *parent)
    : QWidget(parent)
    , m_scene(scene)
    , m_undoStack(undoStack)
{
    m_previewTimer = new QTimer(this);
    m_previewTimer->setInterval(kPreviewTickMs);
    connect(m_previewTimer, &QTimer::timeout, this, &AnimationTimelineWidget::onPreviewTick);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(4, 4, 4, 4);
    rootLayout->setSpacing(4);

    m_emptyLabel = new QLabel(i18n("Select an entity with an Animation Player component to edit property animations."), this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    rootLayout->addWidget(m_emptyLabel);

    m_contentWidget = new QWidget(this);
    auto *contentLayout = new QVBoxLayout(m_contentWidget);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(4);

    // toolbar row
    auto *toolbar = new QHBoxLayout();
    toolbar->setSpacing(4);

    m_clipCombo = new QComboBox(m_contentWidget);
    m_clipCombo->setMinimumWidth(140);
    toolbar->addWidget(m_clipCombo);

    auto makeIconTool = [this](const QString &iconName, const QString &tooltip) {
        auto *button = new QToolButton(m_contentWidget);
        button->setIcon(QIcon::fromTheme(iconName));
        button->setToolTip(tooltip);
        button->setAutoRaise(true);
        return button;
    };

    m_addClipButton = makeIconTool(QStringLiteral("list-add"), i18n("New clip"));
    m_renameClipButton = makeIconTool(QStringLiteral("edit-rename"), i18n("Rename clip"));
    m_deleteClipButton = makeIconTool(QStringLiteral("list-remove"), i18n("Delete clip"));
    toolbar->addWidget(m_addClipButton);
    toolbar->addWidget(m_renameClipButton);
    toolbar->addWidget(m_deleteClipButton);

    toolbar->addSpacing(8);
    toolbar->addWidget(new QLabel(i18n("Duration:"), m_contentWidget));
    m_durationSpin = new QDoubleSpinBox(m_contentWidget);
    m_durationSpin->setRange(0.0, 3600.0);
    m_durationSpin->setDecimals(2);
    m_durationSpin->setSingleStep(0.1);
    m_durationSpin->setSuffix(i18n(" s"));
    toolbar->addWidget(m_durationSpin);

    toolbar->addWidget(new QLabel(i18n("Speed:"), m_contentWidget));
    m_speedSpin = new QDoubleSpinBox(m_contentWidget);
    m_speedSpin->setRange(0.0, 100.0);
    m_speedSpin->setDecimals(2);
    m_speedSpin->setSingleStep(0.1);
    toolbar->addWidget(m_speedSpin);

    m_loopCheck = new QCheckBox(i18n("Loop"), m_contentWidget);
    toolbar->addWidget(m_loopCheck);

    toolbar->addSpacing(8);
    m_playPauseButton = new QPushButton(QIcon::fromTheme(QStringLiteral("media-playback-start")), i18n("Play"), m_contentWidget);
    m_stopButton = new QPushButton(QIcon::fromTheme(QStringLiteral("media-playback-stop")), i18n("Stop"), m_contentWidget);
    m_timeSpin = new QDoubleSpinBox(m_contentWidget);
    m_timeSpin->setRange(0.0, 3600.0);
    m_timeSpin->setDecimals(2);
    m_timeSpin->setSingleStep(0.05);
    m_timeSpin->setSuffix(i18n(" s"));
    toolbar->addWidget(m_playPauseButton);
    toolbar->addWidget(m_stopButton);
    toolbar->addWidget(m_timeSpin);

    toolbar->addStretch();

    m_addTrackButton = new QToolButton(m_contentWidget);
    m_addTrackButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    m_addTrackButton->setText(i18n("Add Track"));
    m_addTrackButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_addTrackButton->setPopupMode(QToolButton::InstantPopup);
    auto *trackMenu = new QMenu(m_addTrackButton);
    const QStringList presetPaths = {
        QStringLiteral("pos"),
        QStringLiteral("rot"),
        QStringLiteral("scale"),
        QStringLiteral("sprite.color"),
        QStringLiteral("sprite.visible"),
    };
    for (const QString &path : presetPaths) {
        QAction *action = trackMenu->addAction(path);
        connect(action, &QAction::triggered, this, [this, path]() {
            onAddTrackPreset(path);
        });
    }
    trackMenu->addSeparator();
    QAction *scriptTrackAction = trackMenu->addAction(i18n("Script Property..."));
    connect(scriptTrackAction, &QAction::triggered, this, &AnimationTimelineWidget::onAddScriptTrack);
    m_addTrackButton->setMenu(trackMenu);
    toolbar->addWidget(m_addTrackButton);

    contentLayout->addLayout(toolbar);

    // split body: left track list, right timeline canvas
    m_splitter = new QSplitter(Qt::Horizontal, m_contentWidget);

    m_trackScroll = new QScrollArea(m_splitter);
    m_trackScroll->setWidgetResizable(true);
    m_trackScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_trackScroll->setMinimumWidth(260);
    m_trackListContainer = new QWidget(m_trackScroll);
    auto *trackLayout = new QVBoxLayout(m_trackListContainer);
    trackLayout->setContentsMargins(0, 0, 0, 0);
    trackLayout->setSpacing(0);
    m_trackScroll->setWidget(m_trackListContainer);

    m_canvasScroll = new QScrollArea(m_splitter);
    m_canvasScroll->setWidgetResizable(true);
    TimelineCanvas::Callbacks callbacks;
    callbacks.onScrub = [this](double t) {
        m_playheadTime = t;
        m_updating = true;
        m_timeSpin->setValue(t);
        m_updating = false;
        emitPreviewState();
    };
    callbacks.onSelectKey = [this](std::size_t trackIdx, std::size_t keyIdx) {
        m_selectedKey = SelectedKeyframe{trackIdx, keyIdx};
        rebuildKeyframeInspector();
    };
    callbacks.onInsertKey = [this](std::size_t trackIdx, float time) {
        insertKeyframeAt(trackIdx, time);
    };
    callbacks.onCommitKeyDrag = [this](std::size_t trackIdx, std::size_t keyIdx, float newTime) {
        commitKeyframeDrag(trackIdx, keyIdx, newTime);
    };
    callbacks.onDeleteSelectedKey = [this]() {
        if (m_selectedKey.has_value()) {
            removeKeyframeAt(m_selectedKey->trackIndex, m_selectedKey->keyIndex);
        }
    };
    m_canvas = new TimelineCanvas(std::move(callbacks), m_canvasScroll);
    m_canvasScroll->setWidget(m_canvas);

    m_splitter->addWidget(m_trackScroll);
    m_splitter->addWidget(m_canvasScroll);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    contentLayout->addWidget(m_splitter, 1);

    // sync vertical scrolling between track list and timeline canvas
    connect(m_canvasScroll->verticalScrollBar(), &QScrollBar::valueChanged, m_trackScroll->verticalScrollBar(), &QScrollBar::setValue);
    connect(m_trackScroll->verticalScrollBar(), &QScrollBar::valueChanged, m_canvasScroll->verticalScrollBar(), &QScrollBar::setValue);

    // inline keyframe inspector strip
    m_keyInspector = new QWidget(m_contentWidget);
    auto *keyLayout = new QHBoxLayout(m_keyInspector);
    keyLayout->setContentsMargins(0, 2, 0, 0);
    keyLayout->setSpacing(6);

    m_keyLabel = new QLabel(i18n("Keyframe:"), m_keyInspector);
    keyLayout->addWidget(m_keyLabel);

    keyLayout->addWidget(new QLabel(i18n("Time:"), m_keyInspector));
    m_keyTimeSpin = new QDoubleSpinBox(m_keyInspector);
    m_keyTimeSpin->setRange(0.0, 3600.0);
    m_keyTimeSpin->setDecimals(3);
    m_keyTimeSpin->setSingleStep(0.05);
    m_keyTimeSpin->setSuffix(i18n(" s"));
    keyLayout->addWidget(m_keyTimeSpin);

    keyLayout->addWidget(new QLabel(i18n("Value:"), m_keyInspector));
    m_keyValueHost = new QWidget(m_keyInspector);
    auto *valueLayout = new QHBoxLayout(m_keyValueHost);
    valueLayout->setContentsMargins(0, 0, 0, 0);
    valueLayout->setSpacing(4);

    m_keyBoolEdit = new QCheckBox(i18n("Enabled"), m_keyValueHost);
    m_keyIntEdit = new QSpinBox(m_keyValueHost);
    m_keyIntEdit->setRange(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    m_keyFloatEdit = new QDoubleSpinBox(m_keyValueHost);
    m_keyFloatEdit->setRange(-100000.0, 100000.0);
    m_keyFloatEdit->setDecimals(3);
    m_keyFloatEdit->setSingleStep(0.1);

    m_keyVec2Host = new QWidget(m_keyValueHost);
    auto *vec2Layout = new QHBoxLayout(m_keyVec2Host);
    vec2Layout->setContentsMargins(0, 0, 0, 0);
    vec2Layout->setSpacing(4);
    m_keyVec2X = new QDoubleSpinBox(m_keyVec2Host);
    m_keyVec2Y = new QDoubleSpinBox(m_keyVec2Host);
    m_keyVec2X->setRange(-100000.0, 100000.0);
    m_keyVec2Y->setRange(-100000.0, 100000.0);
    m_keyVec2X->setDecimals(3);
    m_keyVec2Y->setDecimals(3);
    m_keyVec2X->setSingleStep(0.1);
    m_keyVec2Y->setSingleStep(0.1);
    vec2Layout->addWidget(new QLabel(QStringLiteral("X"), m_keyVec2Host));
    vec2Layout->addWidget(m_keyVec2X);
    vec2Layout->addWidget(new QLabel(QStringLiteral("Y"), m_keyVec2Host));
    vec2Layout->addWidget(m_keyVec2Y);

    m_keyColorEdit = new KColorButton(m_keyValueHost);
    m_keyColorEdit->setAlphaChannelEnabled(true);
    m_keyStringEdit = new QLineEdit(m_keyValueHost);

    valueLayout->addWidget(m_keyBoolEdit);
    valueLayout->addWidget(m_keyIntEdit);
    valueLayout->addWidget(m_keyFloatEdit);
    valueLayout->addWidget(m_keyVec2Host);
    valueLayout->addWidget(m_keyColorEdit);
    valueLayout->addWidget(m_keyStringEdit);
    keyLayout->addWidget(m_keyValueHost);

    keyLayout->addStretch();
    m_deleteKeyButton = makeIconTool(QStringLiteral("edit-delete"), i18n("Delete keyframe"));
    keyLayout->addWidget(m_deleteKeyButton);

    contentLayout->addWidget(m_keyInspector);
    rootLayout->addWidget(m_contentWidget, 1);

    // wire signals
    connect(m_clipCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &AnimationTimelineWidget::onClipSelected);
    connect(m_addClipButton, &QToolButton::clicked, this, &AnimationTimelineWidget::onAddClip);
    connect(m_renameClipButton, &QToolButton::clicked, this, &AnimationTimelineWidget::onRenameClip);
    connect(m_deleteClipButton, &QToolButton::clicked, this, &AnimationTimelineWidget::onDeleteClip);
    connect(m_durationSpin, &QDoubleSpinBox::editingFinished, this, &AnimationTimelineWidget::onClipMetadataEdited);
    connect(m_speedSpin, &QDoubleSpinBox::editingFinished, this, &AnimationTimelineWidget::onClipMetadataEdited);
    connect(m_loopCheck, &QCheckBox::toggled, this, &AnimationTimelineWidget::onClipMetadataEdited);
    connect(m_playPauseButton, &QPushButton::clicked, this, &AnimationTimelineWidget::onPlayPause);
    connect(m_stopButton, &QPushButton::clicked, this, &AnimationTimelineWidget::onStop);
    connect(m_timeSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &AnimationTimelineWidget::onPlayheadSpinChanged);

    connect(m_keyTimeSpin, &QDoubleSpinBox::editingFinished, this, &AnimationTimelineWidget::onKeyTimeEdited);
    connect(m_keyBoolEdit, &QCheckBox::toggled, this, &AnimationTimelineWidget::onKeyValueEdited);
    connect(m_keyIntEdit, &QSpinBox::editingFinished, this, &AnimationTimelineWidget::onKeyValueEdited);
    connect(m_keyFloatEdit, &QDoubleSpinBox::editingFinished, this, &AnimationTimelineWidget::onKeyValueEdited);
    connect(m_keyVec2X, &QDoubleSpinBox::editingFinished, this, &AnimationTimelineWidget::onKeyValueEdited);
    connect(m_keyVec2Y, &QDoubleSpinBox::editingFinished, this, &AnimationTimelineWidget::onKeyValueEdited);
    connect(m_keyColorEdit, &KColorButton::changed, this, [this]() {
        onKeyValueEdited();
    });
    connect(m_keyStringEdit, &QLineEdit::editingFinished, this, &AnimationTimelineWidget::onKeyValueEdited);
    connect(m_deleteKeyButton, &QToolButton::clicked, this, [this]() {
        if (m_selectedKey.has_value()) {
            removeKeyframeAt(m_selectedKey->trackIndex, m_selectedKey->keyIndex);
        }
    });

    showEmptyState(i18n("Select an entity with an Animation Player component to edit property animations."));
}

void AnimationTimelineWidget::setUndoStack(QUndoStack *undoStack)
{
    m_undoStack = undoStack;
}

void AnimationTimelineWidget::setScene(kaira::shared::Scene *scene)
{
    stopPreview();
    m_scene = scene;
    m_entityId = kaira::shared::kInvalidEntityId;
    m_selectedClipIndex = -1;
    m_selectedKey.reset();
    m_playheadTime = 0.0;
    rebuildUi();
}

void AnimationTimelineWidget::setEntity(kaira::shared::EntityId id)
{
    if (m_entityId == id) {
        return;
    }
    stopPreview();
    m_entityId = id;
    m_selectedClipIndex = 0;
    m_selectedKey.reset();
    m_playheadTime = 0.0;
    rebuildUi();
}

void AnimationTimelineWidget::refreshEntity(kaira::shared::EntityId id)
{
    if (id != m_entityId) {
        return;
    }
    rebuildUi();
}

void AnimationTimelineWidget::focusClip(const QString &clipName)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < player->clips.size(); ++i) {
        if (QString::fromStdString(player->clips[i].name) == clipName) {
            m_selectedClipIndex = static_cast<int>(i);
            m_selectedKey.reset();
            m_playheadTime = 0.0;
            rebuildUi();
            return;
        }
    }
}

void AnimationTimelineWidget::stopPreview()
{
    const bool hadPreview = m_isPlaying || m_playheadTime > 0.0;
    m_isPlaying = false;
    m_previewTimer->stop();
    updatePlaybackControls();
    if (hadPreview) {
        Q_EMIT previewCleared();
    }
}

const kaira::shared::AnimationPlayerComponent *AnimationTimelineWidget::currentPlayer() const
{
    if (m_scene == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        return nullptr;
    }
    const auto *entity = m_scene->findEntity(m_entityId);
    return entity ? entity->getComponent<kaira::shared::AnimationPlayerComponent>() : nullptr;
}

kaira::shared::PropertyAnimationClip *AnimationTimelineWidget::mutableCurrentClip(kaira::shared::AnimationPlayerComponent &player) const
{
    if (m_selectedClipIndex < 0 || static_cast<std::size_t>(m_selectedClipIndex) >= player.clips.size()) {
        return nullptr;
    }
    return &player.clips[static_cast<std::size_t>(m_selectedClipIndex)];
}

const kaira::shared::PropertyAnimationClip *AnimationTimelineWidget::currentClip() const
{
    const auto *player = currentPlayer();
    if (player == nullptr || m_selectedClipIndex < 0 || static_cast<std::size_t>(m_selectedClipIndex) >= player->clips.size()) {
        return nullptr;
    }
    return &player->clips[static_cast<std::size_t>(m_selectedClipIndex)];
}

void AnimationTimelineWidget::applyPlayerEdit(const kaira::shared::AnimationPlayerComponent &oldVal,
                                              const kaira::shared::AnimationPlayerComponent &newVal,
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
        m_undoStack->push(new SetComponentCommand<kaira::shared::AnimationPlayerComponent>(m_scene,
                                                                                           m_entityId,
                                                                                           oldVal,
                                                                                           newVal,
                                                                                           undoLabel,
                                                                                           [this](kaira::shared::EntityId targetId) {
                                                                                               refreshEntity(targetId);
                                                                                               Q_EMIT sceneModified();
                                                                                           }));
        return;
    }

    entity->setComponent(newVal);
    rebuildUi();
    Q_EMIT sceneModified();
}

void AnimationTimelineWidget::showEmptyState(const QString &message)
{
    m_emptyLabel->setText(message);
    m_emptyLabel->setVisible(true);
    m_contentWidget->setVisible(false);
}

void AnimationTimelineWidget::clampSelection(const kaira::shared::AnimationPlayerComponent &player)
{
    if (player.clips.empty()) {
        m_selectedClipIndex = -1;
        m_selectedKey.reset();
        return;
    }
    if (m_selectedClipIndex < 0) {
        m_selectedClipIndex = 0;
    } else if (static_cast<std::size_t>(m_selectedClipIndex) >= player.clips.size()) {
        m_selectedClipIndex = static_cast<int>(player.clips.size()) - 1;
    }
    const auto &clip = player.clips[static_cast<std::size_t>(m_selectedClipIndex)];
    if (m_selectedKey.has_value()) {
        if (m_selectedKey->trackIndex >= clip.tracks.size()) {
            m_selectedKey.reset();
        } else if (m_selectedKey->keyIndex >= clip.tracks[m_selectedKey->trackIndex].keyframes.size()) {
            m_selectedKey.reset();
        }
    }
    m_playheadTime = std::clamp(m_playheadTime, 0.0, std::max(0.0, static_cast<double>(clip.duration)));
}

void AnimationTimelineWidget::rebuildUi()
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        stopPreview();
        showEmptyState(i18n("Select an entity with an Animation Player component to edit property animations."));
        return;
    }

    m_emptyLabel->setVisible(false);
    m_contentWidget->setVisible(true);

    clampSelection(*player);
    m_updating = true;
    rebuildClipSelector(*player);

    const auto *clip = currentClip();
    const bool hasClip = (clip != nullptr);
    m_renameClipButton->setEnabled(hasClip);
    m_deleteClipButton->setEnabled(hasClip);
    m_durationSpin->setEnabled(hasClip);
    m_speedSpin->setEnabled(hasClip);
    m_loopCheck->setEnabled(hasClip);
    m_playPauseButton->setEnabled(hasClip);
    m_stopButton->setEnabled(hasClip);
    m_timeSpin->setEnabled(hasClip);
    m_addTrackButton->setEnabled(hasClip);

    if (hasClip) {
        m_durationSpin->setValue(clip->duration);
        m_speedSpin->setValue(clip->speed);
        m_loopCheck->setChecked(clip->loop);
        m_timeSpin->setRange(0.0, std::max(0.0, static_cast<double>(clip->duration)));
        m_timeSpin->setValue(m_playheadTime);
        rebuildTrackList(*clip);
        static_cast<TimelineCanvas *>(m_canvas)->setData(
            clip,
            m_playheadTime,
            m_selectedKey.has_value() ? std::optional<std::pair<std::size_t, std::size_t>>{{m_selectedKey->trackIndex, m_selectedKey->keyIndex}}
                                      : std::nullopt);
    } else {
        clearLayoutWidgets(qobject_cast<QVBoxLayout *>(m_trackListContainer->layout()));
        static_cast<TimelineCanvas *>(m_canvas)->setData(nullptr, 0.0, std::nullopt);
    }

    m_updating = false;
    updatePlaybackControls();
    rebuildKeyframeInspector();
}

void AnimationTimelineWidget::rebuildClipSelector(const kaira::shared::AnimationPlayerComponent &player)
{
    m_clipCombo->clear();
    for (const auto &clip : player.clips) {
        m_clipCombo->addItem(QString::fromStdString(clip.name));
    }
    if (m_selectedClipIndex >= 0 && m_selectedClipIndex < m_clipCombo->count()) {
        m_clipCombo->setCurrentIndex(m_selectedClipIndex);
    }
}

void AnimationTimelineWidget::rebuildTrackList(const kaira::shared::PropertyAnimationClip &clip)
{
    auto *layout = qobject_cast<QVBoxLayout *>(m_trackListContainer->layout());
    if (layout == nullptr) {
        return;
    }
    clearLayoutWidgets(layout);

    // spacer matching ruler height on the timeline canvas
    auto *header = new QLabel(i18n("Tracks"), m_trackListContainer);
    header->setFixedHeight(kRulerHeight);
    header->setContentsMargins(6, 0, 6, 0);
    layout->addWidget(header);

    for (std::size_t i = 0; i < clip.tracks.size(); ++i) {
        const auto &track = clip.tracks[i];
        auto *row = new QWidget(m_trackListContainer);
        row->setFixedHeight(kTrackRowHeight);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(4, 2, 4, 2);
        rowLayout->setSpacing(4);

        const QString targetText = targetDisplayName(m_scene, track.targetEntityId);
        auto *label = new QLabel(QStringLiteral("%1: %2").arg(targetText, QString::fromStdString(track.propertyPath)), row);
        label->setToolTip(label->text());
        rowLayout->addWidget(label, 1);

        const bool canLerp = track.keyframes.empty() || isInterpolableValue(track.keyframes.front().value);
        auto *interpBtn = new QToolButton(row);
        const bool isStep = (track.interpolation == kaira::shared::PropertyAnimationInterpolation::Step);
        interpBtn->setText(isStep ? i18n("S") : i18n("L"));
        interpBtn->setToolTip(canLerp ? (isStep ? i18n("Step interpolation (click for Linear)") : i18n("Linear interpolation (click for Step)"))
                                      : i18n("This value type always steps between keyframes"));
        interpBtn->setEnabled(canLerp);
        interpBtn->setAutoRaise(true);
        connect(interpBtn, &QToolButton::clicked, this, [this, i]() {
            toggleTrackInterpolation(i);
        });
        rowLayout->addWidget(interpBtn);

        auto *addKeyBtn = new QToolButton(row);
        addKeyBtn->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
        addKeyBtn->setToolTip(i18n("Insert keyframe at playhead"));
        addKeyBtn->setAutoRaise(true);
        connect(addKeyBtn, &QToolButton::clicked, this, [this, i]() {
            insertKeyframeAt(i, static_cast<float>(m_playheadTime));
        });
        rowLayout->addWidget(addKeyBtn);

        auto *delBtn = new QToolButton(row);
        delBtn->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
        delBtn->setToolTip(i18n("Remove track"));
        delBtn->setAutoRaise(true);
        connect(delBtn, &QToolButton::clicked, this, [this, i]() {
            removeTrackAt(i);
        });
        rowLayout->addWidget(delBtn);

        layout->addWidget(row);
    }
    layout->addStretch(1);
}

void AnimationTimelineWidget::rebuildKeyframeInspector()
{
    const auto *clip = currentClip();
    if (clip == nullptr || !m_selectedKey.has_value()) {
        m_keyInspector->setVisible(false);
        return;
    }
    if (m_selectedKey->trackIndex >= clip->tracks.size()) {
        m_keyInspector->setVisible(false);
        return;
    }
    const auto &track = clip->tracks[m_selectedKey->trackIndex];
    if (m_selectedKey->keyIndex >= track.keyframes.size()) {
        m_keyInspector->setVisible(false);
        return;
    }

    const auto &key = track.keyframes[m_selectedKey->keyIndex];
    m_keyInspector->setVisible(true);

    m_updating = true;
    m_keyLabel->setText(QString::fromStdString(track.propertyPath));
    m_keyTimeSpin->setRange(0.0, std::max(0.0, static_cast<double>(clip->duration)));
    m_keyTimeSpin->setValue(key.time);

    m_keyBoolEdit->setVisible(false);
    m_keyIntEdit->setVisible(false);
    m_keyFloatEdit->setVisible(false);
    m_keyVec2Host->setVisible(false);
    m_keyColorEdit->setVisible(false);
    m_keyStringEdit->setVisible(false);

    if (const auto *b = std::get_if<bool>(&key.value)) {
        m_keyBoolEdit->setVisible(true);
        m_keyBoolEdit->setChecked(*b);
    } else if (const auto *iVal = std::get_if<int>(&key.value)) {
        m_keyIntEdit->setVisible(true);
        m_keyIntEdit->setValue(*iVal);
    } else if (const auto *fVal = std::get_if<float>(&key.value)) {
        m_keyFloatEdit->setVisible(true);
        const bool isRot = isRotationPath(track.propertyPath);
        m_keyFloatEdit->setSuffix(isRot ? i18n(" deg") : QString());
        m_keyFloatEdit->setValue(isRot ? glm::degrees(*fVal) : *fVal);
    } else if (const auto *v2 = std::get_if<kaira::shared::Vec2>(&key.value)) {
        m_keyVec2Host->setVisible(true);
        m_keyVec2X->setValue(v2->x);
        m_keyVec2Y->setValue(v2->y);
    } else if (const auto *v4 = std::get_if<kaira::shared::Vec4>(&key.value)) {
        m_keyColorEdit->setVisible(true);
        m_keyColorEdit->setColor(QColor::fromRgbF(v4->x, v4->y, v4->z, v4->w));
    } else if (const auto *str = std::get_if<std::string>(&key.value)) {
        m_keyStringEdit->setVisible(true);
        m_keyStringEdit->setText(QString::fromStdString(*str));
    }
    m_updating = false;
}

void AnimationTimelineWidget::updatePlaybackControls()
{
    m_playPauseButton->setIcon(QIcon::fromTheme(m_isPlaying ? QStringLiteral("media-playback-pause") : QStringLiteral("media-playback-start")));
    m_playPauseButton->setText(m_isPlaying ? i18n("Pause") : i18n("Play"));
}

void AnimationTimelineWidget::emitPreviewState()
{
    const auto *clip = currentClip();
    if (clip == nullptr || m_entityId == kaira::shared::kInvalidEntityId) {
        Q_EMIT previewCleared();
        return;
    }
    Q_EMIT previewChanged(m_entityId, QString::fromStdString(clip->name), m_playheadTime);
}

void AnimationTimelineWidget::onClipSelected(int index)
{
    if (m_updating) {
        return;
    }
    stopPreview();
    m_selectedClipIndex = index;
    m_selectedKey.reset();
    m_playheadTime = 0.0;
    rebuildUi();
}

void AnimationTimelineWidget::onAddClip()
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;

    kaira::shared::PropertyAnimationClip clip;
    clip.name = makeUniqueClipName(newVal, "clip");
    clip.duration = 1.0f;
    clip.loop = false;
    clip.speed = 1.0f;
    newVal.clips.push_back(std::move(clip));
    if (newVal.defaultClip.empty()) {
        newVal.defaultClip = newVal.clips.back().name;
    }

    m_selectedClipIndex = static_cast<int>(newVal.clips.size()) - 1;
    m_selectedKey.reset();
    m_playheadTime = 0.0;
    applyPlayerEdit(oldVal, newVal, i18n("Add Animation Clip"));
}

void AnimationTimelineWidget::onRenameClip()
{
    const auto *player = currentPlayer();
    const auto *clip = currentClip();
    if (player == nullptr || clip == nullptr) {
        return;
    }

    bool ok = false;
    const QString input = QInputDialog::getText(this, i18n("Rename Clip"), i18n("Clip name:"), QLineEdit::Normal, QString::fromStdString(clip->name), &ok);
    if (!ok) {
        return;
    }
    const std::string newName = input.trimmed().toStdString();
    if (newName.empty()) {
        KMessageBox::error(this, i18n("Clip name cannot be empty."), i18n("Rename Clip"));
        return;
    }
    if (newName == clip->name) {
        return;
    }
    const bool duplicate = std::any_of(player->clips.begin(), player->clips.end(), [&newName](const auto &c) {
        return c.name == newName;
    });
    if (duplicate) {
        KMessageBox::error(this, i18n("A clip named '%1' already exists.", QString::fromStdString(newName)), i18n("Rename Clip"));
        return;
    }

    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    if (auto *targetClip = mutableCurrentClip(newVal)) {
        if (newVal.defaultClip == targetClip->name) {
            newVal.defaultClip = newName;
        }
        targetClip->name = newName;
    }
    applyPlayerEdit(oldVal, newVal, i18n("Rename Animation Clip"));
}

void AnimationTimelineWidget::onDeleteClip()
{
    const auto *player = currentPlayer();
    if (player == nullptr || m_selectedClipIndex < 0 || static_cast<std::size_t>(m_selectedClipIndex) >= player->clips.size()) {
        return;
    }

    stopPreview();
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    const std::string removedName = newVal.clips[static_cast<std::size_t>(m_selectedClipIndex)].name;
    newVal.clips.erase(newVal.clips.begin() + m_selectedClipIndex);
    if (newVal.defaultClip == removedName) {
        newVal.defaultClip = newVal.clips.empty() ? std::string() : newVal.clips.front().name;
    }
    m_selectedKey.reset();
    applyPlayerEdit(oldVal, newVal, i18n("Delete Animation Clip"));
}

void AnimationTimelineWidget::onClipMetadataEdited()
{
    if (m_updating) {
        return;
    }
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr) {
        return;
    }
    clip->duration = std::max(0.0f, static_cast<float>(m_durationSpin->value()));
    clip->speed = std::max(0.0f, static_cast<float>(m_speedSpin->value()));
    clip->loop = m_loopCheck->isChecked();

    if (clip->duration == oldVal.clips[static_cast<std::size_t>(m_selectedClipIndex)].duration
        && clip->speed == oldVal.clips[static_cast<std::size_t>(m_selectedClipIndex)].speed
        && clip->loop == oldVal.clips[static_cast<std::size_t>(m_selectedClipIndex)].loop) {
        return;
    }
    applyPlayerEdit(oldVal, newVal, i18n("Edit Animation Clip"));
}

void AnimationTimelineWidget::onAddTrackPreset(const QString &propertyPath)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr) {
        return;
    }

    kaira::shared::PropertyAnimationTrack track;
    track.targetEntityId = kaira::shared::kInvalidEntityId;
    track.propertyPath = propertyPath.toStdString();
    track.interpolation = (propertyPath == QStringLiteral("sprite.visible")) ? kaira::shared::PropertyAnimationInterpolation::Step
                                                                             : kaira::shared::PropertyAnimationInterpolation::Linear;

    const kaira::shared::OverrideValue initialVal = defaultValueForTrack(m_scene, m_entityId, track, 0.0f, 0.0f);
    track.keyframes.push_back(kaira::shared::PropertyKeyframe{0.0f, initialVal});
    clip->tracks.push_back(std::move(track));

    m_selectedKey = SelectedKeyframe{clip->tracks.size() - 1, 0};
    applyPlayerEdit(oldVal, newVal, i18n("Add Animation Track"));
}

void AnimationTimelineWidget::onAddScriptTrack()
{
    const auto *player = currentPlayer();
    if (player == nullptr || m_scene == nullptr) {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(i18n("Add Script Property Track"));
    auto *form = new QFormLayout(&dialog);

    auto *targetCombo = new QComboBox(&dialog);
    targetCombo->addItem(i18n("Self"), QVariant::fromValue<qulonglong>(kaira::shared::kInvalidEntityId));
    for (const auto &entity : m_scene->entities) {
        if (entity.id == m_entityId) {
            continue;
        }
        targetCombo->addItem(QString::fromStdString(entity.name), QVariant::fromValue<qulonglong>(entity.id));
    }
    form->addRow(i18n("Target Entity:"), targetCombo);

    auto *propEdit = new QLineEdit(&dialog);
    propEdit->setPlaceholderText(QStringLiteral("speed"));
    form->addRow(i18n("Property Name:"), propEdit);

    auto *typeCombo = new QComboBox(&dialog);
    typeCombo->addItem(i18n("Float"), 2);
    typeCombo->addItem(i18n("Int"), 1);
    typeCombo->addItem(i18n("Bool"), 0);
    typeCombo->addItem(i18n("Vec2"), 3);
    typeCombo->addItem(i18n("Color (Vec4)"), 4);
    typeCombo->addItem(i18n("String"), 5);
    form->addRow(i18n("Value Type:"), typeCombo);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const std::string propName = propEdit->text().trimmed().toStdString();
    if (propName.empty()) {
        return;
    }

    kaira::shared::OverrideValue fallback;
    switch (typeCombo->currentData().toInt()) {
    case 0:
        fallback = false;
        break;
    case 1:
        fallback = 0;
        break;
    case 3:
        fallback = kaira::shared::Vec2{0.0f, 0.0f};
        break;
    case 4:
        fallback = kaira::shared::Vec4{1.0f, 1.0f, 1.0f, 1.0f};
        break;
    case 5:
        fallback = std::string();
        break;
    default:
        fallback = 0.0f;
        break;
    }

    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr) {
        return;
    }

    kaira::shared::PropertyAnimationTrack track;
    track.targetEntityId = static_cast<std::uint64_t>(targetCombo->currentData().toULongLong());
    track.propertyPath = "script." + propName;
    track.interpolation =
        isInterpolableValue(fallback) ? kaira::shared::PropertyAnimationInterpolation::Linear : kaira::shared::PropertyAnimationInterpolation::Step;
    track.keyframes.push_back(kaira::shared::PropertyKeyframe{0.0f, fallback});
    clip->tracks.push_back(std::move(track));

    m_selectedKey = SelectedKeyframe{clip->tracks.size() - 1, 0};
    applyPlayerEdit(oldVal, newVal, i18n("Add Script Animation Track"));
}

void AnimationTimelineWidget::onPlayPause()
{
    const auto *clip = currentClip();
    if (clip == nullptr) {
        return;
    }
    m_isPlaying = !m_isPlaying;
    if (m_isPlaying) {
        if (!clip->loop && m_playheadTime >= static_cast<double>(clip->duration)) {
            m_playheadTime = 0.0;
        }
        m_previewTimer->start();
        emitPreviewState();
    } else {
        m_previewTimer->stop();
    }
    updatePlaybackControls();
}

void AnimationTimelineWidget::onStop()
{
    m_isPlaying = false;
    m_previewTimer->stop();
    m_playheadTime = 0.0;
    m_updating = true;
    m_timeSpin->setValue(0.0);
    m_updating = false;
    static_cast<TimelineCanvas *>(m_canvas)->setPlayhead(0.0);
    updatePlaybackControls();
    Q_EMIT previewCleared();
}

void AnimationTimelineWidget::onPreviewTick()
{
    const auto *clip = currentClip();
    if (clip == nullptr) {
        stopPreview();
        return;
    }
    const double duration = std::max(0.0, static_cast<double>(clip->duration));
    const double step = (static_cast<double>(kPreviewTickMs) / 1000.0) * std::max(0.0, static_cast<double>(clip->speed));
    m_playheadTime += step;

    if (duration <= 0.0) {
        m_playheadTime = 0.0;
        if (!clip->loop) {
            m_isPlaying = false;
            m_previewTimer->stop();
        }
    } else if (clip->loop) {
        m_playheadTime = std::fmod(m_playheadTime, duration);
    } else if (m_playheadTime >= duration) {
        m_playheadTime = duration;
        m_isPlaying = false;
        m_previewTimer->stop();
    }

    m_updating = true;
    m_timeSpin->setValue(m_playheadTime);
    m_updating = false;
    static_cast<TimelineCanvas *>(m_canvas)->setPlayhead(m_playheadTime);
    updatePlaybackControls();
    emitPreviewState();
}

void AnimationTimelineWidget::onPlayheadSpinChanged(double value)
{
    if (m_updating) {
        return;
    }
    m_playheadTime = std::max(0.0, value);
    static_cast<TimelineCanvas *>(m_canvas)->setPlayhead(m_playheadTime);
    emitPreviewState();
}

void AnimationTimelineWidget::insertKeyframeAt(std::size_t trackIndex, float time)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || trackIndex >= clip->tracks.size()) {
        return;
    }

    auto &track = clip->tracks[trackIndex];
    const float clampedTime = std::clamp(time, 0.0f, std::max(0.0f, clip->duration));
    const kaira::shared::OverrideValue fallback = track.keyframes.empty() ? kaira::shared::OverrideValue{0.0f} : track.keyframes.front().value;
    const kaira::shared::OverrideValue value = defaultValueForTrack(m_scene, m_entityId, track, clampedTime, fallback);
    track.keyframes.push_back(kaira::shared::PropertyKeyframe{clampedTime, value});
    const std::size_t sortedIndex = sortKeyframesAndTrackIndex(track.keyframes, track.keyframes.size() - 1);

    m_selectedKey = SelectedKeyframe{trackIndex, sortedIndex};
    applyPlayerEdit(oldVal, newVal, i18n("Add Keyframe"));
}

void AnimationTimelineWidget::removeKeyframeAt(std::size_t trackIndex, std::size_t keyIndex)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || trackIndex >= clip->tracks.size() || keyIndex >= clip->tracks[trackIndex].keyframes.size()) {
        return;
    }

    auto &keys = clip->tracks[trackIndex].keyframes;
    keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(keyIndex));
    m_selectedKey.reset();
    applyPlayerEdit(oldVal, newVal, i18n("Delete Keyframe"));
}

void AnimationTimelineWidget::removeTrackAt(std::size_t trackIndex)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || trackIndex >= clip->tracks.size()) {
        return;
    }

    clip->tracks.erase(clip->tracks.begin() + static_cast<std::ptrdiff_t>(trackIndex));
    m_selectedKey.reset();
    applyPlayerEdit(oldVal, newVal, i18n("Remove Animation Track"));
}

void AnimationTimelineWidget::toggleTrackInterpolation(std::size_t trackIndex)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || trackIndex >= clip->tracks.size()) {
        return;
    }

    auto &track = clip->tracks[trackIndex];
    track.interpolation = (track.interpolation == kaira::shared::PropertyAnimationInterpolation::Step) ? kaira::shared::PropertyAnimationInterpolation::Linear
                                                                                                       : kaira::shared::PropertyAnimationInterpolation::Step;
    applyPlayerEdit(oldVal, newVal, i18n("Change Track Interpolation"));
}

void AnimationTimelineWidget::changeTrackTarget(std::size_t trackIndex, std::uint64_t newTargetId)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || trackIndex >= clip->tracks.size()) {
        return;
    }
    clip->tracks[trackIndex].targetEntityId = newTargetId;
    applyPlayerEdit(oldVal, newVal, i18n("Change Track Target"));
}

void AnimationTimelineWidget::commitKeyframeDrag(std::size_t trackIndex, std::size_t keyIndex, float newTime)
{
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || trackIndex >= clip->tracks.size() || keyIndex >= clip->tracks[trackIndex].keyframes.size()) {
        return;
    }

    auto &keys = clip->tracks[trackIndex].keyframes;
    keys[keyIndex].time = std::clamp(newTime, 0.0f, std::max(0.0f, clip->duration));
    const std::size_t sortedIndex = sortKeyframesAndTrackIndex(keys, keyIndex);
    m_selectedKey = SelectedKeyframe{trackIndex, sortedIndex};
    applyPlayerEdit(oldVal, newVal, i18n("Move Keyframe"));
}

void AnimationTimelineWidget::onKeyTimeEdited()
{
    if (m_updating || !m_selectedKey.has_value()) {
        return;
    }
    commitKeyframeDrag(m_selectedKey->trackIndex, m_selectedKey->keyIndex, static_cast<float>(m_keyTimeSpin->value()));
}

void AnimationTimelineWidget::onKeyValueEdited()
{
    if (m_updating || !m_selectedKey.has_value()) {
        return;
    }
    const auto *player = currentPlayer();
    if (player == nullptr) {
        return;
    }
    const kaira::shared::AnimationPlayerComponent oldVal = *player;
    kaira::shared::AnimationPlayerComponent newVal = *player;
    auto *clip = mutableCurrentClip(newVal);
    if (clip == nullptr || m_selectedKey->trackIndex >= clip->tracks.size()) {
        return;
    }
    auto &track = clip->tracks[m_selectedKey->trackIndex];
    if (m_selectedKey->keyIndex >= track.keyframes.size()) {
        return;
    }

    kaira::shared::OverrideValue &value = track.keyframes[m_selectedKey->keyIndex].value;
    if (std::holds_alternative<bool>(value)) {
        value = m_keyBoolEdit->isChecked();
    } else if (std::holds_alternative<int>(value)) {
        value = m_keyIntEdit->value();
    } else if (std::holds_alternative<float>(value)) {
        const float raw = static_cast<float>(m_keyFloatEdit->value());
        value = isRotationPath(track.propertyPath) ? glm::radians(raw) : raw;
    } else if (std::holds_alternative<kaira::shared::Vec2>(value)) {
        value = kaira::shared::Vec2{static_cast<float>(m_keyVec2X->value()), static_cast<float>(m_keyVec2Y->value())};
    } else if (std::holds_alternative<kaira::shared::Vec4>(value)) {
        const QColor c = m_keyColorEdit->color();
        value =
            kaira::shared::Vec4{static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), static_cast<float>(c.alphaF())};
    } else if (std::holds_alternative<std::string>(value)) {
        value = m_keyStringEdit->text().toStdString();
    }

    applyPlayerEdit(oldVal, newVal, i18n("Edit Keyframe Value"));
}
