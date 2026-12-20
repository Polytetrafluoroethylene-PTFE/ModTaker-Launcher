// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "game_process.hpp"

#include <QTimer>

namespace modtaker {

namespace {

constexpr qsizetype kMaxOutputCharacters = 256 * 1024;

} // namespace

GameProcess::GameProcess(QObject *parent, int killTimeoutMs)
    : QObject(parent)
    , m_killTimeoutMs(killTimeoutMs)
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);

    connect(&m_process, &QProcess::readyReadStandardOutput, this, &GameProcess::handleReadyRead);
    connect(&m_process, &QProcess::started, this, &GameProcess::handleStarted);
    connect(&m_process, &QProcess::finished, this, &GameProcess::handleFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &GameProcess::handleError);
}

GameProcess::~GameProcess()
{
    if (m_process.state() == QProcess::NotRunning) {
        return;
    }

    m_process.disconnect(this);
    m_process.terminate();
    if (!m_process.waitForFinished(2000)) {
        m_process.kill();
        m_process.waitForFinished(2000);
    }
}

bool GameProcess::start(const LaunchCommand &command)
{
    if (m_process.state() != QProcess::NotRunning) {
        m_errorString = QStringLiteral("A process is already running");
        return false;
    }
    if (command.program.isEmpty()) {
        m_errorString = QStringLiteral("Program path is empty");
        return false;
    }

    m_output.clear();
    m_errorString.clear();
    ++m_generation;

    m_process.setProgram(command.program);
    m_process.setArguments(command.arguments);
    m_process.setWorkingDirectory(command.workingDirectory);
    m_process.start();
    return true;
}

void GameProcess::stop()
{
    if (m_process.state() == QProcess::NotRunning) {
        return;
    }

    const quint64 generation = m_generation;
    m_process.terminate();
    QTimer::singleShot(m_killTimeoutMs, this, [this, generation]() {
        if (m_generation == generation && m_process.state() != QProcess::NotRunning) {
            m_process.kill();
        }
    });
}

bool GameProcess::isRunning() const
{
    return m_process.state() != QProcess::NotRunning;
}

void GameProcess::handleReadyRead()
{
    const QByteArray chunk = m_process.readAllStandardOutput();
    if (chunk.isEmpty()) {
        return;
    }

    const QString text = QString::fromUtf8(chunk);
    m_output += text;
    if (m_output.size() > kMaxOutputCharacters) {
        m_output.remove(0, m_output.size() - kMaxOutputCharacters);
    }
    emit outputReceived(text);
}

void GameProcess::handleStarted()
{
    emit started();
}

void GameProcess::handleFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    handleReadyRead();
    emit finished(exitCode, exitStatus);
}

void GameProcess::handleError(QProcess::ProcessError error)
{
    if (error != QProcess::FailedToStart) {
        return;
    }

    m_errorString = m_process.errorString();
    emit failed(m_errorString);
}

} // namespace modtaker
