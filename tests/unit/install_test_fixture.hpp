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
                           QJsonObject{{QStringLiteral("game"),
                                        QJsonArray{QStringLiteral("--username"),
                                                   QStringLiteral("${auth_player_name}")}},
                                       {QStringLiteral("jvm"), QJsonArray{QStringLiteral("-Dbase.test=1")}}});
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

struct FakeLoaderFixture {
    bool quilt = false;
    QString loaderVersion;
    QString loaderId;
    QString mainClass;
    QString metaBasePath;
    QUrl metaBaseUrl;
    QString listPath;
    QString profilePath;
    QString asmJarPath;
    QString asmSha1Path;
    QString demoJarPath;
    QByteArray asmJar = QByteArrayLiteral("fake-loader-asm");
    QByteArray demoJar = QByteArrayLiteral("fake-loader-demo");
    QByteArray profileJson;
};

inline FakeLoaderFixture registerFakeLoader(TestHttpServer &server,
                                            bool quilt = false,
                                            const QString &baseVersionId = QStringLiteral("1.20.1"))
{
    FakeLoaderFixture fixture;
    fixture.quilt = quilt;
    fixture.loaderVersion = quilt ? QStringLiteral("0.20.0-beta.9") : QStringLiteral("0.16.10");
    fixture.loaderId = (quilt ? QStringLiteral("quilt-loader-") : QStringLiteral("fabric-loader-"))
        + fixture.loaderVersion + QLatin1Char('-') + baseVersionId;
    fixture.mainClass = quilt ? QStringLiteral("org.quiltmc.loader.impl.launch.knot.KnotClient")
                              : QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient");
    fixture.metaBasePath = quilt ? QStringLiteral("/quilt-meta/") : QStringLiteral("/fabric-meta/");
    fixture.metaBaseUrl = server.url(fixture.metaBasePath);
    const QString apiPrefix = quilt ? QStringLiteral("v3/versions/loader/") : QStringLiteral("v2/versions/loader/");
    fixture.listPath = fixture.metaBasePath + apiPrefix + baseVersionId;
    fixture.profilePath = fixture.listPath + QLatin1Char('/') + fixture.loaderVersion + QStringLiteral("/profile/json");

    QJsonArray loaders;
    if (!quilt) {
        loaders.append(QJsonObject{
            {QStringLiteral("loader"),
             QJsonObject{{QStringLiteral("version"), QStringLiteral("9.9.9")},
                         {QStringLiteral("stable"), false}}},
        });
        loaders.append(QJsonObject{
            {QStringLiteral("loader"),
             QJsonObject{{QStringLiteral("version"), fixture.loaderVersion},
                         {QStringLiteral("stable"), true}}},
        });
    } else {
        loaders.append(QJsonObject{
            {QStringLiteral("loader"), QJsonObject{{QStringLiteral("version"), fixture.loaderVersion}}},
        });
    }
    server.addFile(fixture.listPath, QJsonDocument(loaders).toJson(QJsonDocument::Compact));

    const QString mavenPath = fixture.metaBasePath + QStringLiteral("maven/");
    fixture.asmJarPath = mavenPath + QStringLiteral("org/ow2/asm/asm/9.5/asm-9.5.jar");
    fixture.asmSha1Path = fixture.asmJarPath + QStringLiteral(".sha1");
    fixture.demoJarPath = mavenPath + QStringLiteral("com/example/demo/2.0/demo-2.0.jar");
    server.addFile(fixture.asmJarPath, fixture.asmJar);
    server.addFile(fixture.asmSha1Path,
                   TestHttpServer::sha1(fixture.asmJar) + QByteArrayLiteral("\n"));
    server.addFile(fixture.demoJarPath, fixture.demoJar);

    const QString mavenBaseUrl = server.url(mavenPath).toString();
    const QJsonArray libraries{
        QJsonObject{
            {QStringLiteral("name"), QStringLiteral("org.ow2.asm:asm:9.5")},
            {QStringLiteral("url"), mavenBaseUrl},
        },
        QJsonObject{
            {QStringLiteral("name"), QStringLiteral("com.example:demo:2.0")},
            {QStringLiteral("url"), mavenBaseUrl},
            {QStringLiteral("sha1"), QString::fromLatin1(TestHttpServer::sha1(fixture.demoJar))},
            {QStringLiteral("size"), fixture.demoJar.size()},
        },
    };
    const QJsonObject profile{
        {QStringLiteral("id"), fixture.loaderId},
        {QStringLiteral("inheritsFrom"), baseVersionId},
        {QStringLiteral("type"), QStringLiteral("release")},
        {QStringLiteral("mainClass"), fixture.mainClass},
        {QStringLiteral("arguments"),
         QJsonObject{{QStringLiteral("game"), QJsonArray{}},
                     {QStringLiteral("jvm"), QJsonArray{QStringLiteral("-Dloader.test=1")}}}},
        {QStringLiteral("libraries"), libraries},
    };
    fixture.profileJson = QJsonDocument(profile).toJson(QJsonDocument::Compact);
    server.addFile(fixture.profilePath, fixture.profileJson);
    return fixture;
}
