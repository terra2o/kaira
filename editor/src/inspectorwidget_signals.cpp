// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "atlasregiondialog.h"
#include "inspectorwidget.h"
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
        KMessageBox::information(this, i18n("Attach a Lua script to at least one entity before connecting a signal."), i18n("Connect Signal"));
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
