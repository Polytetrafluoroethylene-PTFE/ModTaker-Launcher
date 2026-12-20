// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QTemporaryDir>

#include "java/java_locator.hpp"
#include "launch/command_builder.hpp"
#include "launch/game_process.hpp"

using namespace modtaker;

namespace {

QString probeSourcePath()
{
    return QStringLiteral(MODTAKER_FIXTURES_DIR "/java/Probe.java");
}

struct ProcessOutcome {
    bool started = false;
    bool failed = false;
    QString failureMessage;
    bool finished = false;
    int exitCode = -1;
    QProcess::ExitStatus exitStatus = QProcess::CrashExit;
    QStringList chunks;
};

void observe(GameProcess &process, ProcessOutcome &outcome)
{
    QObject::connect(&process, &GameProcess::started, [&outcome]() { outcome.started = true; });
    QObject::connect(&process, &GameProcess::failed, [&outcome](const QString &message) {
        outcome.failed = true;
        outcome.failureMessage = message;
    });
    QObject::connect(&process, &GameProcess::finished, [&outcome](int exitCode, QProcess::ExitStatus exitStatus) {
        outcome.finished = true;
        outcome.exitCode = exitCode;
        outcome.exitStatus = exitStatus;
    });
    QObject::connect(&process, &GameProcess::outputReceived,
                     [&outcome](const QString &text) { outcome.chunks.append(text); });
}

} // namespace

class GameProcessTest : public QObject
{
    Q_OBJECT

private slots:
    void rejectsEmptyCommand();
    void runsRealJavaProgram();
    void reportsNonZeroExit();
    void reportsFailedStart();
    void stopTerminatesRunningProcess();
    void stopDoesNotKillNextProcess();
};

void GameProcessTest::rejectsEmptyCommand()
{
    GameProcess process;
    QVERIFY(!process.start(LaunchCommand{}));
    QVERIFY(!process.errorString().isEmpty());
    QVERIFY(!process.isRunning());
}

void GameProcessTest::runsRealJavaProgram()
{
    const auto java = findJava(17);
    if (!java) {
        QSKIP("No usable system Java runtime found");
    }

    QTemporaryDir workingDir;
    QVERIFY(workingDir.isValid());

    LaunchCommand command;
    command.program = java.value().executablePath;
    command.arguments = {probeSourcePath(),
                         QStringLiteral("hello world"),
                         QStringLiteral("$HOME"),
                         QStringLiteral(";echo pwned")};
    command.workingDirectory = workingDir.path();

    GameProcess process;
    ProcessOutcome outcome;
    observe(process, outcome);

    QVERIFY2(process.start(command), qPrintable(process.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.finished || outcome.failed, 20000);

    QVERIFY2(!outcome.failed, qPrintable(outcome.failureMessage));
    QVERIFY(outcome.started);
    QCOMPARE(outcome.exitCode, 0);
    QCOMPARE(outcome.exitStatus, QProcess::NormalExit);
    QVERIFY(!outcome.chunks.isEmpty());
    QVERIFY(!process.isRunning());

    const QString output = process.output();
    const QString expectedCwd = QFileInfo(workingDir.path()).canonicalFilePath();
    QVERIFY2(output.contains(QStringLiteral("cwd=%1").arg(expectedCwd)), qPrintable(output));
    QVERIFY2(output.contains(QStringLiteral("args=hello world|$HOME|;echo pwned")), qPrintable(output));
    QVERIFY2(output.contains(QStringLiteral("stderr-line")), qPrintable(output));
}

void GameProcessTest::reportsNonZeroExit()
{
    const auto java = findJava(17);
    if (!java) {
        QSKIP("No usable system Java runtime found");
    }

    QTemporaryDir workingDir;
    QVERIFY(workingDir.isValid());

    LaunchCommand command;
    command.program = java.value().executablePath;
    command.arguments = {probeSourcePath(), QStringLiteral("exit7")};
    command.workingDirectory = workingDir.path();

    GameProcess process;
    ProcessOutcome outcome;
    observe(process, outcome);

    QVERIFY2(process.start(command), qPrintable(process.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.finished || outcome.failed, 20000);

    QVERIFY2(!outcome.failed, qPrintable(outcome.failureMessage));
    QCOMPARE(outcome.exitCode, 7);
    QCOMPARE(outcome.exitStatus, QProcess::NormalExit);
    QVERIFY2(process.output().contains(QStringLiteral("args=exit7")), qPrintable(process.output()));
}

void GameProcessTest::reportsFailedStart()
{
    LaunchCommand command;
    command.program = QStringLiteral("/nonexistent/modtaker/java");
    command.workingDirectory = QDir::tempPath();

    GameProcess process;
    ProcessOutcome outcome;
    observe(process, outcome);

    QVERIFY2(process.start(command), qPrintable(process.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.finished || outcome.failed, 5000);

    QVERIFY(outcome.failed);
    QVERIFY(!outcome.failureMessage.isEmpty());
    QVERIFY(!outcome.finished);
    QVERIFY(!process.isRunning());
    QVERIFY(!process.errorString().isEmpty());
}

void GameProcessTest::stopTerminatesRunningProcess()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const QString scriptPath = QDir(temp.path()).filePath(QStringLiteral("sleep-forever.sh"));
    QFile script(scriptPath);
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write(R"SH(#!/bin/sh
trap '' TERM
while true; do sleep 0.2; done
)SH");
    script.close();
    QVERIFY(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    LaunchCommand command;
    command.program = scriptPath;
    command.workingDirectory = temp.path();

    GameProcess process;
    ProcessOutcome outcome;
    observe(process, outcome);

    QVERIFY2(process.start(command), qPrintable(process.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.started, 5000);
    QVERIFY(process.isRunning());

    process.stop();
    QTRY_VERIFY_WITH_TIMEOUT(outcome.finished || outcome.failed, 6000);
    QVERIFY(outcome.finished);
    QVERIFY(!process.isRunning());
}

void GameProcessTest::stopDoesNotKillNextProcess()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const QString scriptPath = QDir(temp.path()).filePath(QStringLiteral("sleep-30.sh"));
    QFile script(scriptPath);
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\nexec sleep 30\n");
    script.close();
    QVERIFY(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    LaunchCommand command;
    command.program = scriptPath;
    command.workingDirectory = temp.path();

    GameProcess process(nullptr, 50);
    ProcessOutcome outcome;
    observe(process, outcome);

    QVERIFY2(process.start(command), qPrintable(process.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.started, 5000);
    process.stop();
    QTRY_VERIFY_WITH_TIMEOUT(outcome.finished, 5000);

    QVERIFY2(process.start(command), qPrintable(process.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(process.isRunning(), 5000);

    // The pending kill from the previous stop() fires after 50 ms.
    QTest::qWait(150);
    QVERIFY2(process.isRunning(), "the stop timer killed the newly started process");

    process.stop();
    QTRY_VERIFY_WITH_TIMEOUT(!process.isRunning(), 6000);
}

QTEST_GUILESS_MAIN(GameProcessTest)

#include "tst_game_process.moc"
