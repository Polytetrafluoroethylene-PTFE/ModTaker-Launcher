// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "launch/command_builder.hpp"

#include <QObject>
#include <QProcess>
#include <QString>

namespace modtaker {

class GameProcess : public QObject
{
    Q_OBJECT

public:
    explicit GameProcess(QObject *parent = nullptr, int killTimeoutMs = 2000);
    ~GameProcess() override;

    bool start(const LaunchCommand &command);
    void stop();
    bool isRunning() const;
    QString output() const { return m_output; }
    QString errorString() const { return m_errorString; }

signals:
    void started();
    void outputReceived(const QString &text);
    void finished(int exitCode, QProcess::ExitStatus exitStatus);
    void failed(const QString &message);

private:
    void handleReadyRead();
    void handleStarted();
    void handleFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleError(QProcess::ProcessError error);

    QProcess m_process;
    QString m_output;
    QString m_errorString;
    quint64 m_generation = 0;
    int m_killTimeoutMs = 2000;
};

} // namespace modtaker
