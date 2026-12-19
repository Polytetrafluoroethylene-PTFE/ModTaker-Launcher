// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "install/version_installer.hpp"

#include <QMainWindow>

class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSettings;

namespace modtaker {

class GameProcess;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr,
                        const InstallOptions &installOptions = InstallOptions{},
                        const QString &settingsPath = QString());

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void loadSettings();
    void persistSettings();
    void chooseGameDirectory();
    void chooseJavaExecutable();
    void refreshVersions();
    void updateJavaForVersion();
    void populateInstallVersions();
    void installSelectedVersion();
    void cancelInstallation();
    void startGame();
    void stopGame();
    void appendLog(const QString &text);
    void updateControls();

    QLineEdit *m_gameDirectoryEdit = nullptr;
    QComboBox *m_versionCombo = nullptr;
    QLineEdit *m_nickEdit = nullptr;
    QLineEdit *m_javaEdit = nullptr;
    QComboBox *m_installVersionCombo = nullptr;
    QProgressBar *m_installProgress = nullptr;
    QPushButton *m_browseGameDirectoryButton = nullptr;
    QPushButton *m_browseJavaButton = nullptr;
    QPushButton *m_playButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_installButton = nullptr;
    QPushButton *m_cancelInstallButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPlainTextEdit *m_log = nullptr;
    GameProcess *m_process = nullptr;
    VersionInstaller *m_installer = nullptr;
    QSettings *m_settings = nullptr;
    bool m_installing = false;
};

} // namespace modtaker
