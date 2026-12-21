// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"

#include "accounts/account.hpp"
#include "common/json.hpp"
#include "java/java_locator.hpp"
#include "launch/command_builder.hpp"
#include "launch/game_process.hpp"
#include "launch/installed_version.hpp"
#include "launch/native_extractor.hpp"
#include "meta/rule.hpp"
#include "meta/version_info.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTextCursor>
#include <QVBoxLayout>
#include <QWidget>

namespace modtaker {

MainWindow::MainWindow(QWidget *parent, const InstallOptions &installOptions, const QString &settingsPath)
    : QMainWindow(parent)
    , m_settings(settingsPath.isEmpty()
                     ? new QSettings(this)
                     : new QSettings(settingsPath, QSettings::IniFormat, this))
{
    setWindowTitle(QStringLiteral("ModTaker Launcher"));
    resize(900, 660);

    auto *central = new QWidget(this);
    auto *mainLayout = new QVBoxLayout(central);
    auto *form = new QFormLayout;

    m_dataDirectoryEdit = new QLineEdit(central);
    m_dataDirectoryEdit->setObjectName(QStringLiteral("dataDirEdit"));
    m_browseDataDirectoryButton = new QPushButton(QStringLiteral("Examinar..."), central);
    m_browseDataDirectoryButton->setObjectName(QStringLiteral("browseDataDirButton"));
    auto *dataDirectoryRow = new QHBoxLayout;
    dataDirectoryRow->addWidget(m_dataDirectoryEdit, 1);
    dataDirectoryRow->addWidget(m_browseDataDirectoryButton);
    form->addRow(QStringLiteral("Carpeta de datos:"), dataDirectoryRow);

    m_instanceCombo = new QComboBox(central);
    m_instanceCombo->setObjectName(QStringLiteral("instanceCombo"));
    m_newInstanceButton = new QPushButton(QStringLiteral("Nueva..."), central);
    m_newInstanceButton->setObjectName(QStringLiteral("newInstanceButton"));
    m_deleteInstanceButton = new QPushButton(QStringLiteral("Eliminar"), central);
    m_deleteInstanceButton->setObjectName(QStringLiteral("deleteInstanceButton"));
    auto *instanceRow = new QHBoxLayout;
    instanceRow->addWidget(m_instanceCombo, 1);
    instanceRow->addWidget(m_newInstanceButton);
    instanceRow->addWidget(m_deleteInstanceButton);
    form->addRow(QStringLiteral("Instancia:"), instanceRow);

    m_versionCombo = new QComboBox(central);
    m_versionCombo->setObjectName(QStringLiteral("versionCombo"));
    form->addRow(QStringLiteral("Versión:"), m_versionCombo);

    m_installVersionCombo = new QComboBox(central);
    m_installVersionCombo->setObjectName(QStringLiteral("installVersionCombo"));
    m_installButton = new QPushButton(QStringLiteral("Instalar"), central);
    m_installButton->setObjectName(QStringLiteral("installButton"));
    m_cancelInstallButton = new QPushButton(QStringLiteral("Cancelar"), central);
    m_cancelInstallButton->setObjectName(QStringLiteral("cancelInstallButton"));
    m_cancelInstallButton->setVisible(false);
    m_installProgress = new QProgressBar(central);
    m_installProgress->setObjectName(QStringLiteral("installProgressBar"));
    m_installProgress->setRange(0, 1000);
    m_installProgress->setValue(0);
    auto *installRow = new QHBoxLayout;
    installRow->addWidget(m_installVersionCombo, 1);
    installRow->addWidget(m_installButton);
    installRow->addWidget(m_cancelInstallButton);
    installRow->addWidget(m_installProgress, 1);
    form->addRow(QStringLiteral("Instalar versión:"), installRow);

    m_loaderCombo = new QComboBox(central);
    m_loaderCombo->setObjectName(QStringLiteral("loaderCombo"));
    m_loaderCombo->addItem(QStringLiteral("Ninguno"), static_cast<int>(LoaderKind::None));
    m_loaderCombo->addItem(QStringLiteral("Fabric"), static_cast<int>(LoaderKind::Fabric));
    m_loaderCombo->addItem(QStringLiteral("Quilt"), static_cast<int>(LoaderKind::Quilt));
    form->addRow(QStringLiteral("Loader:"), m_loaderCombo);

    m_nickEdit = new QLineEdit(QStringLiteral("Player"), central);
    m_nickEdit->setObjectName(QStringLiteral("nickEdit"));
    form->addRow(QStringLiteral("Nick offline:"), m_nickEdit);

    m_javaEdit = new QLineEdit(central);
    m_javaEdit->setObjectName(QStringLiteral("javaEdit"));
    m_browseJavaButton = new QPushButton(QStringLiteral("Examinar..."), central);
    m_browseJavaButton->setObjectName(QStringLiteral("browseJavaButton"));
    auto *javaRow = new QHBoxLayout;
    javaRow->addWidget(m_javaEdit, 1);
    javaRow->addWidget(m_browseJavaButton);
    form->addRow(QStringLiteral("Java:"), javaRow);

    mainLayout->addLayout(form);

    auto *buttonsRow = new QHBoxLayout;
    buttonsRow->addStretch(1);
    m_playButton = new QPushButton(QStringLiteral("Jugar"), central);
    m_playButton->setObjectName(QStringLiteral("playButton"));
    m_stopButton = new QPushButton(QStringLiteral("Detener"), central);
    m_stopButton->setObjectName(QStringLiteral("stopButton"));
    buttonsRow->addWidget(m_playButton);
    buttonsRow->addWidget(m_stopButton);
    mainLayout->addLayout(buttonsRow);

    m_statusLabel = new QLabel(QStringLiteral("Selecciona una carpeta de datos."), central);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    mainLayout->addWidget(m_statusLabel);

    m_log = new QPlainTextEdit(central);
    m_log->setObjectName(QStringLiteral("logView"));
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    mainLayout->addWidget(m_log, 1);

    setCentralWidget(central);

    m_process = new GameProcess(this);
    m_installer = new VersionInstaller(installOptions, this);

    connect(m_browseDataDirectoryButton, &QPushButton::clicked, this, &MainWindow::chooseDataDirectory);
    connect(m_browseJavaButton, &QPushButton::clicked, this, &MainWindow::chooseJavaExecutable);
    connect(m_newInstanceButton, &QPushButton::clicked, this, &MainWindow::createNewInstance);
    connect(m_deleteInstanceButton, &QPushButton::clicked, this, &MainWindow::deleteSelectedInstance);
    connect(m_playButton, &QPushButton::clicked, this, &MainWindow::startGame);
    connect(m_stopButton, &QPushButton::clicked, this, &MainWindow::stopGame);
    connect(m_installButton, &QPushButton::clicked, this, &MainWindow::installSelectedVersion);
    connect(m_cancelInstallButton, &QPushButton::clicked, this, &MainWindow::cancelInstallation);
    connect(m_dataDirectoryEdit, &QLineEdit::editingFinished, this, [this]() {
        refreshData();
        persistSettings();
    });
    connect(m_nickEdit, &QLineEdit::editingFinished, this, &MainWindow::persistSettings);
    connect(m_javaEdit, &QLineEdit::editingFinished, this, &MainWindow::persistSettings);
    connect(m_instanceCombo, &QComboBox::currentIndexChanged, this, &MainWindow::handleInstanceChanged);
    connect(m_versionCombo, &QComboBox::currentIndexChanged, this, &MainWindow::handleVersionChanged);
    connect(m_installVersionCombo, &QComboBox::currentIndexChanged, this, &MainWindow::persistSettings);

    connect(m_process, &GameProcess::started, this, [this]() {
        m_statusLabel->setText(QStringLiteral("Juego en ejecución."));
    });
    connect(m_process, &GameProcess::outputReceived, this, [this](const QString &text) {
        appendLog(text);
    });
    connect(m_process, &GameProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        if (exitStatus == QProcess::NormalExit) {
            appendLog(QStringLiteral("\nEl juego terminó (código %1).\n").arg(exitCode));
            m_statusLabel->setText(exitCode == 0
                                       ? QStringLiteral("Juego cerrado.")
                                       : QStringLiteral("El juego terminó con código %1.").arg(exitCode));
        } else {
            appendLog(QStringLiteral("\nEl juego terminó de forma anormal.\n"));
            m_statusLabel->setText(QStringLiteral("El juego terminó de forma anormal."));
        }
        updateControls();
    });
    connect(m_process, &GameProcess::failed, this, [this](const QString &message) {
        appendLog(QStringLiteral("\nNo se pudo iniciar el juego: %1\n").arg(message));
        m_statusLabel->setText(QStringLiteral("No se pudo iniciar el juego."));
        updateControls();
    });

