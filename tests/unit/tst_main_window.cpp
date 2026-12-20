// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>

#include "common/json.hpp"
#include "fixture_utils.hpp"
#include "http_test_server.hpp"
#include "install_test_fixture.hpp"
#include "meta/library_resolver.hpp"
#include "meta/rule.hpp"
#include "meta/version_info.hpp"
#include "ui/main_window.hpp"
#include "zip_builder.hpp"

using namespace modtaker;

namespace {

void touchFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("Cannot create %s", qPrintable(path));
    }
}

bool prepareGameRoot(const QString &rootPath)
{
    const QDir root(rootPath);
    const QString versionPath = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    QDir().mkpath(QFileInfo(versionPath).absolutePath());
    if (!QFile::copy(QStringLiteral(MODTAKER_FIXTURES_DIR "/mojang/1.20.1.json"), versionPath)) {
        return false;
    }

    auto fixture = testutil::loadFixture(QStringLiteral("mojang/1.20.1.json"));
    if (!fixture) {
        return false;
    }
    auto version = VersionInfo::fromJson(fixture.value());
    if (!version) {
        return false;
    }
    auto libraries = resolveLibraries(version.value().libraries, Environment::current());
    if (!libraries) {
        return false;
    }

    touchFile(root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar")));
    touchFile(root.filePath(QStringLiteral("assets/indexes/") + version.value().assetIndex.id + QStringLiteral(".json")));
    const QDir librariesDir(root.filePath(QStringLiteral("libraries")));
    for (const ResolvedArtifact &artifact : libraries.value().classpath) {
        touchFile(librariesDir.filePath(artifact.relativePath));
    }
    for (const ResolvedArtifact &artifact : libraries.value().nativeJars) {
        touchFile(librariesDir.filePath(artifact.relativePath));
    }
    return true;
}

QString writeFakeJava(const QString &directory)
{
    const QString path = QDir(directory).filePath(QStringLiteral("fake-java.sh"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {};
    }
    file.write(R"SH(#!/bin/sh
printf 'fake-java\n'
for arg in "$@"; do
    printf 'arg=%s\n' "$arg"
done
exit 0
)SH");
    file.close();
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
        return {};
    }
    return path;
}

InstallOptions optionsWithMinimalManifest(TestHttpServer &server)
{
    server.addFile(QStringLiteral("/manifest.json"),
                   QByteArrayLiteral("{\"latest\":{\"release\":\"test\",\"snapshot\":\"test\"},\"versions\":[]}"));
    InstallOptions options;
    options.manifestUrl = server.url(QStringLiteral("/manifest.json"));
    return options;
}

} // namespace

class MainWindowTest : public QObject
{
    Q_OBJECT

private slots:
    void launchesInstalledVersionWithFakeJava();
    void reportsMissingFilesBeforeLaunch();
    void installsVersionFromManifest();
    void cancelsInstallation();
    void persistsSettings();
    void filtersInstallVersions();
    void extractsLegacyNativesBeforeLaunch();
    void clearsJavaWhenNoCompatibleRuntime();
};

void MainWindowTest::launchesInstalledVersionWithFakeJava()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(prepareGameRoot(temp.path()));
    const QString fakeJava = writeFakeJava(temp.path());
    QVERIFY(!fakeJava.isEmpty());

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *stopButton = window.findChild<QPushButton *>(QStringLiteral("stopButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(gameDirEdit && versionCombo && nickEdit && javaEdit && playButton && stopButton && logView);

    gameDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(versionCombo->count(), 1);
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));

    nickEdit->setText(QStringLiteral("TestPlayer"));
    javaEdit->setText(fakeJava);
    playButton->click();

    const auto log = [logView]() { return logView->toPlainText(); };
    QTRY_VERIFY_WITH_TIMEOUT(log().contains(QStringLiteral("El juego terminó")), 10000);
    QVERIFY(playButton->isEnabled());
    QVERIFY(!stopButton->isEnabled());

    const QString output = log();
    QVERIFY2(output.contains(QStringLiteral("arg=--username\narg=TestPlayer")), qPrintable(output));
    QVERIFY2(output.contains(QStringLiteral("arg=--version\narg=1.20.1")), qPrintable(output));
    QVERIFY2(output.contains(QStringLiteral("arg=net.minecraft.client.main.Main")), qPrintable(output));
    QVERIFY2(output.contains(QStringLiteral("El juego terminó (código 0).")), qPrintable(output));
    QVERIFY(QDir(QDir(temp.path()).filePath(QStringLiteral("natives/1.20.1"))).exists());
}

