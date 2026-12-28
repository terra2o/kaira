// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <kaira/runtime/engine.hpp>
#include <kaira/runtime/ui_context.hpp>

#include <QList>
#include <QMap>
#include <QPointF>
#include <QString>
#include <QWindow>

#include <cstdint>

struct UiPreviewFontEntry {
    QString path;
    bool fallback = false;
};

struct UiFontMetadataInfo {
    QString path;
    QString familyName;
    QString styleName;
    int32_t numFaces = 0;
    int32_t numGlyphs = 0;
    int32_t unitsPerEm = 0;
    int32_t ascender = 0;
    int32_t descender = 0;
    int32_t height = 0;
};

enum class UiDataValueType {
    Bool,
    Int,
    Double,
    String,
};

struct UiDataModelEntry {
    QString key;
    UiDataValueType type = UiDataValueType::String;
    QString rawValue;
};

class UiPreviewWindow : public QWindow
{
    Q_OBJECT

public:
    enum class PreviewMode {
        None,
        Document,
        Font,
    };

    explicit UiPreviewWindow(QWindow *parent = nullptr);
    ~UiPreviewWindow() override;

    void setProjectRoot(const QString &path);
    void setDefaultThemeEnabled(bool enabled);
    [[nodiscard]] bool defaultThemeEnabled() const;

    void loadDocument(const QString &path);
    void loadFontPreview(const QString &path);
    void clearPreview();
    void reload();

    void setSampleText(const QString &text);
    void setPreviewFonts(const QList<UiPreviewFontEntry> &fonts);
    void setDataModels(const QMap<QString, QList<UiDataModelEntry>> &models);
    void emitCustomEvent(const QString &eventName);

    [[nodiscard]] PreviewMode previewMode() const;
    [[nodiscard]] QString activeFilePath() const;

Q_SIGNALS:
    void fontMetadataLoaded(const UiFontMetadataInfo &info);
    void uiEventTriggered(const QString &eventName, const QString &argsText);
    void previewError(const QString &message);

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
    bool tryInitEngine();
    void rebuildPreview();
    void applyFonts();
    void loadFallbackSystemFont();
    void applyDataModels();
    void loadActiveDocument();
    void loadActiveFontSpecimen();
    void renderNow();

    kaira::runtime::Engine m_engine;
    kaira::runtime::UiDocumentHandle m_activeDocument{};
    QString m_projectRoot;
    QString m_activePath;
    QString m_sampleText = QStringLiteral("The quick brown fox jumps over the lazy dog 0123456789");
    QList<UiPreviewFontEntry> m_previewFonts;
    QMap<QString, QList<UiDataModelEntry>> m_dataModels;
    QPointF m_lastMousePos;
    bool m_hasLastMousePos = false;
    bool m_defaultThemeEnabled = true;
    bool m_initFailed = false;
    PreviewMode m_mode = PreviewMode::None;
};