    connect(m_installer, &VersionInstaller::manifestReady, this, &MainWindow::populateInstallVersions);
    connect(m_installer, &VersionInstaller::manifestFailed, this, [this](const QString &message) {
        m_statusLabel->setText(QStringLiteral("No se pudo obtener la lista de versiones: %1").arg(message));
        updateControls();
    });
    connect(m_installer, &VersionInstaller::progress, this, [this](qint64 completed, qint64 total) {
        if (!m_installing) {
            return;
        }
        if (total <= 0) {
            m_installProgress->setRange(0, 0);
            return;
        }
        m_installProgress->setRange(0, 1000);
        const qint64 value = qBound<qint64>(0, completed * 1000 / total, qint64(1000));
        m_installProgress->setValue(static_cast<int>(value));
    });
    connect(m_installer, &VersionInstaller::statusChanged, this, [this](const QString &status) {
        if (m_installing) {
            m_statusLabel->setText(status);
        }
    });
    connect(m_installer, &VersionInstaller::finished, this, [this](const QString &versionId) {
        m_installing = false;
        m_installProgress->setRange(0, 1000);
        m_installProgress->setValue(1000);
        appendLog(QStringLiteral("Versión %1 instalada.\n").arg(versionId));
        refreshData();
        if (!currentInstance()) {
            const int index = m_versionCombo->findText(versionId);
            if (index >= 0) {
                m_versionCombo->blockSignals(true);
                m_versionCombo->setCurrentIndex(index);
                m_versionCombo->blockSignals(false);
            }
        }
        updateControls();
    });
    connect(m_installer, &VersionInstaller::failed, this, [this](const QString &message) {
        m_installing = false;
        m_installProgress->setRange(0, 1000);
        m_installProgress->setValue(0);
        appendLog(QStringLiteral("Error al instalar: %1\n").arg(message));
        m_statusLabel->setText(QStringLiteral("Error al instalar (ver log)."));
        updateControls();
    });
    connect(m_installer, &VersionInstaller::cancelled, this, [this]() {
        m_installing = false;
        m_installProgress->setRange(0, 1000);
        m_installProgress->setValue(0);
        refreshData();
        appendLog(QStringLiteral("Instalación cancelada.\n"));
        m_statusLabel->setText(QStringLiteral("Instalación cancelada."));
        updateControls();
    });