void MainWindowTest::reportsMissingFilesBeforeLaunch()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QString versionPath = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    QDir().mkpath(QFileInfo(versionPath).absolutePath());
    QVERIFY(QFile::copy(QStringLiteral(MODTAKER_FIXTURES_DIR "/mojang/1.20.1.json"), versionPath));
    const QString fakeJava = writeFakeJava(temp.path());
    QVERIFY(!fakeJava.isEmpty());

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
    auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *stopButton = window.findChild<QPushButton *>(QStringLiteral("stopButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(gameDirEdit && nickEdit && javaEdit && playButton && stopButton && logView);

    gameDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);
    nickEdit->setText(QStringLiteral("TestPlayer"));
    javaEdit->setText(fakeJava);
    playButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(logView->toPlainText().contains(QStringLiteral("Faltan")), 5000);
    QVERIFY(logView->toPlainText().contains(QStringLiteral("1.20.1.jar")));
    QVERIFY(playButton->isEnabled());
    QVERIFY(!stopButton->isEnabled());
}

void MainWindowTest::installsVersionFromManifest()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    InstallOptions options;
    options.manifestUrl = fixture.manifestUrl;
    options.resourcesBaseUrl = fixture.resourcesBaseUrl;
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, options, settingsPath);

    auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
    auto *installButton = window.findChild<QPushButton *>(QStringLiteral("installButton"));
    auto *progressBar = window.findChild<QProgressBar *>(QStringLiteral("installProgressBar"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(gameDirEdit && versionCombo && installVersionCombo && installButton && progressBar && playButton && logView);

    QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
    QCOMPARE(installVersionCombo->currentText(), QStringLiteral("1.20.1"));
    QVERIFY(installButton->isEnabled());

    gameDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);
    installButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(versionCombo->findText(QStringLiteral("1.20.1")) >= 0, 10000);
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));
    QCOMPARE(progressBar->value(), 1000);
    QVERIFY(playButton->isEnabled());
    QVERIFY(logView->toPlainText().contains(QStringLiteral("Versión 1.20.1 instalada.")));
    QVERIFY(QFileInfo::exists(QDir(temp.path()).filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"))));
}

void MainWindowTest::cancelsInstallation()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);
    server.addFile(QStringLiteral("/client.jar"), fixture.clientJar, 200, 5000);

    QTemporaryDir gameTemp;
    QVERIFY(gameTemp.isValid());
    QTemporaryDir settingsTemp;
    QVERIFY(settingsTemp.isValid());
    const QString settingsPath = QDir(settingsTemp.path()).filePath(QStringLiteral("settings.ini"));

    InstallOptions options;
    options.manifestUrl = fixture.manifestUrl;
    options.resourcesBaseUrl = fixture.resourcesBaseUrl;
    MainWindow window(nullptr, options, settingsPath);

    auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
    auto *installButton = window.findChild<QPushButton *>(QStringLiteral("installButton"));
    auto *cancelButton = window.findChild<QPushButton *>(QStringLiteral("cancelInstallButton"));
    auto *progressBar = window.findChild<QProgressBar *>(QStringLiteral("installProgressBar"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *statusLabel = window.findChild<QLabel *>(QStringLiteral("statusLabel"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(gameDirEdit && versionCombo && installVersionCombo && installButton && cancelButton && progressBar
            && playButton && statusLabel && logView);
    QVERIFY(cancelButton->isHidden());

    QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
    gameDirEdit->setText(gameTemp.path());
    QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);
    installButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount(QStringLiteral("/client.jar")) == 1, 10000);
    QVERIFY(!cancelButton->isHidden());
    QVERIFY(cancelButton->isEnabled());
    QVERIFY(!installButton->isEnabled());
    QVERIFY(!playButton->isEnabled());

    cancelButton->click();
    QVERIFY(cancelButton->isHidden());
    QVERIFY(installButton->isEnabled());
    QVERIFY(playButton->isEnabled());
    QCOMPARE(progressBar->value(), 0);
    QCOMPARE(statusLabel->text(), QStringLiteral("Instalación cancelada."));
    QVERIFY(logView->toPlainText().contains(QStringLiteral("Instalación cancelada.")));

    const QDir root(gameTemp.path());
    QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"))));
    QDirIterator it(gameTemp.path(), {QStringLiteral("*.part")}, QDir::Files, QDirIterator::Subdirectories);
    QVERIFY(!it.hasNext());
}

void MainWindowTest::persistsSettings()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);

    QTemporaryDir gameTemp;
    QVERIFY(gameTemp.isValid());
    QVERIFY(prepareGameRoot(gameTemp.path()));
    const QString fakeJava = writeFakeJava(gameTemp.path());
    QVERIFY(!fakeJava.isEmpty());
    QTemporaryDir settingsTemp;
    QVERIFY(settingsTemp.isValid());
    const QString settingsPath = QDir(settingsTemp.path()).filePath(QStringLiteral("settings.ini"));

    InstallOptions options;
    options.manifestUrl = fixture.manifestUrl;
    options.resourcesBaseUrl = fixture.resourcesBaseUrl;

    {
        MainWindow window(nullptr, options, settingsPath);
        auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
        auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
        auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
        auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
        QVERIFY(gameDirEdit && installVersionCombo && nickEdit && javaEdit);

        QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
        gameDirEdit->setText(gameTemp.path());
        QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);
        nickEdit->setText(QStringLiteral("SavedPlayer"));
        QMetaObject::invokeMethod(nickEdit, "editingFinished", Qt::DirectConnection);
        javaEdit->setText(fakeJava);
        QMetaObject::invokeMethod(javaEdit, "editingFinished", Qt::DirectConnection);
        window.show();
        window.close();
    }

    {
        MainWindow window(nullptr, options, settingsPath);
        auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
        auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
        auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
        auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
        auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
        QVERIFY(gameDirEdit && versionCombo && installVersionCombo && nickEdit && javaEdit);

        QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
        QCOMPARE(gameDirEdit->text(), gameTemp.path());
        QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));
        QCOMPARE(nickEdit->text(), QStringLiteral("SavedPlayer"));
        QCOMPARE(javaEdit->text(), fakeJava);
        QCOMPARE(installVersionCombo->currentText(), QStringLiteral("1.20.1"));
    }
}

