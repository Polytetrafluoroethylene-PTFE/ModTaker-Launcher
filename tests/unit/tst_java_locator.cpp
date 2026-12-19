// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "java/java_locator.hpp"

using namespace modtaker;

namespace {

QString javaName()
{
#ifdef Q_OS_WIN
    return QStringLiteral("java.exe");
#else
    return QStringLiteral("java");
#endif
}

bool writeFakeRuntime(const QString &home,
                      const QString &releaseContents,
                      bool withBinary = true,
                      bool withRelease = true)
{
    QDir directory(home);
    if (!directory.mkpath(QStringLiteral("bin"))) {
        return false;
    }
    if (withBinary) {
        QFile binary(directory.filePath(QStringLiteral("bin/") + javaName()));
        if (!binary.open(QIODevice::WriteOnly)) {
            return false;
        }
    }
    if (withRelease) {
        QFile release(directory.filePath(QStringLiteral("release")));
        if (!release.open(QIODevice::WriteOnly)) {
            return false;
        }
        release.write(releaseContents.toUtf8());
    }
    return true;
}

QString releaseFor(const QString &version)
{
    return QStringLiteral("JAVA_VERSION=\"%1\"\nIMPLEMENTOR=\"Test\"\n").arg(version);
}

} // namespace

class JavaLocatorTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesMajorVersion();
    void readsRuntimeFromHome();
    void rejectsIncompleteRuntime();
    void locatePrefersExactMatch();
    void locateFallsBackToNewerVersion();
    void locateFailsWithHelpfulMessage();
};

void JavaLocatorTest::parsesMajorVersion()
{
    QCOMPARE(parseJavaMajorVersion(QStringLiteral("17.0.9")).value(), 17);
    QCOMPARE(parseJavaMajorVersion(QStringLiteral("21")).value(), 21);
    QCOMPARE(parseJavaMajorVersion(QStringLiteral("25.0.1")).value(), 25);
    QCOMPARE(parseJavaMajorVersion(QStringLiteral("1.8.0_392")).value(), 8);
    QCOMPARE(parseJavaMajorVersion(QStringLiteral("17-ea")).value(), 17);

    QVERIFY(!parseJavaMajorVersion(QStringLiteral("")).isOk());
    QVERIFY(!parseJavaMajorVersion(QStringLiteral("1")).isOk());
    QVERIFY(!parseJavaMajorVersion(QStringLiteral("abc")).isOk());
    QVERIFY(!parseJavaMajorVersion(QStringLiteral("0.1")).isOk());
}

void JavaLocatorTest::readsRuntimeFromHome()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString home = QDir(temp.path()).filePath(QStringLiteral("jdk-21"));
    QVERIFY(writeFakeRuntime(home, releaseFor(QStringLiteral("21.0.4"))));

    const auto runtime = readJavaRuntime(home);
    QVERIFY2(runtime.isOk(), qPrintable(runtime.error()));
    QCOMPARE(runtime.value().majorVersion, 21);
    QCOMPARE(runtime.value().homePath, QDir(home).absolutePath());
    QVERIFY(runtime.value().executablePath.endsWith(QStringLiteral("bin/") + javaName()));
}

void JavaLocatorTest::rejectsIncompleteRuntime()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    const QString noRelease = root.filePath(QStringLiteral("no-release"));
    QVERIFY(writeFakeRuntime(noRelease, QString(), true, false));
    QVERIFY(!readJavaRuntime(noRelease).isOk());

    const QString noBinary = root.filePath(QStringLiteral("no-binary"));
    QVERIFY(writeFakeRuntime(noBinary, releaseFor(QStringLiteral("21.0.4")), false));
    QVERIFY(!readJavaRuntime(noBinary).isOk());

    const QString badVersion = root.filePath(QStringLiteral("bad-version"));
    QVERIFY(writeFakeRuntime(badVersion, releaseFor(QStringLiteral("not-a-version"))));
    QVERIFY(!readJavaRuntime(badVersion).isOk());
}

void JavaLocatorTest::locatePrefersExactMatch()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    const QString jdk17 = root.filePath(QStringLiteral("jdk-17"));
    const QString jdk21 = root.filePath(QStringLiteral("jdk-21"));
    QVERIFY(writeFakeRuntime(jdk17, releaseFor(QStringLiteral("17.0.10"))));
    QVERIFY(writeFakeRuntime(jdk21, releaseFor(QStringLiteral("21.0.4"))));

    const auto runtime = locateJava(17, {jdk21, jdk17});
    QVERIFY2(runtime.isOk(), qPrintable(runtime.error()));
    QCOMPARE(runtime.value().majorVersion, 17);
    QCOMPARE(runtime.value().homePath, QDir(jdk17).absolutePath());
}

void JavaLocatorTest::locateFallsBackToNewerVersion()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    const QString broken = root.filePath(QStringLiteral("broken"));
    const QString jdk21 = root.filePath(QStringLiteral("jdk-21"));
    const QString jdk25 = root.filePath(QStringLiteral("jdk-25"));
    QVERIFY(writeFakeRuntime(broken, QString(), true, false));
    QVERIFY(writeFakeRuntime(jdk21, releaseFor(QStringLiteral("21.0.4"))));
    QVERIFY(writeFakeRuntime(jdk25, releaseFor(QStringLiteral("25.0.1"))));

    const auto runtime = locateJava(22, {broken, jdk21, jdk25});
    QVERIFY2(runtime.isOk(), qPrintable(runtime.error()));
    QCOMPARE(runtime.value().majorVersion, 25);
    QCOMPARE(runtime.value().homePath, QDir(jdk25).absolutePath());
}

void JavaLocatorTest::locateFailsWithHelpfulMessage()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    const QString jdk17 = root.filePath(QStringLiteral("jdk-17"));
    const QString jdk21 = root.filePath(QStringLiteral("jdk-21"));
    QVERIFY(writeFakeRuntime(jdk17, releaseFor(QStringLiteral("17.0.10"))));
    QVERIFY(writeFakeRuntime(jdk21, releaseFor(QStringLiteral("21.0.4"))));

    const auto runtime = locateJava(25, {jdk17, jdk21});
    QVERIFY(!runtime.isOk());
    QVERIFY(runtime.error().contains(QStringLiteral("25")));
    QVERIFY(runtime.error().contains(QStringLiteral("17")));
    QVERIFY(runtime.error().contains(QStringLiteral("21")));

    QVERIFY(!locateJava(0, {jdk17}).isOk());
}

QTEST_GUILESS_MAIN(JavaLocatorTest)

#include "tst_java_locator.moc"