    loadSettings();
    updateControls();
    m_installer->fetchManifest();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    persistSettings();
    QMainWindow::closeEvent(event);
}

void MainWindow::loadSettings()
{
    QString dataDirectory = m_settings->value(QStringLiteral("dataDirectory")).toString();
    if (dataDirectory.isEmpty()) {
        dataDirectory = m_settings->value(QStringLiteral("gameDirectory")).toString();
    }
    m_dataDirectoryEdit->setText(dataDirectory);
    m_nickEdit->setText(m_settings->value(QStringLiteral("nick"), QStringLiteral("Player")).toString());
    const QString savedJava = m_settings->value(QStringLiteral("javaExecutable")).toString();
    m_javaEdit->setText(savedJava);
    const QString savedInstance = m_settings->value(QStringLiteral("selectedInstance")).toString();

    refreshData(savedInstance);
    if (!savedJava.isEmpty()) {
        m_javaEdit->setText(savedJava);
    }
}

void MainWindow::persistSettings()
{
    m_settings->setValue(QStringLiteral("dataDirectory"), m_dataDirectoryEdit->text().trimmed());
    m_settings->setValue(QStringLiteral("nick"), m_nickEdit->text());
    m_settings->setValue(QStringLiteral("javaExecutable"), m_javaEdit->text().trimmed());
    m_settings->setValue(QStringLiteral("selectedInstance"), m_instanceCombo->currentData().toString());
    const QString installVersion = m_installVersionCombo->currentText();
    if (!installVersion.isEmpty()) {
        m_settings->setValue(QStringLiteral("installVersion"), installVersion);
    }
    m_settings->sync();
}