void MainWindowTest::filtersInstallVersions()
{
    TestHttpServer server;
    QVERIFY(server.isValid());

    auto entry = [&server](const QString &id, const QString &type) {
        return QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("type"), type},
            {QStringLiteral("url"), server.url(QStringLiteral("/version.json")).toString()},
            {QStringLiteral("sha1"), QStringLiteral("0000000000000000000000000000000000000000")},
        };
    };
    const QJsonArray versions{
        entry(QStringLiteral("26.4.1"), QStringLiteral("release")),
        entry(QStringLiteral("26.4.1-rc-1"), QStringLiteral("snapshot")),
        entry(QStringLiteral("1.21.11"), QStringLiteral("release")),
        entry(QStringLiteral("25.2"), QStringLiteral("release")),
        entry(QStringLiteral("1.12.2"), QStringLiteral("release")),
        entry(QStringLiteral("1.8.9"), QStringLiteral("release")),
        entry(QStringLiteral("1.7.10"), QStringLiteral("release")),
        entry(QStringLiteral("1.7.9"), QStringLiteral("release")),
        entry(QStringLiteral("1.6.4"), QStringLiteral("release")),
        entry(QStringLiteral("24w14a"), QStringLiteral("snapshot")),
    };
    const QJsonObject manifest{
        {QStringLiteral("latest"), QJsonObject{{QStringLiteral("release"), QStringLiteral("26.4.1")},
                                               {QStringLiteral("snapshot"), QStringLiteral("26.4.1-rc-1")}}},
        {QStringLiteral("versions"), versions},
    };
    server.addFile(QStringLiteral("/manifest.json"), QJsonDocument(manifest).toJson(QJsonDocument::Compact));

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    InstallOptions options;
    options.manifestUrl = server.url(QStringLiteral("/manifest.json"));
    MainWindow window(nullptr, options, settingsPath);

    auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
    QVERIFY(installVersionCombo);
    QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 5, 5000);
    QCOMPARE(installVersionCombo->itemText(0), QStringLiteral("26.4.1"));
    QCOMPARE(installVersionCombo->itemText(1), QStringLiteral("1.21.11"));
    QCOMPARE(installVersionCombo->itemText(2), QStringLiteral("1.12.2"));
    QCOMPARE(installVersionCombo->itemText(3), QStringLiteral("1.8.9"));
    QCOMPARE(installVersionCombo->itemText(4), QStringLiteral("1.7.10"));
}

