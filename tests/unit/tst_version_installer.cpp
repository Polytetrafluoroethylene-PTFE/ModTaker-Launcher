// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "accounts/account.hpp"
#include "common/json.hpp"
#include "http_test_server.hpp"
#include "install/version_installer.hpp"
#include "install_test_fixture.hpp"
#include "launch/command_builder.hpp"
#include "meta/library_resolver.hpp"

using namespace modtaker;

namespace {

QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

void writeAll(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning("Cannot write %s", qPrintable(path));
        return;
    }
    file.write(data);
}

InstallOptions optionsFor(const FakeInstallFixture &fixture)
{
    InstallOptions options;
    options.manifestUrl = fixture.manifestUrl;
    options.resourcesBaseUrl = fixture.resourcesBaseUrl;
    return options;
}

InstallOptions optionsForLoader(const FakeInstallFixture &fixture, const FakeLoaderFixture &loader)
{
    InstallOptions options = optionsFor(fixture);
    if (loader.quilt) {
        options.quiltMetaBaseUrl = loader.metaBaseUrl;
    } else {
        options.fabricMetaBaseUrl = loader.metaBaseUrl;
    }
    return options;
}

QString assetPath(const QDir &root, const QString &hash)
{
    return root.filePath(QStringLiteral("assets/objects/") + hash.left(2) + QLatin1Char('/') + hash);
}

QString storeObjectPath(const QDir &root, const QString &sha1)
{
    return root.filePath(QStringLiteral("store/") + sha1.left(2) + QLatin1Char('/') + sha1);
}

void verifyStoredLink(const QDir &root, const QString &path, const QString &sha1, const QByteArray &expected)
{
    QVERIFY2(QFileInfo(path).isSymLink(), qPrintable(path));
    const QString object = storeObjectPath(root, sha1);
    QVERIFY2(QFileInfo(object).isFile(), qPrintable(object));
    QCOMPARE(QFileInfo(path).canonicalFilePath(), QFileInfo(object).canonicalFilePath());
    QCOMPARE(readAll(path), expected);
    QCOMPARE(readAll(object), expected);
}

void verifyInstalledFixture(const QDir &root, const FakeInstallFixture &fixture, const TestHttpServer &server)
{
    const QString versionJson = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    const QString clientJar = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"));
    const QString libraryJar = root.filePath(QStringLiteral("libraries/") + fixture.libraryPath);
    const QString assetIndex = root.filePath(QStringLiteral("assets/indexes/test-assets.json"));
    verifyStoredLink(root, versionJson, QString::fromLatin1(TestHttpServer::sha1(fixture.versionJson)),
                     fixture.versionJson);
    verifyStoredLink(root, clientJar, QString::fromLatin1(TestHttpServer::sha1(fixture.clientJar)), fixture.clientJar);
    verifyStoredLink(root, libraryJar, QString::fromLatin1(TestHttpServer::sha1(fixture.libraryJar)),
                     fixture.libraryJar);
    verifyStoredLink(root, assetIndex, QString::fromLatin1(TestHttpServer::sha1(fixture.assetIndex)),
                     fixture.assetIndex);
    verifyStoredLink(root, assetPath(root, fixture.assetHash1), fixture.assetHash1, fixture.assetData1);
    verifyStoredLink(root, assetPath(root, fixture.assetHash2), fixture.assetHash2, fixture.assetData2);

    QCOMPARE(server.requestCount(QStringLiteral("/version.json")), 1);
    QCOMPARE(server.requestCount(QStringLiteral("/assets/index.json")), 1);
    QCOMPARE(server.requestCount(QStringLiteral("/client.jar")), 1);
    QCOMPARE(server.requestCount(QStringLiteral("/libraries/demo-1.0.jar")), 1);
    QCOMPARE(server.requestCount(QStringLiteral("/resources/") + fixture.assetHash1.left(2) + QLatin1Char('/')
                                 + fixture.assetHash1),
             1);
    QCOMPARE(server.requestCount(QStringLiteral("/resources/") + fixture.assetHash2.left(2) + QLatin1Char('/')
                                 + fixture.assetHash2),
             1);
}

} // namespace

