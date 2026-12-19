// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QTemporaryDir>

#include "fixture_utils.hpp"
#include "launch/installed_version.hpp"
#include "meta/library_resolver.hpp"
#include "meta/rule.hpp"
#include "meta/version_info.hpp"

using namespace modtaker;

namespace {

bool copyFixture(const QString &fixtureName, const QString &destination)
{
    QDir().mkpath(QFileInfo(destination).absolutePath());
    return QFile::copy(QStringLiteral(MODTAKER_FIXTURES_DIR "/mojang/") + fixtureName, destination);
}

void touchFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("Cannot create %s", qPrintable(path));
    }
}

} // namespace

class InstalledVersionsTest : public QObject
{
    Q_OBJECT

private slots:
    void discoversVersionsFromGameRoot();
    void buildsLocalLaunchPaths();
    void detectsMissingLaunchFiles();
};

void InstalledVersionsTest::discoversVersionsFromGameRoot()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    QVERIFY(copyFixture(QStringLiteral("1.21.11.json"),
                        root.filePath(QStringLiteral("versions/1.21.11/1.21.11.json"))));
    QVERIFY(copyFixture(QStringLiteral("1.20.1.json"),
                        root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"))));
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("versions/sin-json"))));
    touchFile(root.filePath(QStringLiteral("versions/1.20.1/otro.json")));

    const QList<InstalledVersion> versions = discoverInstalledVersions(temp.path());
    QCOMPARE(versions.size(), 2);
    QCOMPARE(versions.at(0).id, QStringLiteral("1.20.1"));
    QCOMPARE(versions.at(0).jsonPath,
             root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json")));
    QCOMPARE(versions.at(1).id, QStringLiteral("1.21.11"));

    QVERIFY(discoverInstalledVersions(root.filePath(QStringLiteral("missing"))).isEmpty());
}

void InstalledVersionsTest::buildsLocalLaunchPaths()
{
    const QString root = QStringLiteral("/games/minecraft");
    const LaunchPaths paths = makeLocalLaunchPaths(root, QStringLiteral("1.20.1"), QStringLiteral("/jdk/bin/java"));

    QCOMPARE(paths.javaExecutable, QStringLiteral("/jdk/bin/java"));
    QCOMPARE(paths.gameDirectory, root);
    QCOMPARE(paths.assetsDirectory, QStringLiteral("/games/minecraft/assets"));
    QCOMPARE(paths.librariesDirectory, QStringLiteral("/games/minecraft/libraries"));
    QCOMPARE(paths.nativesDirectory, QStringLiteral("/games/minecraft/natives/1.20.1"));
    QCOMPARE(paths.versionJar, QStringLiteral("/games/minecraft/versions/1.20.1/1.20.1.jar"));
}

void InstalledVersionsTest::detectsMissingLaunchFiles()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    const QString versionPath = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    QVERIFY(copyFixture(QStringLiteral("1.20.1.json"), versionPath));

    auto fixture = testutil::loadFixture(QStringLiteral("mojang/1.20.1.json"));
    QVERIFY2(fixture.isOk(), qPrintable(fixture.error()));
    auto version = VersionInfo::fromJson(fixture.value());
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    Environment environment;
    environment.osName = QStringLiteral("linux");
    environment.osVersion = QStringLiteral("6.0");
    environment.arch = QStringLiteral("x86_64");
    auto libraries = resolveLibraries(version.value().libraries, environment);
    QVERIFY2(libraries.isOk(), qPrintable(libraries.error()));

    const QString fakeJava = root.filePath(QStringLiteral("fake-java"));
    touchFile(fakeJava);
    QVERIFY(QFile::setPermissions(fakeJava, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    const LaunchPaths paths = makeLocalLaunchPaths(temp.path(), QStringLiteral("1.20.1"), fakeJava);
    QStringList missing = missingLaunchFiles(version.value(), libraries.value(), paths);
    QVERIFY(!missing.isEmpty());
    QVERIFY(!missing.contains(fakeJava));
    QVERIFY2(missing.contains(root.filePath(QStringLiteral("assets/indexes/5.json"))), qPrintable(missing.join(QLatin1Char('\n'))));
    QVERIFY(missing.contains(paths.versionJar));
    QVERIFY(missing.contains(root.filePath(QStringLiteral("libraries/org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1.jar"))));

    touchFile(paths.versionJar);
    touchFile(root.filePath(QStringLiteral("assets/indexes/5.json")));
    for (const ResolvedArtifact &artifact : libraries.value().classpath) {
        touchFile(QDir(paths.librariesDirectory).filePath(artifact.relativePath));
    }
    for (const ResolvedArtifact &artifact : libraries.value().nativeJars) {
        touchFile(QDir(paths.librariesDirectory).filePath(artifact.relativePath));
    }

    missing = missingLaunchFiles(version.value(), libraries.value(), paths);
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char('\n'))));

    const LaunchPaths missingJava = makeLocalLaunchPaths(temp.path(), QStringLiteral("1.20.1"), root.filePath(QStringLiteral("no-java")));
    QCOMPARE(missingLaunchFiles(version.value(), libraries.value(), missingJava).size(), 1);
}

QTEST_GUILESS_MAIN(InstalledVersionsTest)

#include "tst_installed_versions.moc"
