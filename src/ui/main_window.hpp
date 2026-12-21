// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "install/version_installer.hpp"
#include "instances/instances.hpp"

#include <QList>
#include <QMainWindow>

#include <optional>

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
    void chooseDataDirectory();
    void chooseJavaExecutable();
    void refreshData(const QString &selectInstanceId = QString());
    void handleInstanceChanged();
    void handleVersionChanged();
    void createNewInstance();
    void deleteSelectedInstance();
    void updateJavaForVersion();
    void populateInstallVersions();
    void installSelectedVersion();
    void cancelInstallation();
    void startGame();
    void stopGame();
    void appendLog(const QString &text);
    void updateControls();
    std::optional<Instance> currentInstance() const;

    QLineEdit *m_dataDirectoryEdit = nullptr;
    QComboBox *m_instanceCombo = nullptr;
    QPushButton *m_newInstanceButton = nullptr;
    QPushButton *m_deleteInstanceButton = nullptr;
    QComboBox *m_versionCombo = nullptr;
    QLineEdit *m_nickEdit = nullptr;
    QLineEdit *m_javaEdit = nullptr;
    QComboBox *m_installVersionCombo = nullptr;
    QComboBox *m_loaderCombo = nullptr;
    QProgressBar *m_installProgress = nullptr;
    QPushButton *m_browseDataDirectoryButton = nullptr;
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
    QList<Instance> m_instances;
    bool m_installing = false;
    bool m_refreshing = false;
};

} // namespace modtaker