class VersionInstallerTest : public QObject
{
    Q_OBJECT

private slots:
    void fetchesManifestAndInstalls();
    void installsLegacyVersionWithNativeClassifier();
    void reinstallSkipsValidFilesAndRepairsCorrupt();
    void autoFetchesManifestOnInstall();
    void failsOnUnknownVersion();
    void failsOnCorruptDownloadAndCleansPart();
    void cancelDuringInstallStopsAndCleansPartial();
    void cancelDuringManifestFetchStopsAndCleansState();
    void rejectsUnsafeVersionId();
    void rejectsUnsafeManifestId();
    void reportsManifestErrors();
    void installsFabricLoader();
    void installsQuiltLoader();
    void cancelsLoaderProfileFetch();
    void failsWhenLoaderVersionIsUnavailable();
    void failsOnInvalidLoaderSha1();
    void rejectsLoaderOnLegacyBaseVersion();
};

void VersionInstallerTest::fetchesManifestAndInstalls()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy manifestSpy(&installer, &VersionInstaller::manifestReady);
    QSignalSpy manifestFailedSpy(&installer, &VersionInstaller::manifestFailed);
    installer.fetchManifest();
    QTRY_VERIFY_WITH_TIMEOUT(manifestSpy.count() == 1 || manifestFailedSpy.count() == 1, 5000);
    QCOMPARE(manifestFailedSpy.count(), 0);
    QCOMPARE(manifestSpy.count(), 1);
    QCOMPARE(installer.manifest().latestRelease, fixture.versionId);
    QCOMPARE(installer.manifest().versions.size(), 1);
    QVERIFY(!installer.isBusy());

    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QSignalSpy progressSpy(&installer, &VersionInstaller::progress);
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 10000);
    QVERIFY2(failedSpy.isEmpty(), failedSpy.isEmpty() ? "" : qPrintable(failedSpy.at(0).at(0).toString()));
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toString(), fixture.versionId);
    QVERIFY(!installer.isBusy());

    verifyInstalledFixture(root, fixture, server);
    const qint64 expectedTotal = fixture.clientJar.size() + fixture.libraryJar.size()
        + fixture.assetData1.size() + fixture.assetData2.size();
    QVERIFY(!progressSpy.isEmpty());
    const QList<QVariant> lastProgress = progressSpy.last();
    QCOMPARE(lastProgress.at(0).toLongLong(), expectedTotal);
    QCOMPARE(lastProgress.at(1).toLongLong(), expectedTotal);
}

void VersionInstallerTest::installsLegacyVersionWithNativeClassifier()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server, true);
    QVERIFY(!fixture.nativePath.isEmpty());

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 10000);
    QVERIFY2(failedSpy.isEmpty(), failedSpy.isEmpty() ? "" : qPrintable(failedSpy.at(0).at(0).toString()));
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toString(), fixture.versionId);

    QCOMPARE(readAll(root.filePath(QStringLiteral("versions/") + fixture.versionId + QLatin1Char('/')
                                    + fixture.versionId + QStringLiteral(".json"))),
             fixture.versionJson);
    const QString versionJson = root.filePath(QStringLiteral("versions/") + fixture.versionId + QLatin1Char('/')
                                              + fixture.versionId + QStringLiteral(".json"));
    const QString clientJar = root.filePath(QStringLiteral("versions/") + fixture.versionId + QLatin1Char('/')
                                            + fixture.versionId + QStringLiteral(".jar"));
    const QString libraryJar = root.filePath(QStringLiteral("libraries/") + fixture.libraryPath);
    const QString nativeJar = root.filePath(QStringLiteral("libraries/") + fixture.nativePath);
    verifyStoredLink(root, versionJson, QString::fromLatin1(TestHttpServer::sha1(fixture.versionJson)),
                     fixture.versionJson);
    verifyStoredLink(root, clientJar, QString::fromLatin1(TestHttpServer::sha1(fixture.clientJar)), fixture.clientJar);
    verifyStoredLink(root, libraryJar, QString::fromLatin1(TestHttpServer::sha1(fixture.libraryJar)),
                     fixture.libraryJar);
    verifyStoredLink(root, nativeJar, QString::fromLatin1(TestHttpServer::sha1(fixture.nativeJar)),
                     fixture.nativeJar);
    verifyStoredLink(root, root.filePath(QStringLiteral("assets/indexes/test-assets.json")),
                     QString::fromLatin1(TestHttpServer::sha1(fixture.assetIndex)), fixture.assetIndex);
    verifyStoredLink(root, assetPath(root, fixture.assetHash1), fixture.assetHash1, fixture.assetData1);
    verifyStoredLink(root, assetPath(root, fixture.assetHash2), fixture.assetHash2, fixture.assetData2);
    QCOMPARE(server.requestCount(QStringLiteral("/libraries/native.jar")), 1);
}

