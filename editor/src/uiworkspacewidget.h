// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "uipreviewwindow.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QWidget>

class KDirWatch;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QToolButton;

class UiWorkspaceWidget : public QWidget
{
    Q_OBJECT

public:
    explicit UiWorkspaceWidget(QWidget *parent = nullptr);
    ~UiWorkspaceWidget() override;

    void setProjectRoot(const QString &path);
    void clearProjectRoot();

    void previewDocument(const QString &path);
    void previewFont(const QString &path);
    void reloadIfWatching(const QString &path);

Q_SIGNALS:
    void editSourceRequested(const QString &path);
    void previewError(const QString &message);

private Q_SLOTS:
    void onOpenFile();
    void onReload();
    void onEditSource();
    void onDefaultThemeToggled(bool checked);
    void onResolutionPresetChanged(int index);
    void onAddFont();
    void onRemoveFont();
    void onFontMetadataLoaded(const UiFontMetadataInfo &info);
    void onSampleTextChanged(const QString &text);
    void onCreateDataModel();
    void onRemoveDataModel();
    void onActiveModelChanged(const QString &modelName);
    void onAddDataRow();
    void onRemoveDataRow();
    void onDataRowChanged(int row, int column);
    void onEmitEvent();
    void onWatchedFileChanged(const QString &path);

private:
    void setupToolbar(QWidget *parent);
    QWidget *createPreviewPanel(QWidget *parent);
    QWidget *createSidebarPanel(QWidget *parent);
    QWidget *createFontsTab(QWidget *parent);
    QWidget *createDataModelTab(QWidget *parent);
    QWidget *createEventsTab(QWidget *parent);
    void updateWatchList();
    void scanProjectFonts();
    void pushFontsToPreview();
    void pushDataModelsToPreview();
    void populateDataModelTable(const QString &modelName);
    void updateHeaderLabel();
    void applyResolutionPreset();

    QString m_projectRoot;
    QString m_activePath;
    QStringList m_watchedPaths;
    QList<UiPreviewFontEntry> m_fonts;
    QMap<QString, QList<UiDataModelEntry>> m_dataModels;
    bool m_updatingDataTable = false;

    KDirWatch *m_fileWatch = nullptr;
    UiPreviewWindow *m_previewWindow = nullptr;
    QWidget *m_previewFrame = nullptr;
    QWidget *m_previewContainer = nullptr;

    QLabel *m_activeFileLabel = nullptr;
    QToolButton *m_openButton = nullptr;
    QToolButton *m_reloadButton = nullptr;
    QToolButton *m_autoReloadButton = nullptr;
    QToolButton *m_themeToggleButton = nullptr;
    QComboBox *m_resolutionCombo = nullptr;
    QToolButton *m_editSourceButton = nullptr;

    QListWidget *m_fontList = nullptr;
    QLabel *m_fontMetaLabel = nullptr;
    QLineEdit *m_sampleTextEdit = nullptr;

    QComboBox *m_modelSelector = nullptr;
    QTableWidget *m_dataTable = nullptr;

    QPlainTextEdit *m_eventLog = nullptr;
    QLineEdit *m_emitEventEdit = nullptr;
};