void MainWindow::chooseDataDirectory()
{
    const QString directory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Seleccionar carpeta de datos"), m_dataDirectoryEdit->text());
    if (directory.isEmpty()) {
        return;
    }
    m_dataDirectoryEdit->setText(directory);
    refreshData();
    persistSettings();
}

void MainWindow::chooseJavaExecutable()
{
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Seleccionar ejecutable de Java"), m_javaEdit->text());
    if (!file.isEmpty()) {
        m_javaEdit->setText(file);
        persistSettings();
    }
}

std::optional<Instance> MainWindow::currentInstance() const
{
    const QString id = m_instanceCombo->currentData().toString();
    for (const Instance &instance : m_instances) {
        if (instance.id == id) {
            return instance;
        }
    }
    return std::nullopt;
}

void MainWindow::refreshData(const QString &selectInstanceId)
{
    if (m_refreshing) {
        return;
    }
    m_refreshing = true;
    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    const QString previousInstanceId = selectInstanceId.isEmpty()
        ? m_instanceCombo->currentData().toString()
        : selectInstanceId;
    const QString previousVersion = m_versionCombo->currentText();

    m_instances = dataRoot.isEmpty() ? QList<Instance>{} : discoverInstances(dataRoot);

    m_instanceCombo->blockSignals(true);
    m_instanceCombo->clear();
    int selectedInstanceIndex = -1;
    for (qsizetype i = 0; i < m_instances.size(); ++i) {
        const Instance &instance = m_instances.at(i);
        m_instanceCombo->addItem(instance.name, instance.id);
        if (instance.id == previousInstanceId) {
            selectedInstanceIndex = static_cast<int>(i);
        }
    }
    if (selectedInstanceIndex < 0 && !m_instances.isEmpty()) {
        selectedInstanceIndex = 0;
    }
    if (selectedInstanceIndex >= 0) {
        m_instanceCombo->setCurrentIndex(selectedInstanceIndex);
    }
    m_instanceCombo->blockSignals(false);

    m_versionCombo->blockSignals(true);
    m_versionCombo->clear();
    if (!dataRoot.isEmpty()) {
        for (const InstalledVersion &version : discoverInstalledVersions(dataRoot)) {
            m_versionCombo->addItem(version.id, version.jsonPath);
        }
    }
    QString versionToSelect;
    if (const auto instance = currentInstance()) {
        versionToSelect = instance->versionId;
    } else {
        versionToSelect = previousVersion;
        if (versionToSelect.isEmpty() && m_versionCombo->count() > 0) {
            versionToSelect = m_versionCombo->itemText(0);
        }
    }
    const int versionIndex = m_versionCombo->findText(versionToSelect);
    if (versionIndex >= 0) {
        m_versionCombo->setCurrentIndex(versionIndex);
    }
    m_versionCombo->blockSignals(false);
    m_refreshing = false;

    if (dataRoot.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Selecciona una carpeta de datos."));
    } else if (m_instances.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("No hay instancias. Crea una con Nueva... para poder jugar."));
    } else {
        updateJavaForVersion();
    }
    updateControls();
}

void MainWindow::handleInstanceChanged()
{
    if (m_refreshing) {
        return;
    }
    const auto instance = currentInstance();
    if (!instance) {
        updateControls();
        return;
    }
    m_versionCombo->blockSignals(true);
    const int index = m_versionCombo->findText(instance->versionId);
    if (index >= 0) {
        m_versionCombo->setCurrentIndex(index);
    }
    m_versionCombo->blockSignals(false);
    updateJavaForVersion();
    updateControls();
    persistSettings();
}