void VersionInstallerTest::reinstallSkipsValidFilesAndRepairsCorrupt()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);

    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 10000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(finishedSpy.count(), 1);

    server.resetRequests();
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 2 || failedSpy.count() >= 1, 10000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(finishedSpy.count(), 2);
    QCOMPARE(server.totalRequests(), 0);

    const QString corruptAsset = assetPath(root, fixture.assetHash2);
    QVERIFY(QFileInfo(corruptAsset).isSymLink());
    QVERIFY(QFile::remove(corruptAsset));
    writeAll(corruptAsset, QByteArrayLiteral("corrupt"));
    QVERIFY(!QFileInfo(corruptAsset).isSymLink());
    server.resetRequests();
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 3 || failedSpy.count() >= 1, 10000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(finishedSpy.count(), 3);
    QCOMPARE(server.totalRequests(), 0);
    verifyStoredLink(root, corruptAsset, fixture.assetHash2, fixture.assetData2);

    const QString storeObject = storeObjectPath(root, fixture.assetHash2);
    writeAll(storeObject, QByteArrayLiteral("corrupt-object"));
    server.resetRequests();
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 4 || failedSpy.count() >= 1, 10000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(finishedSpy.count(), 4);
    QCOMPARE(server.requestCount(QStringLiteral("/resources/") + fixture.assetHash2.left(2) + QLatin1Char('/')
                                 + fixture.assetHash2),
             1);
    QCOMPARE(server.requestCount(QStringLiteral("/client.jar")), 0);
    verifyStoredLink(root, corruptAsset, fixture.assetHash2, fixture.assetData2);
}

void VersionInstallerTest::autoFetchesManifestOnInstall()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy manifestSpy(&installer, &VersionInstaller::manifestReady);
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);

    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 10000);
    QVERIFY2(failedSpy.isEmpty(), failedSpy.isEmpty() ? "" : qPrintable(failedSpy.at(0).at(0).toString()));
    QCOMPARE(manifestSpy.count(), 0);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(readAll(root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"))), fixture.clientJar);
}

void VersionInstallerTest::failsOnUnknownVersion()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy manifestSpy(&installer, &VersionInstaller::manifestReady);
    installer.fetchManifest();
    QTRY_VERIFY_WITH_TIMEOUT(manifestSpy.count() == 1, 5000);

    QVERIFY(!installer.install(temp.path(), QStringLiteral("9.9.9")));
    QVERIFY(installer.errorString().contains(QStringLiteral("9.9.9")));
    QVERIFY(!installer.isBusy());

    VersionInstaller freshInstaller(optionsFor(fixture));
    QSignalSpy failedSpy(&freshInstaller, &VersionInstaller::failed);
    QSignalSpy finishedSpy(&freshInstaller, &VersionInstaller::finished);
    QVERIFY(freshInstaller.install(temp.path(), QStringLiteral("9.9.9")));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("9.9.9")));
    QVERIFY(!freshInstaller.isBusy());
}

