// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "uipreviewwindow.h"
#include "nativewindowhandle.h"

#include <KLocalizedString>

#include <QEvent>
#include <QExposeEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QStringList>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <type_traits>
#include <variant>

namespace
{

QString escapeXml(const QString &input)
{
    QString out = input;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    out.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    return out;
}

QString formatUiValue(const kaira::runtime::UiValue &value)
{
    return std::visit(
        [](const auto &v) -> QString {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::monostate>) {
                return QStringLiteral("null");
            } else if constexpr (std::is_same_v<T, bool>) {
                return v ? QStringLiteral("true") : QStringLiteral("false");
            } else if constexpr (std::is_same_v<T, std::int64_t>) {
                return QString::number(static_cast<qlonglong>(v));
            } else if constexpr (std::is_same_v<T, double>) {
                return QString::number(v);
            } else {
                return QString::fromStdString(v);
            }
        },
        value);
}

QString formatUiEventArgs(std::span<const kaira::runtime::UiValue> args)
{
    QStringList parts;
    parts.reserve(static_cast<qsizetype>(args.size()));
    for (const auto &arg : args) {
        parts.append(formatUiValue(arg));
    }
    return parts.join(QStringLiteral(", "));
}

kaira::runtime::UiValue parseDataValue(const UiDataModelEntry &entry)
{
    switch (entry.type) {
    case UiDataValueType::Bool: {
        const QString lowered = entry.rawValue.trimmed().toLower();
        return lowered == QStringLiteral("true") || lowered == QStringLiteral("1") || lowered == QStringLiteral("yes");
    }
    case UiDataValueType::Int: {
        bool ok = false;
        const qlonglong parsed = entry.rawValue.trimmed().toLongLong(&ok);
        return ok ? static_cast<std::int64_t>(parsed) : std::int64_t{0};
    }
    case UiDataValueType::Double: {
        bool ok = false;
        const double parsed = entry.rawValue.trimmed().toDouble(&ok);
        return ok ? parsed : 0.0;
    }
    case UiDataValueType::String:
    default:
        return entry.rawValue.toStdString();
    }
}

QString buildFontSpecimenRml(const UiFontMetadataInfo &info, const QString &sampleText)
{
    const QString family = escapeXml(info.familyName.isEmpty() ? QFileInfo(info.path).completeBaseName() : info.familyName);
    const QString style = escapeXml(info.styleName.isEmpty() ? QStringLiteral("Regular") : info.styleName);
    const QString sample = escapeXml(sampleText);

    return QStringLiteral(
               R"(<rml>
<head>
    <style>
        body {
            background-color: #161920;
            color: #e6ebf5;
            font-family: "%1";
            padding: 24dp;
        }
        .header {
            margin-bottom: 16dp;
            border-bottom: 1dp #2f3747;
            padding-bottom: 12dp;
        }
        .title {
            font-size: 28dp;
            margin-bottom: 4dp;
        }
        .meta {
            font-size: 13dp;
            color: #9ba7be;
        }
        .row {
            margin-top: 10dp;
        }
        .label {
            font-size: 11dp;
            color: #7d8aa3;
            margin-bottom: 2dp;
        }
        .s12 { font-size: 12dp; }
        .s16 { font-size: 16dp; }
        .s20 { font-size: 20dp; }
        .s28 { font-size: 28dp; }
        .s40 { font-size: 40dp; }
        .chars {
            margin-top: 18dp;
            padding-top: 12dp;
            border-top: 1dp #2f3747;
            font-size: 16dp;
            color: #cbd5e7;
        }
    </style>
</head>
<body>
    <div class="header">
        <div class="title">%1</div>
        <div class="meta">%2 &middot; %3 glyphs &middot; %4 upm &middot; asc %5 / desc %6 / line %7</div>
    </div>
    <div class="row"><div class="label">12dp</div><div class="s12">%8</div></div>
    <div class="row"><div class="label">16dp</div><div class="s16">%8</div></div>
    <div class="row"><div class="label">20dp</div><div class="s20">%8</div></div>
    <div class="row"><div class="label">28dp</div><div class="s28">%8</div></div>
    <div class="row"><div class="label">40dp</div><div class="s40">%8</div></div>
    <div class="chars">
        ABCDEFGHIJKLMNOPQRSTUVWXYZ<br/>
        abcdefghijklmnopqrstuvwxyz<br/>
        0123456789 !@#$%%^&amp;*()[]{}&lt;&gt;.,:;?!&apos;&quot;-_+=
    </div>
</body>
</rml>)")
        .arg(family,
             style,
             QString::number(info.numGlyphs),
             QString::number(info.unitsPerEm),
             QString::number(info.ascender),
             QString::number(info.descender),
             QString::number(info.height),
             sample);
}