void MainWindow::handleVersionChanged()
{
    if (m_refreshing) {
        return;
    }
    const auto instance = currentInstance();
    if (!instance) {
        return;
    }
    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    const QString newVersion = m_versionCombo->currentText();
    if (newVersion.isEmpty() || newVersion == instance->versionId) {
        updateJavaForVersion();
        return;
    }
    auto updated = updateInstanceVersion(dataRoot, instance->id, newVersion);
    if (!updated) {
        appendLog(updated.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudo cambiar la versión de la instancia."));
        m_versionCombo->blockSignals(true);
        const int index = m_versionCombo->findText(instance->versionId);
        if (index >= 0) {
            m_versionCombo->setCurrentIndex(index);
        }
        m_versionCombo->blockSignals(false);
        return;
    }
    for (Instance &entry : m_instances) {
        if (entry.id == updated.value().id) {
            entry = updated.value();
            break;
        }
    }
    updateJavaForVersion();
    persistSettings();
}

void MainWindow::createNewInstance()
{
    if (m_installing || m_process->isRunning()) {
        return;
    }
    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    if (dataRoot.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Elige una carpeta de datos antes de crear una instancia."));
        return;
    }
    const QList<InstalledVersion> versions = discoverInstalledVersions(dataRoot);
    if (versions.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Instala una versión antes de crear una instancia."));
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Nueva instancia"));
    auto *form = new QFormLayout(&dialog);
    auto *nameEdit = new QLineEdit(&dialog);
    nameEdit->setObjectName(QStringLiteral("instanceNameEdit"));
    nameEdit->setPlaceholderText(QStringLiteral("Mi instancia"));
    auto *versionCombo = new QComboBox(&dialog);
    versionCombo->setObjectName(QStringLiteral("instanceVersionCombo"));
    for (const InstalledVersion &version : versions) {
        versionCombo->addItem(version.id);
    }
    const int preferredVersion = versionCombo->findText(m_versionCombo->currentText());
    if (preferredVersion >= 0) {
        versionCombo->setCurrentIndex(preferredVersion);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(QStringLiteral("Nombre:"), nameEdit);
    form->addRow(QStringLiteral("Versión:"), versionCombo);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    auto created = createInstance(dataRoot, nameEdit->text(), versionCombo->currentText());
    if (!created) {
        appendLog(created.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudo crear la instancia (ver log)."));
        return;
    }
    refreshData(created.value().id);
    appendLog(QStringLiteral("Instancia %1 creada.\n").arg(created.value().name));
    persistSettings();
}

void MainWindow::deleteSelectedInstance()
{
    if (m_installing || m_process->isRunning()) {
        return;
    }
    const auto instance = currentInstance();
    if (!instance) {
        m_statusLabel->setText(QStringLiteral("Selecciona una instancia para eliminar."));
        return;
    }
    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    const auto answer = QMessageBox::question(
        this,
        QStringLiteral("Eliminar instancia"),
        QStringLiteral("¿Eliminar la instancia \"%1\"?\n\nSe borrarán su carpeta .minecraft y sus nativas. "
                       "Las versiones, librerías, assets y el store compartidos no se modificarán.")
            .arg(instance->name),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }
    auto removed = removeInstance(dataRoot, instance->id);
    if (!removed) {
        appendLog(removed.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudo eliminar la instancia (ver log)."));
        return;
    }
    appendLog(QStringLiteral("Instancia %1 eliminada.\n").arg(instance->name));
    refreshData();
    persistSettings();
}

void MainWindow::updateJavaForVersion()
{
    const auto instance = currentInstance();
    if (!instance) {
        return;
    }
    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    const QString jsonPath = QDir(dataRoot).filePath(
        QStringLiteral("versions/") + instance->versionId + QLatin1Char('/') + instance->versionId
        + QStringLiteral(".json"));

    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_statusLabel->setText(QStringLiteral("No se pudo leer %1").arg(jsonPath));
        return;
    }
    auto root = parseJsonObject(file.readAll());
    if (!root) {
        m_statusLabel->setText(root.error());
        return;
    }
    auto version = VersionInfo::fromJson(root.value());
    if (!version) {
        m_statusLabel->setText(version.error());
        return;
    }

    const int major = version.value().javaVersion.majorVersion;
    auto runtime = findJava(major);
    if (!runtime) {
        m_javaEdit->clear();
        m_statusLabel->setText(runtime.error());
        return;
    }

    m_javaEdit->setText(runtime.value().executablePath);
    m_statusLabel->setText(QStringLiteral("Versión %1 lista (requiere Java %2).").arg(version.value().id).arg(major));
}

void MainWindow::populateInstallVersions()
{
    const QString previous = m_installVersionCombo->currentText().isEmpty()
        ? m_settings->value(QStringLiteral("installVersion")).toString()
        : m_installVersionCombo->currentText();
    m_installVersionCombo->blockSignals(true);
    m_installVersionCombo->clear();
    // Supports minecraftArguments from 1.7.10 and the 1.13+ arguments format, including 26.x.
    static const QRegularExpression supportedRelease(QStringLiteral(
        "^(?:1\\.(?:7\\.10|(?:8|9|1[0-2])(?:\\.\\d+)?|(?:1[3-9]|[2-9][0-9])(?:\\.\\d+)*)"
        "|(?:2[6-9]|[3-9][0-9])(?:\\.\\d+)*)$"));
    for (const VersionEntry &entry : m_installer->manifest().versions) {
        if (entry.type == QStringLiteral("release") && supportedRelease.match(entry.id).hasMatch()) {
            m_installVersionCombo->addItem(entry.id);
        }
    }
    const int previousIndex = m_installVersionCombo->findText(previous);
    if (previousIndex >= 0) {
        m_installVersionCombo->setCurrentIndex(previousIndex);
    }
    m_installVersionCombo->blockSignals(false);
    if (m_installVersionCombo->count() == 0) {
        m_statusLabel->setText(QStringLiteral("No se encontraron versiones compatibles en el manifest."));
    }
    updateControls();
}

void MainWindow::installSelectedVersion()
{
    if (m_installing || m_process->isRunning()) {
        return;
    }

    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    if (dataRoot.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Elige una carpeta de datos antes de instalar."));
        return;
    }
    const QString versionId = m_installVersionCombo->currentText();
    if (versionId.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("No hay versiones disponibles en el manifest."));
        return;
    }
    const LoaderKind loader = static_cast<LoaderKind>(m_loaderCombo->currentData().toInt());

    m_installing = true;
    m_installProgress->setRange(0, 0);
    m_statusLabel->setText(QStringLiteral("Iniciando instalación..."));
    if (loader == LoaderKind::None) {
        appendLog(QStringLiteral("Instalando versión %1...\n").arg(versionId));
    } else {
        appendLog(QStringLiteral("Instalando versión %1 con %2...\n")
                      .arg(versionId, m_loaderCombo->currentText()));
    }
    updateControls();

    if (!m_installer->install(dataRoot, versionId, loader)) {
        m_installing = false;
        appendLog(m_installer->errorString() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudo iniciar la instalación."));
        updateControls();
    }
}

void MainWindow::cancelInstallation()
{
    if (!m_installing) {
        return;
    }
    m_statusLabel->setText(QStringLiteral("Cancelando instalación..."));
    m_installer->cancel();
}

void MainWindow::startGame()
{
    if (m_process->isRunning() || m_installing) {
        return;
    }

    const QString dataRoot = m_dataDirectoryEdit->text().trimmed();
    const auto instance = currentInstance();
    const QString username = m_nickEdit->text().trimmed();
    const QString javaExecutable = m_javaEdit->text().trimmed();

    if (dataRoot.isEmpty() || !instance) {
        m_statusLabel->setText(QStringLiteral("Elige una carpeta de datos y una instancia."));
        return;
    }
    if (username.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("El nick offline no puede estar vacío."));
        return;
    }
    if (javaExecutable.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Selecciona un ejecutable de Java."));
        return;
    }

    const QString versionId = instance->versionId;
    const QString jsonPath = QDir(dataRoot).filePath(
        QStringLiteral("versions/") + versionId + QLatin1Char('/') + versionId + QStringLiteral(".json"));
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_statusLabel->setText(QStringLiteral("No se pudo leer %1").arg(jsonPath));
        return;
    }
    auto root = parseJsonObject(file.readAll());
    if (!root) {
        appendLog(root.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("JSON de versión inválido."));
        return;
    }
    auto version = VersionInfo::fromJson(root.value());
    if (!version) {
        appendLog(version.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("JSON de versión inválido."));
        return;
    }

    const LaunchPaths paths = makeInstanceLaunchPaths(dataRoot, instance.value(), javaExecutable);
    auto libraries = resolveLibraries(version.value().libraries, Environment::current());
    if (!libraries) {
        appendLog(libraries.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudieron resolver las librerías."));
        return;
    }

    const QStringList missing = missingLaunchFiles(version.value(), libraries.value(), paths);
    if (!missing.isEmpty()) {
        appendLog(QStringLiteral("Faltan %1 archivo(s); primero: %2\n").arg(missing.size()).arg(missing.first()));
        m_statusLabel->setText(QStringLiteral("Faltan archivos necesarios (ver log)."));
        return;
    }

    if (!QDir().mkpath(paths.nativesDirectory)) {
        appendLog(QStringLiteral("No se pudo crear %1\n").arg(paths.nativesDirectory));
        m_statusLabel->setText(QStringLiteral("No se pudo crear el directorio de nativas."));
        return;
    }
    auto nativeExtraction = extractNativeLibraries(libraries.value(), paths);
    if (!nativeExtraction) {
        appendLog(nativeExtraction.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudieron extraer las nativas."));
        return;
    }

    const Account account = makeOfflineAccount(username);
    auto command = buildLaunchCommand(version.value(), Environment::current(), account, libraries.value(), paths);
    if (!command) {
        appendLog(command.error() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudo construir el comando de lanzamiento."));
        return;
    }

    m_log->clear();
    appendLog(QStringLiteral("Lanzando %1 como %2 en la instancia %3...\n")
                  .arg(versionId, username, instance->name));
    if (!m_process->start(command.value())) {
        appendLog(m_process->errorString() + QLatin1Char('\n'));
        m_statusLabel->setText(QStringLiteral("No se pudo iniciar el juego."));
        return;
    }
    updateControls();
    m_statusLabel->setText(QStringLiteral("Iniciando juego..."));
}

void MainWindow::stopGame()
{
    if (!m_process->isRunning()) {
        return;
    }
    m_stopButton->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("Deteniendo juego..."));
    m_process->stop();
}

void MainWindow::appendLog(const QString &text)
{
    m_log->moveCursor(QTextCursor::End);
    m_log->insertPlainText(text);
    m_log->ensureCursorVisible();
}

void MainWindow::updateControls()
{
    const bool running = m_process->isRunning();
    const bool busy = running || m_installing;
    const bool hasInstance = currentInstance().has_value();
    m_playButton->setEnabled(!busy && hasInstance);
    m_stopButton->setEnabled(running && !m_installing);
    m_dataDirectoryEdit->setEnabled(!busy);
    m_browseDataDirectoryButton->setEnabled(!busy);
    m_instanceCombo->setEnabled(!busy);
    m_newInstanceButton->setEnabled(!busy);
    m_deleteInstanceButton->setEnabled(!busy && hasInstance);
    m_versionCombo->setEnabled(!busy && hasInstance);
    m_nickEdit->setEnabled(!busy);
    m_javaEdit->setEnabled(!busy);
    m_browseJavaButton->setEnabled(!busy);
    const bool canInstall = !busy && m_installVersionCombo->count() > 0;
    m_installVersionCombo->setEnabled(canInstall);
    m_loaderCombo->setEnabled(canInstall);
    m_installButton->setEnabled(canInstall);
    m_cancelInstallButton->setVisible(m_installing);
    m_cancelInstallButton->setEnabled(m_installing);
}

} // namespace modtaker