void VersionInstallerTest::failsOnCorruptDownloadAndCleansPart()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);
    server.addFile(QStringLiteral("/client.jar"), QByteArrayLiteral("tampered-client"));

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 10000);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("SHA1")));

    const QString jarPath = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"));
    QVERIFY(!QFileInfo::exists(jarPath));
    QVERIFY(!QFileInfo::exists(jarPath + QStringLiteral(".part")));
    QVERIFY(!installer.isBusy());
}

void VersionInstallerTest::cancelDuringInstallStopsAndCleansPartial()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);
    server.addFile(QStringLiteral("/client.jar"), fixture.clientJar, 200, 5000);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsFor(fixture));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QSignalSpy cancelledSpy(&installer, &VersionInstaller::cancelled);

    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount(QStringLiteral("/client.jar")) == 1, 10000);
    QVERIFY(installer.isBusy());

    installer.cancel();
    QVERIFY(!installer.isBusy());
    QCOMPARE(cancelledSpy.count(), 1);
    QVERIFY(finishedSpy.isEmpty());
    QVERIFY(failedSpy.isEmpty());

    const QString jarPath = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"));
    QVERIFY(!QFileInfo::exists(jarPath));
    QVERIFY(!QFileInfo::exists(jarPath + QStringLiteral(".part")));
    QDirIterator it(temp.path(), {QStringLiteral("*.part")}, QDir::Files, QDirIterator::Subdirectories);
    QVERIFY(!it.hasNext());

    server.addFile(QStringLiteral("/client.jar"), fixture.clientJar);
    QVERIFY(installer.install(temp.path(), fixture.versionId));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 10000);
    QVERIFY2(failedSpy.isEmpty(), failedSpy.isEmpty() ? "" : qPrintable(failedSpy.at(0).at(0).toString()));
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(readAll(jarPath), fixture.clientJar);
}

void VersionInstallerTest::cancelDuringManifestFetchStopsAndCleansState()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);
    const QByteArray manifest = QByteArrayLiteral(
        "{\"latest\":{\"release\":\"1.20.1\",\"snapshot\":\"1.20.1\"},\"versions\":[{\"id\":\"1.20.1\","
        "\"type\":\"release\",\"url\":\"")
        + server.url(QStringLiteral("/version.json")).toString().toUtf8()
        + QByteArrayLiteral("\",\"sha1\":\"0000000000000000000000000000000000000000\"}]}");
    server.addFile(QStringLiteral("/slow-manifest.json"), manifest, 200, 200);

    InstallOptions options = optionsFor(fixture);
    options.manifestUrl = server.url(QStringLiteral("/slow-manifest.json"));
    VersionInstaller installer(options);
    QSignalSpy cancelledSpy(&installer, &VersionInstaller::cancelled);
    QSignalSpy manifestSpy(&installer, &VersionInstaller::manifestReady);
    QSignalSpy manifestFailedSpy(&installer, &VersionInstaller::manifestFailed);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);

    installer.fetchManifest();
    QVERIFY(installer.isBusy());
    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount(QStringLiteral("/slow-manifest.json")) == 1, 5000);

    installer.cancel();
    QVERIFY(!installer.isBusy());
    QCOMPARE(cancelledSpy.count(), 1);

    // The delayed reply must not fire any signal after cancel.
    QTest::qWait(500);
    QCOMPARE(cancelledSpy.count(), 1);
    QCOMPARE(manifestSpy.count(), 0);
    QCOMPARE(manifestFailedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 0);
}

void VersionInstallerTest::rejectsUnsafeVersionId()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    VersionInstaller installer(optionsFor(fixture));
    QVERIFY(!installer.install(temp.path(), QStringLiteral("../evil")));
    QVERIFY(installer.errorString().contains(QStringLiteral("Invalid version id")));
    QVERIFY(!installer.install(temp.path(), QStringLiteral("1.20.1/../../evil")));
    QVERIFY(installer.errorString().contains(QStringLiteral("Invalid version id")));
    QVERIFY(!installer.isBusy());
}

