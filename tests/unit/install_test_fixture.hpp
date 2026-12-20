// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "http_test_server.hpp"
#include "meta/rule.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QUrl>

struct FakeInstallFixture {
    QString versionId = QStringLiteral("1.20.1");
    QString assetIndexId = QStringLiteral("test-assets");
    QString libraryPath = QStringLiteral("com/example/demo/1.0/demo-1.0.jar");
    QString nativePath;
    QByteArray clientJar = QByteArrayLiteral("fake-client-jar");
    QByteArray libraryJar = QByteArrayLiteral("fake-library-jar");
    QByteArray nativeJar = QByteArrayLiteral("fake-native-jar");
    QByteArray assetData1 = QByteArrayLiteral("fake-asset-one");
    QByteArray assetData2 = QByteArrayLiteral("fake-asset-two");
    QByteArray versionJson;
    QByteArray assetIndex;
    QString assetHash1;
    QString assetHash2;
    QUrl manifestUrl;
    QUrl resourcesBaseUrl;
};

inline FakeInstallFixture registerFakeInstall(TestHttpServer &server, bool legacy = false)
{
    FakeInstallFixture fixture;
    if (legacy) {
        fixture.versionId = QStringLiteral("1.7.10");
    }
    fixture.assetHash1 = QString::fromLatin1(TestHttpServer::sha1(fixture.assetData1));
    fixture.assetHash2 = QString::fromLatin1(TestHttpServer::sha1(fixture.assetData2));

    QJsonObject objects;
    objects.insert(QStringLiteral("sounds/a.ogg"),
                   QJsonObject{{QStringLiteral("hash"), fixture.assetHash1},
                               {QStringLiteral("size"), fixture.assetData1.size()}});
    objects.insert(QStringLiteral("sounds/b.ogg"),
                   QJsonObject{{QStringLiteral("hash"), fixture.assetHash1},
                               {QStringLiteral("size"), fixture.assetData1.size()}});
    objects.insert(QStringLiteral("textures/x.png"),
                   QJsonObject{{QStringLiteral("hash"), fixture.assetHash2},
                               {QStringLiteral("size"), fixture.assetData2.size()}});
    fixture.assetIndex = QJsonDocument(QJsonObject{{QStringLiteral("objects"), objects}}).toJson(QJsonDocument::Compact);

    const QJsonObject clientInfo{
        {QStringLiteral("url"), server.url(QStringLiteral("/client.jar")).toString()},
        {QStringLiteral("sha1"), QString::fromLatin1(TestHttpServer::sha1(fixture.clientJar))},
        {QStringLiteral("size"), fixture.clientJar.size()},
    };
    const QJsonObject libraryArtifact{
        {QStringLiteral("path"), fixture.libraryPath},
        {QStringLiteral("url"), server.url(QStringLiteral("/libraries/demo-1.0.jar")).toString()},
        {QStringLiteral("sha1"), QString::fromLatin1(TestHttpServer::sha1(fixture.libraryJar))},
        {QStringLiteral("size"), fixture.libraryJar.size()},
    };
    const QJsonObject library{
        {QStringLiteral("name"), QStringLiteral("com.example:demo:1.0")},
        {QStringLiteral("downloads"), QJsonObject{{QStringLiteral("artifact"), libraryArtifact}}},
    };
    const modtaker::Environment environment = modtaker::Environment::current();
    const QString nativeClassifier = QStringLiteral("natives-") + environment.osName;
    if (legacy) {
        fixture.nativePath = QStringLiteral("com/example/native-demo/1.0/native-demo-1.0-")
            + nativeClassifier + QStringLiteral(".jar");
    }
    QJsonArray libraries{library};
    if (legacy) {
        const QJsonObject nativeArtifact{
            {QStringLiteral("path"), fixture.nativePath},
            {QStringLiteral("url"), server.url(QStringLiteral("/libraries/native.jar")).toString()},
            {QStringLiteral("sha1"), QString::fromLatin1(TestHttpServer::sha1(fixture.nativeJar))},
            {QStringLiteral("size"), fixture.nativeJar.size()},
        };
        const QJsonObject classifiersObject{{nativeClassifier, nativeArtifact}};
        const QJsonObject downloadsObject{{QStringLiteral("classifiers"), classifiersObject}};
        const QJsonObject nativesObject{{environment.osName, nativeClassifier}};
        libraries.append(QJsonObject{
            {QStringLiteral("name"), QStringLiteral("com.example:native-demo:1.0")},
            {QStringLiteral("downloads"), downloadsObject},
            {QStringLiteral("natives"), nativesObject},
        });
    }
    const QJsonObject assetIndexInfo{
        {QStringLiteral("id"), fixture.assetIndexId},
        {QStringLiteral("url"), server.url(QStringLiteral("/assets/index.json")).toString()},
        {QStringLiteral("sha1"), QString::fromLatin1(TestHttpServer::sha1(fixture.assetIndex))},
        {QStringLiteral("size"), fixture.assetIndex.size()},
    };

    QJsonObject versionRoot;
    versionRoot.insert(QStringLiteral("id"), fixture.versionId);
    versionRoot.insert(QStringLiteral("type"), QStringLiteral("release"));
    versionRoot.insert(QStringLiteral("mainClass"), QStringLiteral("com.example.Main"));
    versionRoot.insert(QStringLiteral("assets"), fixture.assetIndexId);
    versionRoot.insert(QStringLiteral("assetIndex"), assetIndexInfo);
    versionRoot.insert(QStringLiteral("downloads"), QJsonObject{{QStringLiteral("client"), clientInfo}});
    versionRoot.insert(QStringLiteral("javaVersion"),
                       QJsonObject{{QStringLiteral("majorVersion"), legacy ? 8 : 17},
                                   {QStringLiteral("component"), QStringLiteral("test")}});
    versionRoot.insert(QStringLiteral("libraries"), libraries);
    if (legacy) {
        versionRoot.insert(QStringLiteral("minecraftArguments"),
                           QStringLiteral("--username ${auth_player_name} --version ${version_name}"));
    } else {
        versionRoot.insert(QStringLiteral("arguments"),
                           QJsonObject{{QStringLiteral("game"), QJsonArray{}}, {QStringLiteral("jvm"), QJsonArray{}}});
    }
    fixture.versionJson = QJsonDocument(versionRoot).toJson(QJsonDocument::Compact);

    const QJsonObject manifestVersion{
        {QStringLiteral("id"), fixture.versionId},
        {QStringLiteral("type"), QStringLiteral("release")},
        {QStringLiteral("url"), server.url(QStringLiteral("/version.json")).toString()},
        {QStringLiteral("sha1"), QString::fromLatin1(TestHttpServer::sha1(fixture.versionJson))},
    };
    QJsonObject manifestRoot;
    manifestRoot.insert(QStringLiteral("latest"),
                        QJsonObject{{QStringLiteral("release"), fixture.versionId},
                                    {QStringLiteral("snapshot"), fixture.versionId}});
    manifestRoot.insert(QStringLiteral("versions"), QJsonArray{manifestVersion});
    const QByteArray manifest = QJsonDocument(manifestRoot).toJson(QJsonDocument::Compact);

    fixture.manifestUrl = server.url(QStringLiteral("/manifest.json"));
    fixture.resourcesBaseUrl = server.url(QStringLiteral("/resources/"));
    server.addFile(QStringLiteral("/manifest.json"), manifest);
    server.addFile(QStringLiteral("/version.json"), fixture.versionJson);
    server.addFile(QStringLiteral("/assets/index.json"), fixture.assetIndex);
    server.addFile(QStringLiteral("/client.jar"), fixture.clientJar);
    server.addFile(QStringLiteral("/libraries/demo-1.0.jar"), fixture.libraryJar);
    if (legacy) {
        server.addFile(QStringLiteral("/libraries/native.jar"), fixture.nativeJar);
    }
    server.addFile(QStringLiteral("/resources/") + fixture.assetHash1.left(2) + QLatin1Char('/') + fixture.assetHash1,
                   fixture.assetData1);
    server.addFile(QStringLiteral("/resources/") + fixture.assetHash2.left(2) + QLatin1Char('/') + fixture.assetHash2,
                   fixture.assetData2);
    return fixture;
}