QString buildPlaceholderRml()
{
    return QStringLiteral(
        R"(<rml>
<head>
    <style>
        body {
            background-color: #161920;
            color: #9ba7be;
            padding: 32dp;
        }
        .box {
            margin-top: 40dp;
        }
    </style>
</head>
<body>
    <div class="box">No UI document or font loaded. Open an .rml file or a font from FileSystem.</div>
</body>
</rml>)");
}

} // namespace

UiPreviewWindow::UiPreviewWindow(QWindow *parent)
    : QWindow(parent)
{
    setSurfaceType(QSurface::VulkanSurface);
}

UiPreviewWindow::~UiPreviewWindow()
{
    m_engine.shutdown();
}

void UiPreviewWindow::setProjectRoot(const QString &path)
{
    m_projectRoot = path;
    if (m_engine.isInitialized()) {
        m_engine.resources().setProjectRoot(path.toStdString());
        rebuildPreview();
    }
}

void UiPreviewWindow::setDefaultThemeEnabled(bool enabled)
{
    if (m_defaultThemeEnabled == enabled) {
        return;
    }
    m_defaultThemeEnabled = enabled;
    if (m_engine.isInitialized()) {
        m_engine.ui().setDefaultThemeEnabled(enabled);
        rebuildPreview();
    }
}

bool UiPreviewWindow::defaultThemeEnabled() const
{
    return m_defaultThemeEnabled;
}

void UiPreviewWindow::loadDocument(const QString &path)
{
    m_mode = PreviewMode::Document;
    m_activePath = path;
    if (m_engine.isInitialized()) {
        rebuildPreview();
    }
}

void UiPreviewWindow::loadFontPreview(const QString &path)
{
    m_mode = PreviewMode::Font;
    m_activePath = path;
    if (m_engine.isInitialized()) {
        rebuildPreview();
    }
}

void UiPreviewWindow::clearPreview()
{
    m_mode = PreviewMode::None;
    m_activePath.clear();
    if (m_engine.isInitialized()) {
        rebuildPreview();
    }
}

void UiPreviewWindow::reload()
{
    if (m_engine.isInitialized()) {
        rebuildPreview();
    }
}

void UiPreviewWindow::setSampleText(const QString &text)
{
    m_sampleText = text;
    if (m_engine.isInitialized() && m_mode == PreviewMode::Font) {
        rebuildPreview();
    }
}

void UiPreviewWindow::setPreviewFonts(const QList<UiPreviewFontEntry> &fonts)
{
    m_previewFonts = fonts;
    if (m_engine.isInitialized()) {
        rebuildPreview();
    }
}

void UiPreviewWindow::setDataModels(const QMap<QString, QList<UiDataModelEntry>> &models)
{
    m_dataModels = models;
    if (m_engine.isInitialized() && m_mode == PreviewMode::Document) {
        rebuildPreview();
    }
}

void UiPreviewWindow::emitCustomEvent(const QString &eventName)
{
    if (!m_engine.isInitialized() || eventName.trimmed().isEmpty()) {
        return;
    }
    m_engine.ui().emitEvent(eventName.trimmed().toStdString());
    Q_EMIT uiEventTriggered(eventName.trimmed(), QString());
    renderNow();
}

UiPreviewWindow::PreviewMode UiPreviewWindow::previewMode() const
{
    return m_mode;
}

QString UiPreviewWindow::activeFilePath() const
{
    return m_activePath;
}

void UiPreviewWindow::exposeEvent(QExposeEvent *event)
{
    QWindow::exposeEvent(event);
    if (!isExposed()) {
        return;
    }
    if (!m_engine.isInitialized() && !m_initFailed) {
        if (!tryInitEngine()) {
            return;
        }
    }
    renderNow();
}

void UiPreviewWindow::resizeEvent(QResizeEvent *event)
{
    QWindow::resizeEvent(event);
    if (!m_engine.isInitialized()) {
        if (isExposed() && !m_initFailed) {
            if (tryInitEngine()) {
                renderNow();
            }
        }
        return;
    }
    const qreal dpr = devicePixelRatio();
    const auto pixelW = static_cast<uint32_t>(qMax(0, qRound(event->size().width() * dpr)));
    const auto pixelH = static_cast<uint32_t>(qMax(0, qRound(event->size().height() * dpr)));
    if (pixelW > 0 && pixelH > 0) {
        m_engine.resize(pixelW, pixelH);
        renderNow();
    }
}