void VersionInstallerTest::rejectsUnsafeManifestId()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);
    const QByteArray manifest = QByteArrayLiteral(
        "{\"latest\":{\"release\":\"1.20.1\",\"snapshot\":\"1.20.1\"},\"versions\":[{\"id\":\"../../evil\","
        "\"type\":\"release\",\"url\":\"")
        + server.url(QStringLiteral("/version.json")).toString().toUtf8()
        + QByteArrayLiteral("\",\"sha1\":\"0000000000000000000000000000000000000000\"}]}");
    server.addFile(QStringLiteral("/unsafe-manifest.json"), manifest);

    InstallOptions options = optionsFor(fixture);
    options.manifestUrl = server.url(QStringLiteral("/unsafe-manifest.json"));
    VersionInstaller installer(options);
    QSignalSpy manifestSpy(&installer, &VersionInstaller::manifestReady);
    QSignalSpy manifestFailedSpy(&installer, &VersionInstaller::manifestFailed);
    installer.fetchManifest();
    QTRY_VERIFY_WITH_TIMEOUT(manifestSpy.count() == 1 || manifestFailedSpy.count() == 1, 5000);
    QCOMPARE(manifestSpy.count(), 0);
    QCOMPARE(manifestFailedSpy.count(), 1);
    QVERIFY(manifestFailedSpy.at(0).at(0).toString().contains(QStringLiteral("safe path component")));
    QVERIFY(!installer.isBusy());
}

void VersionInstallerTest::reportsManifestErrors()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    server.addFile(QStringLiteral("/bad-manifest.json"), QByteArrayLiteral("not json"));

    InstallOptions options;
    options.manifestUrl = server.url(QStringLiteral("/bad-manifest.json"));
    VersionInstaller installer(options);
    QSignalSpy manifestSpy(&installer, &VersionInstaller::manifestReady);
    QSignalSpy failedSpy(&installer, &VersionInstaller::manifestFailed);
    installer.fetchManifest();
    QTRY_VERIFY_WITH_TIMEOUT(manifestSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QCOMPARE(manifestSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("manifest")));
    QVERIFY(!installer.isBusy());

    InstallOptions missingOptions;
    missingOptions.manifestUrl = server.url(QStringLiteral("/missing.json"));
    VersionInstaller missingInstaller(missingOptions);
    QSignalSpy missingFailedSpy(&missingInstaller, &VersionInstaller::manifestFailed);
    missingInstaller.fetchManifest();
    QTRY_VERIFY_WITH_TIMEOUT(missingFailedSpy.count() == 1, 5000);
    QVERIFY(!missingFailedSpy.at(0).at(0).toString().isEmpty());
}

