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
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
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
    resize(900, 620);

    auto *central = new QWidget(this);
    auto *mainLayout = new QVBoxLayout(central);
    auto *form = new QFormLayout;

    m_gameDirectoryEdit = new QLineEdit(central);
    m_gameDirectoryEdit->setObjectName(QStringLiteral("gameDirEdit"));
    m_browseGameDirectoryButton = new QPushButton(QStringLiteral("Examinar..."), central);
    m_browseGameDirectoryButton->setObjectName(QStringLiteral("browseGameDirButton"));
    auto *gameDirectoryRow = new QHBoxLayout;
    gameDirectoryRow->addWidget(m_gameDirectoryEdit, 1);
    gameDirectoryRow->addWidget(m_browseGameDirectoryButton);
    form->addRow(QStringLiteral("Carpeta de juego:"), gameDirectoryRow);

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

    m_statusLabel = new QLabel(QStringLiteral("Selecciona una carpeta de juego con versions/."), central);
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

    connect(m_browseGameDirectoryButton, &QPushButton::clicked, this, &MainWindow::chooseGameDirectory);
    connect(m_browseJavaButton, &QPushButton::clicked, this, &MainWindow::chooseJavaExecutable);
    connect(m_playButton, &QPushButton::clicked, this, &MainWindow::startGame);
    connect(m_stopButton, &QPushButton::clicked, this, &MainWindow::stopGame);
    connect(m_installButton, &QPushButton::clicked, this, &MainWindow::installSelectedVersion);
    connect(m_cancelInstallButton, &QPushButton::clicked, this, &MainWindow::cancelInstallation);
    connect(m_gameDirectoryEdit, &QLineEdit::editingFinished, this, [this]() {
        refreshVersions();
        persistSettings();
    });
    connect(m_nickEdit, &QLineEdit::editingFinished, this, &MainWindow::persistSettings);
    connect(m_javaEdit, &QLineEdit::editingFinished, this, &MainWindow::persistSettings);
    connect(m_versionCombo, &QComboBox::currentIndexChanged, this, [this]() {
        updateJavaForVersion();
        persistSettings();
    });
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
        refreshVersions();
        const int index = m_versionCombo->findText(versionId);
        if (index >= 0) {
            m_versionCombo->setCurrentIndex(index);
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
        refreshVersions();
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
    m_gameDirectoryEdit->setText(m_settings->value(QStringLiteral("gameDirectory")).toString());
    m_nickEdit->setText(m_settings->value(QStringLiteral("nick"), QStringLiteral("Player")).toString());
    const QString savedJava = m_settings->value(QStringLiteral("javaExecutable")).toString();
    m_javaEdit->setText(savedJava);
    const QString savedVersion = m_settings->value(QStringLiteral("selectedVersion")).toString();

    refreshVersions();
    const int versionIndex = m_versionCombo->findText(savedVersion);
    if (versionIndex >= 0 && versionIndex != m_versionCombo->currentIndex()) {
        m_versionCombo->blockSignals(true);
        m_versionCombo->setCurrentIndex(versionIndex);
        m_versionCombo->blockSignals(false);
        updateJavaForVersion();
    }
    if (!savedJava.isEmpty()) {
        m_javaEdit->setText(savedJava);
    }
}

void MainWindow::persistSettings()
{
    m_settings->setValue(QStringLiteral("gameDirectory"), m_gameDirectoryEdit->text().trimmed());
    m_settings->setValue(QStringLiteral("nick"), m_nickEdit->text());
    m_settings->setValue(QStringLiteral("javaExecutable"), m_javaEdit->text().trimmed());
    m_settings->setValue(QStringLiteral("selectedVersion"), m_versionCombo->currentText());
    const QString installVersion = m_installVersionCombo->currentText();
    if (!installVersion.isEmpty()) {
        m_settings->setValue(QStringLiteral("installVersion"), installVersion);
    }
    m_settings->sync();
}

void MainWindow::chooseGameDirectory()
{
    const QString directory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Seleccionar carpeta de juego"), m_gameDirectoryEdit->text());
    if (directory.isEmpty()) {
        return;
    }
    m_gameDirectoryEdit->setText(directory);
    refreshVersions();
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

void MainWindow::refreshVersions()
{
    const QString gameRoot = m_gameDirectoryEdit->text().trimmed();
    const QString previous = m_versionCombo->currentText();

    m_versionCombo->blockSignals(true);
    m_versionCombo->clear();
    if (!gameRoot.isEmpty()) {
        for (const InstalledVersion &version : discoverInstalledVersions(gameRoot)) {
            m_versionCombo->addItem(version.id, version.jsonPath);
        }
        const int previousIndex = m_versionCombo->findText(previous);
        if (previousIndex >= 0) {
            m_versionCombo->setCurrentIndex(previousIndex);
        }
    }
    m_versionCombo->blockSignals(false);

    if (m_versionCombo->count() == 0) {
        m_statusLabel->setText(gameRoot.isEmpty()
                                   ? QStringLiteral("Selecciona una carpeta de juego con versions/.")
                                   : QStringLiteral("No se encontraron versiones en versions/."));
        return;
    }
    updateJavaForVersion();
}

void MainWindow::updateJavaForVersion()
{
    const QString jsonPath = m_versionCombo->currentData().toString();
    if (jsonPath.isEmpty()) {
        return;
    }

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

    const QString gameRoot = m_gameDirectoryEdit->text().trimmed();
    if (gameRoot.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Elige una carpeta de juego antes de instalar."));
        return;
    }
    const QString versionId = m_installVersionCombo->currentText();
    if (versionId.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("No hay versiones disponibles en el manifest."));
        return;
    }

    m_installing = true;
    m_installProgress->setRange(0, 0);
    m_statusLabel->setText(QStringLiteral("Iniciando instalación..."));
    appendLog(QStringLiteral("Instalando versión %1...\n").arg(versionId));
    updateControls();

    if (!m_installer->install(gameRoot, versionId)) {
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

    const QString gameRoot = m_gameDirectoryEdit->text().trimmed();
    const QString versionId = m_versionCombo->currentText();
    const QString jsonPath = m_versionCombo->currentData().toString();
    const QString username = m_nickEdit->text().trimmed();
    const QString javaExecutable = m_javaEdit->text().trimmed();

    if (gameRoot.isEmpty() || jsonPath.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Elige una carpeta de juego y una versión."));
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

    const LaunchPaths paths = makeLocalLaunchPaths(gameRoot, versionId, javaExecutable);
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
    appendLog(QStringLiteral("Lanzando %1 como %2...\n").arg(versionId, username));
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
    m_playButton->setEnabled(!busy);
    m_stopButton->setEnabled(running && !m_installing);
    m_gameDirectoryEdit->setEnabled(!busy);
    m_browseGameDirectoryButton->setEnabled(!busy);
    m_versionCombo->setEnabled(!busy);
    m_nickEdit->setEnabled(!busy);
    m_javaEdit->setEnabled(!busy);
    m_browseJavaButton->setEnabled(!busy);
    const bool canInstall = !busy && m_installVersionCombo->count() > 0;
    m_installVersionCombo->setEnabled(canInstall);
    m_installButton->setEnabled(canInstall);
    m_cancelInstallButton->setVisible(m_installing);
    m_cancelInstallButton->setEnabled(m_installing);
}

} // namespace modtaker