void UiPreviewWindow::keyPressEvent(QKeyEvent *event)
{
    if (m_engine.isInitialized()) {
        const auto key = qtKeyToKeyCode(event->key());
        if (key != kaira::runtime::KeyCode::Unknown) {
            m_engine.forwardKeyEvent(key, true, event->isAutoRepeat());
        }
        const QString text = event->text();
        if (!text.isEmpty()) {
            m_engine.forwardTextInput(text.toUtf8().toStdString());
        }
        renderNow();
    }
    QWindow::keyPressEvent(event);
}

void UiPreviewWindow::keyReleaseEvent(QKeyEvent *event)
{
    if (m_engine.isInitialized()) {
        const auto key = qtKeyToKeyCode(event->key());
        if (key != kaira::runtime::KeyCode::Unknown) {
            m_engine.forwardKeyEvent(key, false, event->isAutoRepeat());
        }
        renderNow();
    }
    QWindow::keyReleaseEvent(event);
}

void UiPreviewWindow::mousePressEvent(QMouseEvent *event)
{
    requestActivate();
    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const QPointF pos = event->position() * dpr;
        m_lastMousePos = pos;
        m_hasLastMousePos = true;
        const auto button = qtButtonToMouseButton(event->button());
        if (button != kaira::runtime::MouseButton::Count) {
            m_engine.forwardMouseButtonEvent(button, true, static_cast<float>(pos.x()), static_cast<float>(pos.y()));
        }
        renderNow();
    }
    QWindow::mousePressEvent(event);
}

void UiPreviewWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const QPointF pos = event->position() * dpr;
        const auto button = qtButtonToMouseButton(event->button());
        if (button != kaira::runtime::MouseButton::Count) {
            m_engine.forwardMouseButtonEvent(button, false, static_cast<float>(pos.x()), static_cast<float>(pos.y()));
        }
        renderNow();
    }
    QWindow::mouseReleaseEvent(event);
}

void UiPreviewWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (m_engine.isInitialized()) {
        const qreal dpr = devicePixelRatio();
        const QPointF pos = event->position() * dpr;
        const QPointF delta = m_hasLastMousePos ? (pos - m_lastMousePos) : QPointF(0.0, 0.0);
        m_lastMousePos = pos;
        m_hasLastMousePos = true;
        m_engine.forwardMouseMotion(static_cast<float>(pos.x()), static_cast<float>(pos.y()), static_cast<float>(delta.x()), static_cast<float>(delta.y()));
        renderNow();
    }
    QWindow::mouseMoveEvent(event);
}

void UiPreviewWindow::wheelEvent(QWheelEvent *event)
{
    if (m_engine.isInitialized()) {
        const QPoint delta = event->angleDelta();
        const float dx = static_cast<float>(delta.x()) / 120.0f;
        const float dy = static_cast<float>(delta.y()) / 120.0f;
        if (dx != 0.0f || dy != 0.0f) {
            m_engine.forwardMouseWheel(dx, dy);
            renderNow();
        }
    }
    QWindow::wheelEvent(event);
}

void UiPreviewWindow::focusOutEvent(QFocusEvent *event)
{
    if (m_engine.isInitialized()) {
        m_engine.forwardFocusLost();
        renderNow();
    }
    QWindow::focusOutEvent(event);
}

bool UiPreviewWindow::event(QEvent *event)
{
    if (event->type() == QEvent::UpdateRequest) {
        renderNow();
        return true;
    }
    return QWindow::event(event);
}

bool UiPreviewWindow::tryInitEngine()
{
    const auto handle = nativeWindowHandleFor(this);
    if (handle.system == kaira::runtime::NativeWindowSystem::None || handle.width == 0 || handle.height == 0) {
        // surface or size may not be ready on the first expose of a hidden stacked tab
        return false;
    }

    if (!m_engine.initEmbedded(handle)) {
        m_initFailed = true;
        Q_EMIT previewError(i18n("Failed to initialize embedded UI preview renderer."));
        return false;
    }

    if (!m_engine.ui().isInitialized()) {
        m_initFailed = true;
        Q_EMIT previewError(i18n("Failed to initialize RmlUi context for UI preview."));
        return false;
    }

    m_engine.setUseSceneCamera(false);
    m_engine.setScriptsEnabled(false);
    m_engine.ui().setResourceManager(&m_engine.resources());
    m_engine.ui().setDefaultThemeEnabled(m_defaultThemeEnabled);
    if (!m_projectRoot.isEmpty()) {
        m_engine.resources().setProjectRoot(m_projectRoot.toStdString());
    }

    rebuildPreview();
    return true;
}