void VersionInstallerTest::installsFabricLoader()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture base = registerFakeInstall(server);
    const FakeLoaderFixture loader = registerFakeLoader(server, false);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsForLoader(base, loader));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), base.versionId, LoaderKind::Fabric));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 15000);
    QVERIFY2(failedSpy.isEmpty(), failedSpy.isEmpty() ? "" : qPrintable(failedSpy.at(0).at(0).toString()));
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toString(), loader.loaderId);
    QVERIFY(!installer.isBusy());

    const QString loaderJsonPath = root.filePath(QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/')
                                                 + loader.loaderId + QStringLiteral(".json"));
    QFile loaderJsonFile(loaderJsonPath);
    QVERIFY(loaderJsonFile.open(QIODevice::ReadOnly));
    auto json = parseJsonObject(loaderJsonFile.readAll());
    QVERIFY2(json.isOk(), qPrintable(json.error()));
    auto version = VersionInfo::fromJson(json.value());
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &merged = version.value();
    QCOMPARE(merged.id, loader.loaderId);
    QCOMPARE(merged.mainClass, loader.mainClass);
    QCOMPARE(merged.type, QStringLiteral("release"));
    QCOMPARE(merged.assetIndex.id, base.assetIndexId);
    QCOMPARE(merged.client.sha1, QString::fromLatin1(TestHttpServer::sha1(base.clientJar)));
    QCOMPARE(merged.libraries.size(), 2);
    QCOMPARE(merged.libraries.at(0).name, QStringLiteral("org.ow2.asm:asm:9.5"));
    QCOMPARE(merged.libraries.at(0).artifact->sha1,
             QString::fromLatin1(TestHttpServer::sha1(loader.asmJar)));
    QCOMPARE(merged.libraries.at(1).name, QStringLiteral("com.example:demo:2.0"));

    QStringList jvmValues;
    for (const ArgumentEntry &entry : merged.arguments.jvm) {
        jvmValues.append(entry.values);
    }
    QVERIFY(jvmValues.contains(QStringLiteral("-Dbase.test=1")));
    QVERIFY(jvmValues.contains(QStringLiteral("-Dloader.test=1")));
    QVERIFY(jvmValues.indexOf(QStringLiteral("-Dbase.test=1"))
            < jvmValues.indexOf(QStringLiteral("-Dloader.test=1")));

    verifyStoredLink(root,
                     root.filePath(QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/')
                                   + loader.loaderId + QStringLiteral(".jar")),
                     QString::fromLatin1(TestHttpServer::sha1(base.clientJar)), base.clientJar);
    verifyStoredLink(root, root.filePath(QStringLiteral("libraries/org/ow2/asm/asm/9.5/asm-9.5.jar")),
                     QString::fromLatin1(TestHttpServer::sha1(loader.asmJar)), loader.asmJar);
    verifyStoredLink(root, root.filePath(QStringLiteral("libraries/com/example/demo/2.0/demo-2.0.jar")),
                     QString::fromLatin1(TestHttpServer::sha1(loader.demoJar)), loader.demoJar);
    QCOMPARE(readAll(root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"))), base.versionJson);
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("libraries/") + base.libraryPath)));

    QCOMPARE(server.requestCount(loader.listPath), 1);
    QCOMPARE(server.requestCount(loader.profilePath), 1);
    QCOMPARE(server.requestCount(loader.asmSha1Path), 1);
    QCOMPARE(server.requestCount(loader.asmJarPath), 1);
    QCOMPARE(server.requestCount(loader.demoJarPath), 1);

    const Environment environment = Environment::current();
    auto libraries = resolveLibraries(merged.libraries, environment);
    QVERIFY2(libraries.isOk(), qPrintable(libraries.error()));
    LaunchPaths paths;
    paths.javaExecutable = QStringLiteral("/bin/java");
    paths.gameDirectory = root.filePath(QStringLiteral("instances/test/.minecraft"));
    paths.assetsDirectory = root.filePath(QStringLiteral("assets"));
    paths.librariesDirectory = root.filePath(QStringLiteral("libraries"));
    paths.nativesDirectory = root.filePath(QStringLiteral("instances/test/natives"));
    paths.versionJar = root.filePath(QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/')
                                     + loader.loaderId + QStringLiteral(".jar"));
    const Account account = makeOfflineAccount(QStringLiteral("Player"));
    auto command = buildLaunchCommand(merged, environment, account, libraries.value(), paths);
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    QCOMPARE(command.value().program, paths.javaExecutable);
    QVERIFY(command.value().arguments.contains(loader.mainClass));
    QVERIFY(command.value().arguments.contains(QStringLiteral("-Dbase.test=1")));
    QVERIFY(command.value().arguments.contains(QStringLiteral("-Dloader.test=1")));
}