void MainWindowTest::extractsLegacyNativesBeforeLaunch()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const Environment environment = Environment::current();
    const QString classifier = QStringLiteral("natives-") + environment.osName;
    const QString relativeJar =
        QStringLiteral("com/example/native-demo/1.0/native-demo-1.0-") + classifier + QStringLiteral(".jar");
    const QByteArray nativeBytes = QByteArrayLiteral("native-bytes");
    const QByteArray archive = makeZipArchive({{QByteArrayLiteral("libdemo.so"), nativeBytes, true}});
    const QString jarPath = root.filePath(QStringLiteral("libraries/") + relativeJar);
    QVERIFY(QDir().mkpath(QFileInfo(jarPath).absolutePath()));
    QFile jarFile(jarPath);
    QVERIFY(jarFile.open(QIODevice::WriteOnly));
    QCOMPARE(jarFile.write(archive), archive.size());
    jarFile.close();

    touchFile(root.filePath(QStringLiteral("versions/legacy/legacy.jar")));
    touchFile(root.filePath(QStringLiteral("assets/indexes/test-assets.json")));
    const QString zeroSha = QString(40, QLatin1Char('0'));
    const QJsonObject versionRoot{
        {QStringLiteral("id"), QStringLiteral("legacy")},
        {QStringLiteral("type"), QStringLiteral("release")},
        {QStringLiteral("mainClass"), QStringLiteral("com.example.Main")},
        {QStringLiteral("assets"), QStringLiteral("test-assets")},
        {QStringLiteral("assetIndex"), QJsonObject{{QStringLiteral("id"), QStringLiteral("test-assets")},
                                                   {QStringLiteral("url"), QStringLiteral("http://example.invalid/index.json")},
                                                   {QStringLiteral("sha1"), zeroSha},
                                                   {QStringLiteral("size"), 1}}},
        {QStringLiteral("downloads"), QJsonObject{{QStringLiteral("client"),
                                                   QJsonObject{{QStringLiteral("url"), QStringLiteral("http://example.invalid/client.jar")},
                                                               {QStringLiteral("sha1"), zeroSha},
                                                               {QStringLiteral("size"), 1}}}}},
        {QStringLiteral("javaVersion"), QJsonObject{{QStringLiteral("majorVersion"), 17},
                                                    {QStringLiteral("component"), QStringLiteral("test")}}},
        {QStringLiteral("libraries"), QJsonArray{
            QJsonObject{
                {QStringLiteral("name"), QStringLiteral("com.example:native-demo:1.0")},
                {QStringLiteral("downloads"), QJsonObject{
                    {QStringLiteral("classifiers"), QJsonObject{
                        {classifier, QJsonObject{
                            {QStringLiteral("path"), relativeJar},
                            {QStringLiteral("url"), QStringLiteral("http://example.invalid/native.jar")},
                            {QStringLiteral("sha1"), zeroSha},
                            {QStringLiteral("size"), archive.size()},
                        }},
                    }},
                }},
                {QStringLiteral("natives"), QJsonObject{{environment.osName, classifier}}},
            },
        }},
        {QStringLiteral("arguments"), QJsonObject{{QStringLiteral("game"), QJsonArray{}},
                                                  {QStringLiteral("jvm"), QJsonArray{}}}},
    };
    QFile versionFile(root.filePath(QStringLiteral("versions/legacy/legacy.json")));
    QVERIFY(versionFile.open(QIODevice::WriteOnly));
    versionFile.write(QJsonDocument(versionRoot).toJson(QJsonDocument::Compact));
    versionFile.close();

    const QString fakeJava = writeFakeJava(temp.path());
    QVERIFY(!fakeJava.isEmpty());
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = root.filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(gameDirEdit && versionCombo && nickEdit && javaEdit && playButton && logView);

    gameDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(versionCombo->currentText(), QStringLiteral("legacy"));
    nickEdit->setText(QStringLiteral("TestPlayer"));
    javaEdit->setText(fakeJava);
    playButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(logView->toPlainText().contains(QStringLiteral("El juego terminó")), 10000);
    QFile extracted(root.filePath(QStringLiteral("natives/legacy/libdemo.so")));
    QVERIFY(extracted.open(QIODevice::ReadOnly));
    QCOMPARE(extracted.readAll(), nativeBytes);
}

void MainWindowTest::clearsJavaWhenNoCompatibleRuntime()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(prepareGameRoot(temp.path()));

    const QString versionPath = QDir(temp.path()).filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    auto fixture = testutil::loadFixture(QStringLiteral("mojang/1.20.1.json"));
    QVERIFY(fixture.isOk());
    QJsonObject versionRoot = fixture.value();
    versionRoot.insert(QStringLiteral("javaVersion"), QJsonObject{{QStringLiteral("majorVersion"), 999}});
    QFile versionFile(versionPath);
    QVERIFY(versionFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    versionFile.write(QJsonDocument(versionRoot).toJson(QJsonDocument::Compact));
    versionFile.close();

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *gameDirEdit = window.findChild<QLineEdit *>(QStringLiteral("gameDirEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *statusLabel = window.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(gameDirEdit && javaEdit && statusLabel);

    javaEdit->setText(QStringLiteral("/usr/bin/java"));
    gameDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(gameDirEdit, "editingFinished", Qt::DirectConnection);

    QVERIFY(javaEdit->text().isEmpty());
    QVERIFY(statusLabel->text().contains(QStringLiteral("Java 999")));
}

QTEST_MAIN(MainWindowTest)

#include "tst_main_window.moc"
