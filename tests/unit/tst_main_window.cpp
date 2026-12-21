// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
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
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include "common/json.hpp"
#include "fixture_utils.hpp"
#include "http_test_server.hpp"
#include "install_test_fixture.hpp"
#include "instances/instances.hpp"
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

bool prepareGameRoot(const QString &rootPath, bool createDefaultInstance = true)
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
    if (createDefaultInstance) {
        return createInstance(rootPath, QStringLiteral("default"), QStringLiteral("1.20.1")).isOk();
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
    void installsFabricLoaderFromUi();
    void cancelsInstallation();
    void persistsSettings();
    void loadsLegacyGameDirectorySetting();
    void filtersInstallVersions();
    void extractsLegacyNativesBeforeLaunch();
    void clearsJavaWhenNoCompatibleRuntime();
    void createsInstanceFromDialog();
    void changesInstanceVersion();
    void deletesInstanceWithConfirmation();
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
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *instanceCombo = window.findChild<QComboBox *>(QStringLiteral("instanceCombo"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *stopButton = window.findChild<QPushButton *>(QStringLiteral("stopButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && instanceCombo && versionCombo && nickEdit && javaEdit && playButton && stopButton && logView);

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(instanceCombo->count(), 1);
    QCOMPARE(instanceCombo->currentText(), QStringLiteral("default"));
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
    QVERIFY2(output.contains(QStringLiteral("arg=--gameDir\narg=")
                            + QDir(QDir(temp.path()).filePath(QStringLiteral("instances/default/.minecraft"))).path()),
             qPrintable(output));
    QVERIFY2(output.contains(QStringLiteral("El juego terminó (código 0).")), qPrintable(output));
    QVERIFY(QDir(QDir(temp.path()).filePath(QStringLiteral("instances/default/natives"))).exists());
}

void MainWindowTest::reportsMissingFilesBeforeLaunch()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QString versionPath = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    QDir().mkpath(QFileInfo(versionPath).absolutePath());
    QVERIFY(QFile::copy(QStringLiteral(MODTAKER_FIXTURES_DIR "/mojang/1.20.1.json"), versionPath));
    auto instance = createInstance(temp.path(), QStringLiteral("default"), QStringLiteral("1.20.1"));
    QVERIFY2(instance.isOk(), qPrintable(instance.error()));
    const QString fakeJava = writeFakeJava(temp.path());
    QVERIFY(!fakeJava.isEmpty());

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *stopButton = window.findChild<QPushButton *>(QStringLiteral("stopButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && nickEdit && javaEdit && playButton && stopButton && logView);

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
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

    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
    auto *installButton = window.findChild<QPushButton *>(QStringLiteral("installButton"));
    auto *progressBar = window.findChild<QProgressBar *>(QStringLiteral("installProgressBar"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && versionCombo && installVersionCombo && installButton && progressBar && playButton && logView);

    QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
    QCOMPARE(installVersionCombo->currentText(), QStringLiteral("1.20.1"));
    QVERIFY(installButton->isEnabled());

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    installButton->click();

    auto *instanceCombo = window.findChild<QComboBox *>(QStringLiteral("instanceCombo"));
    QVERIFY(instanceCombo);
    QTRY_VERIFY_WITH_TIMEOUT(versionCombo->findText(QStringLiteral("1.20.1")) >= 0, 10000);
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));
    QCOMPARE(instanceCombo->count(), 0);
    QCOMPARE(progressBar->value(), 1000);
    QVERIFY(!playButton->isEnabled());
    QVERIFY(logView->toPlainText().contains(QStringLiteral("Versión 1.20.1 instalada.")));
    const QString jarPath = QDir(temp.path()).filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"));
    QVERIFY(QFileInfo::exists(jarPath));
    QVERIFY(QFileInfo(jarPath).isSymLink());
}

void MainWindowTest::installsFabricLoaderFromUi()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const FakeInstallFixture fixture = registerFakeInstall(server);
    const FakeLoaderFixture loader = registerFakeLoader(server, false);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    InstallOptions options;
    options.manifestUrl = fixture.manifestUrl;
    options.resourcesBaseUrl = fixture.resourcesBaseUrl;
    options.fabricMetaBaseUrl = loader.metaBaseUrl;
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, options, settingsPath);

    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
    auto *loaderCombo = window.findChild<QComboBox *>(QStringLiteral("loaderCombo"));
    auto *installButton = window.findChild<QPushButton *>(QStringLiteral("installButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && versionCombo && installVersionCombo && loaderCombo && installButton && logView);
    QCOMPARE(loaderCombo->count(), 3);
    QCOMPARE(loaderCombo->itemText(0), QStringLiteral("Ninguno"));
    QCOMPARE(loaderCombo->itemText(1), QStringLiteral("Fabric"));
    QCOMPARE(loaderCombo->itemText(2), QStringLiteral("Quilt"));

    QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    loaderCombo->setCurrentIndex(loaderCombo->findText(QStringLiteral("Fabric")));
    installButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(versionCombo->findText(loader.loaderId) >= 0, 15000);
    QCOMPARE(versionCombo->currentText(), loader.loaderId);
    QVERIFY(logView->toPlainText().contains(QStringLiteral("Versión %1 instalada.").arg(loader.loaderId)));
    const QString loaderJson = QDir(temp.path()).filePath(
        QStringLiteral("versions/") + loader.loaderId + QLatin1Char('/') + loader.loaderId + QStringLiteral(".json"));
    QVERIFY(QFileInfo::exists(loaderJson));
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

    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
    auto *installButton = window.findChild<QPushButton *>(QStringLiteral("installButton"));
    auto *cancelButton = window.findChild<QPushButton *>(QStringLiteral("cancelInstallButton"));
    auto *progressBar = window.findChild<QProgressBar *>(QStringLiteral("installProgressBar"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *statusLabel = window.findChild<QLabel *>(QStringLiteral("statusLabel"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && versionCombo && installVersionCombo && installButton && cancelButton && progressBar
            && playButton && statusLabel && logView);
    QVERIFY(cancelButton->isHidden());

    QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
    dataDirEdit->setText(gameTemp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    installButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount(QStringLiteral("/client.jar")) == 1, 10000);
    QVERIFY(!cancelButton->isHidden());
    QVERIFY(cancelButton->isEnabled());
    QVERIFY(!installButton->isEnabled());
    QVERIFY(!playButton->isEnabled());

    cancelButton->click();
    QVERIFY(cancelButton->isHidden());
    QVERIFY(installButton->isEnabled());
    QVERIFY(!playButton->isEnabled());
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
        auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
        auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
        auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
        auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
        QVERIFY(dataDirEdit && installVersionCombo && nickEdit && javaEdit);

        QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
        dataDirEdit->setText(gameTemp.path());
        QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
        nickEdit->setText(QStringLiteral("SavedPlayer"));
        QMetaObject::invokeMethod(nickEdit, "editingFinished", Qt::DirectConnection);
        javaEdit->setText(fakeJava);
        QMetaObject::invokeMethod(javaEdit, "editingFinished", Qt::DirectConnection);
        window.show();
        window.close();
    }

    {
        MainWindow window(nullptr, options, settingsPath);
        auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
        auto *instanceCombo = window.findChild<QComboBox *>(QStringLiteral("instanceCombo"));
        auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
        auto *installVersionCombo = window.findChild<QComboBox *>(QStringLiteral("installVersionCombo"));
        auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
        auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
        QVERIFY(dataDirEdit && instanceCombo && versionCombo && installVersionCombo && nickEdit && javaEdit);

        QTRY_VERIFY_WITH_TIMEOUT(installVersionCombo->count() == 1, 5000);
        QCOMPARE(dataDirEdit->text(), gameTemp.path());
        QCOMPARE(instanceCombo->currentText(), QStringLiteral("default"));
        QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));
        QCOMPARE(nickEdit->text(), QStringLiteral("SavedPlayer"));
        QCOMPARE(javaEdit->text(), fakeJava);
        QCOMPARE(installVersionCombo->currentText(), QStringLiteral("1.20.1"));
    }
}

void MainWindowTest::loadsLegacyGameDirectorySetting()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(prepareGameRoot(temp.path()));
    QTemporaryDir settingsTemp;
    QVERIFY(settingsTemp.isValid());
    const QString settingsPath = QDir(settingsTemp.path()).filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("gameDirectory"), temp.path());
        settings.setValue(QStringLiteral("selectedInstance"), QStringLiteral("default"));
        settings.sync();
    }

    TestHttpServer server;
    QVERIFY(server.isValid());
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *instanceCombo = window.findChild<QComboBox *>(QStringLiteral("instanceCombo"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    QVERIFY(dataDirEdit && instanceCombo && versionCombo);

    QCOMPARE(dataDirEdit->text(), temp.path());
    QCOMPARE(instanceCombo->currentText(), QStringLiteral("default"));
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));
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

    auto instance = createInstance(temp.path(), QStringLiteral("default"), QStringLiteral("legacy"));
    QVERIFY2(instance.isOk(), qPrintable(instance.error()));

    const QString fakeJava = writeFakeJava(temp.path());
    QVERIFY(!fakeJava.isEmpty());
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = root.filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *nickEdit = window.findChild<QLineEdit *>(QStringLiteral("nickEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && versionCombo && nickEdit && javaEdit && playButton && logView);

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(versionCombo->currentText(), QStringLiteral("legacy"));
    nickEdit->setText(QStringLiteral("TestPlayer"));
    javaEdit->setText(fakeJava);
    playButton->click();

    QTRY_VERIFY_WITH_TIMEOUT(logView->toPlainText().contains(QStringLiteral("El juego terminó")), 10000);
    const QString extractedPath = root.filePath(QStringLiteral("instances/default/natives/libdemo.so"));
    QVERIFY(QFileInfo(extractedPath).isSymLink());
    QVERIFY(QFileInfo(extractedPath).canonicalFilePath().startsWith(
        QFileInfo(root.filePath(QStringLiteral("store"))).canonicalFilePath() + QLatin1Char('/')));
    QFile extracted(extractedPath);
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
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *javaEdit = window.findChild<QLineEdit *>(QStringLiteral("javaEdit"));
    auto *statusLabel = window.findChild<QLabel *>(QStringLiteral("statusLabel"));
    QVERIFY(dataDirEdit && javaEdit && statusLabel);

    javaEdit->setText(QStringLiteral("/usr/bin/java"));
    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);

    QVERIFY(javaEdit->text().isEmpty());
    QVERIFY(statusLabel->text().contains(QStringLiteral("Java 999")));
}

void MainWindowTest::createsInstanceFromDialog()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(prepareGameRoot(temp.path(), false));

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = QDir(temp.path()).filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *instanceCombo = window.findChild<QComboBox *>(QStringLiteral("instanceCombo"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    auto *newInstanceButton = window.findChild<QPushButton *>(QStringLiteral("newInstanceButton"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && instanceCombo && versionCombo && newInstanceButton && playButton && logView);

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(instanceCombo->count(), 0);
    QVERIFY(!playButton->isEnabled());

    bool dialogHandled = false;
    QTimer::singleShot(0, [&dialogHandled]() {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        auto *nameEdit = dialog->findChild<QLineEdit *>(QStringLiteral("instanceNameEdit"));
        auto *versionSelect = dialog->findChild<QComboBox *>(QStringLiteral("instanceVersionCombo"));
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        if (!nameEdit || !versionSelect || !buttons) {
            return;
        }
        nameEdit->setText(QStringLiteral("Mi instancia"));
        versionSelect->setCurrentText(QStringLiteral("1.20.1"));
        buttons->button(QDialogButtonBox::Ok)->click();
        dialogHandled = true;
    });
    newInstanceButton->click();

    QVERIFY(dialogHandled);
    QCOMPARE(instanceCombo->count(), 1);
    QCOMPARE(instanceCombo->currentText(), QStringLiteral("Mi instancia"));
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));
    QVERIFY(playButton->isEnabled());
    QVERIFY(QDir(QDir(temp.path()).filePath(QStringLiteral("instances/Mi instancia/.minecraft"))).exists());
    QVERIFY(QDir(QDir(temp.path()).filePath(QStringLiteral("instances/Mi instancia/natives"))).exists());
    QVERIFY(logView->toPlainText().contains(QStringLiteral("Instancia Mi instancia creada.")));
    const QList<Instance> instances = discoverInstances(temp.path());
    QCOMPARE(instances.size(), 1);
    QCOMPARE(instances.at(0).versionId, QStringLiteral("1.20.1"));
}

void MainWindowTest::changesInstanceVersion()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(prepareGameRoot(temp.path()));
    const QDir root(temp.path());
    const QString secondVersionPath = root.filePath(QStringLiteral("versions/1.21.11/1.21.11.json"));
    QDir().mkpath(QFileInfo(secondVersionPath).absolutePath());
    QVERIFY(QFile::copy(QStringLiteral(MODTAKER_FIXTURES_DIR "/mojang/1.21.11.json"), secondVersionPath));

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = root.filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *versionCombo = window.findChild<QComboBox *>(QStringLiteral("versionCombo"));
    QVERIFY(dataDirEdit && versionCombo);

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(versionCombo->count(), 2);
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.20.1"));

    versionCombo->setCurrentText(QStringLiteral("1.21.11"));
    QCOMPARE(discoverInstances(temp.path()).at(0).versionId, QStringLiteral("1.21.11"));
    QCOMPARE(versionCombo->currentText(), QStringLiteral("1.21.11"));

    const QString configPath = root.filePath(QStringLiteral("instances/default/instance.json"));
    auto json = parseJsonObject([&configPath]() {
        QFile file(configPath);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }());
    QVERIFY(json.isOk());
    QCOMPARE(json.value().value(QStringLiteral("versionId")).toString(), QStringLiteral("1.21.11"));

    versionCombo->setCurrentText(QStringLiteral("1.20.1"));
    QCOMPARE(discoverInstances(temp.path()).at(0).versionId, QStringLiteral("1.20.1"));
}

void MainWindowTest::deletesInstanceWithConfirmation()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(prepareGameRoot(temp.path()));
    const QDir root(temp.path());
    const QString savePath = root.filePath(QStringLiteral("instances/default/.minecraft/saves/world/level.dat"));
    touchFile(savePath);
    QVERIFY(QFileInfo::exists(savePath));

    TestHttpServer server;
    QVERIFY(server.isValid());
    const QString settingsPath = root.filePath(QStringLiteral("settings.ini"));
    MainWindow window(nullptr, optionsWithMinimalManifest(server), settingsPath);
    auto *dataDirEdit = window.findChild<QLineEdit *>(QStringLiteral("dataDirEdit"));
    auto *instanceCombo = window.findChild<QComboBox *>(QStringLiteral("instanceCombo"));
    auto *deleteButton = window.findChild<QPushButton *>(QStringLiteral("deleteInstanceButton"));
    auto *playButton = window.findChild<QPushButton *>(QStringLiteral("playButton"));
    auto *logView = window.findChild<QPlainTextEdit *>(QStringLiteral("logView"));
    QVERIFY(dataDirEdit && instanceCombo && deleteButton && playButton && logView);

    dataDirEdit->setText(temp.path());
    QMetaObject::invokeMethod(dataDirEdit, "editingFinished", Qt::DirectConnection);
    QCOMPARE(instanceCombo->currentText(), QStringLiteral("default"));
    QVERIFY(playButton->isEnabled());

    bool confirmed = false;
    QTimer::singleShot(0, [&confirmed]() {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            return;
        }
        if (auto *yes = box->button(QMessageBox::Yes)) {
            yes->click();
            confirmed = true;
        }
    });
    deleteButton->click();

    QVERIFY(confirmed);
    QCOMPARE(instanceCombo->count(), 0);
    QVERIFY(!playButton->isEnabled());
    QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("instances/default"))));
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"))));
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar"))));
    QVERIFY(logView->toPlainText().contains(QStringLiteral("Instancia default eliminada.")));
}

QTEST_MAIN(MainWindowTest)

#include "tst_main_window.moc"