void UiPreviewWindow::rebuildPreview()
{
    if (!m_engine.isInitialized()) {
        return;
    }

    m_engine.ui().clearDocuments();
    m_activeDocument = {};
    m_engine.ui().clearDataModels();
    m_engine.ui().setDefaultThemeEnabled(m_defaultThemeEnabled);

    applyFonts();
    applyDataModels();

    switch (m_mode) {
    case PreviewMode::Document:
        loadActiveDocument();
        break;
    case PreviewMode::Font:
        loadActiveFontSpecimen();
        break;
    case PreviewMode::None: {
        const std::string rml = buildPlaceholderRml().toStdString();
        m_activeDocument = m_engine.ui().loadDocumentFromMemory(rml, "kaira_preview_placeholder.rml");
        break;
    }
    }

    renderNow();
}

void UiPreviewWindow::applyFonts()
{
    bool loadedAny = false;
    for (const UiPreviewFontEntry &entry : m_previewFonts) {
        if (entry.path.trimmed().isEmpty()) {
            continue;
        }
        if (m_engine.ui().loadFontFaceFromFile(entry.path.toStdString(), entry.fallback)) {
            loadedAny = true;
        } else {
            Q_EMIT previewError(i18n("Failed to load preview font: %1", entry.path));
        }
    }

    if (!loadedAny) {
        loadFallbackSystemFont();
    }
}

void UiPreviewWindow::loadFallbackSystemFont()
{
    static constexpr std::array<const char *, 5> kCandidates = {
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        "/usr/share/fonts/abattis-cantarell-fonts/Cantarell-Regular.otf",
    };

    for (const char *candidate : kCandidates) {
        if (QFileInfo::exists(QString::fromLatin1(candidate))) {
            if (m_engine.ui().loadFontFaceFromFile(candidate, true)) {
                return;
            }
        }
    }
}

void UiPreviewWindow::applyDataModels()
{
    for (auto it = m_dataModels.cbegin(); it != m_dataModels.cend(); ++it) {
        const QString &modelName = it.key();
        if (modelName.trimmed().isEmpty()) {
            continue;
        }
        const std::string modelStd = modelName.trimmed().toStdString();
        if (!m_engine.ui().createDataModel(modelStd)) {
            continue;
        }
        for (const UiDataModelEntry &entry : it.value()) {
            if (entry.key.trimmed().isEmpty()) {
                continue;
            }
            m_engine.ui().setDataModelValue(modelStd, entry.key.trimmed().toStdString(), parseDataValue(entry));
        }
    }
}

void UiPreviewWindow::loadActiveDocument()
{
    if (m_activePath.isEmpty()) {
        return;
    }
    m_activeDocument = m_engine.ui().loadDocumentFromFile(m_activePath.toStdString());
    if (!m_activeDocument.isValid()) {
        Q_EMIT previewError(i18n("Failed to load UI document: %1", m_activePath));
    }
}

void UiPreviewWindow::loadActiveFontSpecimen()
{
    if (m_activePath.isEmpty()) {
        return;
    }

    std::string error;
    const auto fontHandle = m_engine.resources().loadFont(m_activePath.toStdString(), &error);
    if (!fontHandle.isValid()) {
        Q_EMIT previewError(i18n("Failed to load font '%1': %2", m_activePath, QString::fromStdString(error)));
        return;
    }

    const auto *fontRes = m_engine.resources().getFont(fontHandle);
    if (fontRes == nullptr) {
        return;
    }

    UiFontMetadataInfo info;
    info.path = m_activePath;
    info.familyName = QString::fromStdString(fontRes->familyName);
    info.styleName = QString::fromStdString(fontRes->styleName);
    info.numFaces = fontRes->numFaces;
    info.numGlyphs = fontRes->numGlyphs;
    info.unitsPerEm = fontRes->unitsPerEm;
    info.ascender = fontRes->ascender;
    info.descender = fontRes->descender;
    info.height = fontRes->height;

    if (!m_engine.ui().loadFontFaceFromFile(m_activePath.toStdString(), false)) {
        Q_EMIT previewError(i18n("Failed to register font face in UI context: %1", m_activePath));
        return;
    }

    const std::string specimenRml = buildFontSpecimenRml(info, m_sampleText).toStdString();
    m_activeDocument = m_engine.ui().loadDocumentFromMemory(specimenRml, "kaira_font_specimen.rml");
    Q_EMIT fontMetadataLoaded(info);
}

void UiPreviewWindow::renderNow()
{
    if (!m_engine.isInitialized() || !isExposed()) {
        return;
    }
    m_engine.update();
    m_engine.renderFrame();
}