void VersionInstallerTest::installsQuiltLoader()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture base = registerFakeInstall(server);
    const FakeLoaderFixture loader = registerFakeLoader(server, true);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsForLoader(base, loader));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), base.versionId, LoaderKind::Quilt));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 15000);
    QVERIFY2(failedSpy.isEmpty(), failedSpy.isEmpty() ? "" : qPrintable(failedSpy.at(0).at(0).toString()));
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toString(), loader.loaderId);

    const QString loaderJsonPath = root.filePath(QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/')
                                                 + loader.loaderId + QStringLiteral(".json"));
    QFile loaderJsonFile(loaderJsonPath);
    QVERIFY(loaderJsonFile.open(QIODevice::ReadOnly));
    auto json = parseJsonObject(loaderJsonFile.readAll());
    QVERIFY2(json.isOk(), qPrintable(json.error()));
    auto version = VersionInfo::fromJson(json.value());
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    QCOMPARE(version.value().id, loader.loaderId);
    QCOMPARE(version.value().mainClass, loader.mainClass);
    verifyStoredLink(root, root.filePath(QStringLiteral("libraries/org/ow2/asm/asm/9.5/asm-9.5.jar")),
                     QString::fromLatin1(TestHttpServer::sha1(loader.asmJar)), loader.asmJar);
    verifyStoredLink(root, root.filePath(QStringLiteral("libraries/com/example/demo/2.0/demo-2.0.jar")),
                     QString::fromLatin1(TestHttpServer::sha1(loader.demoJar)), loader.demoJar);
    QCOMPARE(server.requestCount(loader.listPath), 1);
    QCOMPARE(server.requestCount(loader.profilePath), 1);
    QCOMPARE(server.requestCount(loader.asmSha1Path), 1);
}

void VersionInstallerTest::cancelsLoaderProfileFetch()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture base = registerFakeInstall(server);
    const FakeLoaderFixture loader = registerFakeLoader(server, false);
    server.addFile(loader.profilePath, loader.profileJson, 200, 5000);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsForLoader(base, loader));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QSignalSpy cancelledSpy(&installer, &VersionInstaller::cancelled);
    QVERIFY(installer.install(temp.path(), base.versionId, LoaderKind::Fabric));
    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount(loader.profilePath) == 1, 15000);

    installer.cancel();
    QVERIFY(!installer.isBusy());
    QCOMPARE(cancelledSpy.count(), 1);
    QVERIFY(finishedSpy.isEmpty());
    QVERIFY(failedSpy.isEmpty());
    const QString loaderJsonPath = root.filePath(QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/')
                                                 + loader.loaderId + QStringLiteral(".json"));
    QVERIFY(!QFileInfo::exists(loaderJsonPath));

    QTest::qWait(500);
    QCOMPARE(cancelledSpy.count(), 1);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 0);
    QDirIterator it(temp.path(), {QStringLiteral("*.part")}, QDir::Files, QDirIterator::Subdirectories);
    QVERIFY(!it.hasNext());
}

void VersionInstallerTest::failsWhenLoaderVersionIsUnavailable()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture base = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    InstallOptions options = optionsFor(base);
    options.fabricMetaBaseUrl = server.url(QStringLiteral("/missing-meta/"));
    VersionInstaller installer(options);
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), base.versionId, LoaderKind::Fabric));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 15000);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("Fabric")));
    QVERIFY(!installer.isBusy());
}

void VersionInstallerTest::failsOnInvalidLoaderSha1()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture base = registerFakeInstall(server);
    const FakeLoaderFixture loader = registerFakeLoader(server, false);
    server.addFile(loader.asmSha1Path, QByteArrayLiteral("not-a-sha1"));

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());

    VersionInstaller installer(optionsForLoader(base, loader));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), base.versionId, LoaderKind::Fabric));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 15000);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("SHA1")));
    QVERIFY(!installer.isBusy());
    const QString loaderJsonPath = root.filePath(QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/')
                                                 + loader.loaderId + QStringLiteral(".json"));
    QVERIFY(!QFileInfo::exists(loaderJsonPath));
}

void VersionInstallerTest::rejectsLoaderOnLegacyBaseVersion()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture base = registerFakeInstall(server, true);
    const FakeLoaderFixture loader = registerFakeLoader(server, false, base.versionId);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    VersionInstaller installer(optionsForLoader(base, loader));
    QSignalSpy finishedSpy(&installer, &VersionInstaller::finished);
    QSignalSpy failedSpy(&installer, &VersionInstaller::failed);
    QVERIFY(installer.install(temp.path(), base.versionId, LoaderKind::Fabric));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 15000);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("does not support Fabric")));
    QVERIFY(!installer.isBusy());
}

QTEST_GUILESS_MAIN(VersionInstallerTest)

#include "tst_version_installer.moc"
