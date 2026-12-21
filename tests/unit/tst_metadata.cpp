// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QJsonArray>
#include <algorithm>
#include "fixture_utils.hpp"
#include "meta/version_info.hpp"
#include "meta/version_manifest.hpp"

using namespace modtaker;

namespace {

QJsonObject loadVersionObject(const QString &name)
{
    auto fixture = testutil::loadFixture(QStringLiteral("mojang/") + name);
    if (!fixture) {
        qWarning() << fixture.error();
        return {};
    }
    return fixture.value();
}

} // namespace

class MetadataTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesManifest();
    void rejectsInvalidManifest();
    void rejectsUnsafeAssetIndexId();
    void parses1201Version();
    void parses1182Version();
    void parses12111Version();
    void parses2641Version();
    void parses1710Version();
    void parses1122Version();
    void rejectsVersionWithoutArguments();
    void rejectsInvalidLegacyArguments();
    void rejectsMalformedLibrary();
    void parsesMavenLibraries();
    void rejectsInvalidJson();
};

void MetadataTest::parsesManifest()
{
    const auto root = testutil::loadFixture(QStringLiteral("mojang/version_manifest_v2.json"));
    QVERIFY2(root.isOk(), qPrintable(root.error()));

    const auto manifest = VersionManifest::fromJson(root.value());
    QVERIFY2(manifest.isOk(), qPrintable(manifest.error()));

    QCOMPARE(manifest.value().latestRelease, QStringLiteral("26.4.1"));
    QCOMPARE(manifest.value().latestSnapshot, QStringLiteral("26.4.1"));
    QCOMPARE(manifest.value().versions.size(), 936);

    const auto it = std::find_if(manifest.value().versions.cbegin(), manifest.value().versions.cend(),
                                 [](const VersionEntry &entry) { return entry.id == QStringLiteral("1.20.1"); });
    QVERIFY(it != manifest.value().versions.cend());
    QCOMPARE(it->type, QStringLiteral("release"));
    QCOMPARE(it->sha1, QStringLiteral("7d22ec1fc932b4fcd0606ad7d076e47c31bb98c9"));
    QVERIFY(it->url.endsWith(QStringLiteral("/7d22ec1fc932b4fcd0606ad7d076e47c31bb98c9/1.20.1.json")));
}

void MetadataTest::rejectsInvalidManifest()
{
    auto missingLatest = VersionManifest::fromJson(QJsonObject{});
    QVERIFY(!missingLatest.isOk());
    QVERIFY(missingLatest.error().contains(QStringLiteral("latest")));

    const QJsonObject root = loadVersionObject(QStringLiteral("version_manifest_v2.json"));
    QVERIFY(!root.isEmpty());

    QJsonObject broken = root;
    QJsonArray versions = broken.value(QStringLiteral("versions")).toArray();
    QJsonObject first = versions.at(0).toObject();
    first.remove(QStringLiteral("url"));
    versions.replace(0, first);
    broken.insert(QStringLiteral("versions"), versions);

    const auto result = VersionManifest::fromJson(broken);
    QVERIFY(!result.isOk());
    QVERIFY(result.error().contains(QStringLiteral("versions[0].url")));

    QJsonObject unsafeId = root;
    QJsonArray unsafeVersions = unsafeId.value(QStringLiteral("versions")).toArray();
    QJsonObject unsafeEntry = unsafeVersions.at(0).toObject();
    unsafeEntry.insert(QStringLiteral("id"), QStringLiteral("../evil"));
    unsafeVersions.replace(0, unsafeEntry);
    unsafeId.insert(QStringLiteral("versions"), unsafeVersions);

    const auto unsafeResult = VersionManifest::fromJson(unsafeId);
    QVERIFY(!unsafeResult.isOk());
    QVERIFY(unsafeResult.error().contains(QStringLiteral("safe path component")));
}

void MetadataTest::rejectsUnsafeAssetIndexId()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("1.20.1.json"));
    QVERIFY(!root.isEmpty());

    QJsonObject broken = root;
    QJsonObject assetIndex = broken.value(QStringLiteral("assetIndex")).toObject();
    assetIndex.insert(QStringLiteral("id"), QStringLiteral("../../evil"));
    broken.insert(QStringLiteral("assetIndex"), assetIndex);

    const auto result = VersionInfo::fromJson(broken);
    QVERIFY(!result.isOk());
    QVERIFY(result.error().contains(QStringLiteral("safe path component")));
}

void MetadataTest::parses1201Version()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("1.20.1.json"));
    QVERIFY(!root.isEmpty());

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &info = version.value();

    QCOMPARE(info.id, QStringLiteral("1.20.1"));
    QCOMPARE(info.type, QStringLiteral("release"));
    QCOMPARE(info.mainClass, QStringLiteral("net.minecraft.client.main.Main"));
    QCOMPARE(info.assets, QStringLiteral("5"));
    QCOMPARE(info.assetIndex.id, QStringLiteral("5"));
    QCOMPARE(info.assetIndex.sha1, QStringLiteral("ef481936bccc3dc35f79e95357c2e5d8ea968935"));
    QCOMPARE(info.assetIndex.size, qint64(413267));
    QCOMPARE(info.assetIndex.totalSize, qint64(654743154));
    QCOMPARE(info.client.sha1, QStringLiteral("0c3ec587af28e5a785c0b4a7b8a30f9a8f78f838"));
    QCOMPARE(info.client.size, qint64(23028853));
    QCOMPARE(info.javaVersion.majorVersion, 17);
    QCOMPARE(info.javaVersion.component, QStringLiteral("java-runtime-gamma"));
    QCOMPARE(info.libraries.size(), 88);
    QCOMPARE(info.arguments.jvm.size(), 11);
    QCOMPARE(info.arguments.game.size(), 28);

    const auto &firstLibrary = info.libraries.first();
    QCOMPARE(firstLibrary.name, QStringLiteral("ca.weblite:java-objc-bridge:1.1"));
    QVERIFY(firstLibrary.artifact.has_value());
    QCOMPARE(firstLibrary.artifact->path, QStringLiteral("ca/weblite/java-objc-bridge/1.1/java-objc-bridge-1.1.jar"));
    QCOMPARE(firstLibrary.rules.size(), 1);
    QVERIFY(firstLibrary.rules.first().os.has_value());
    QCOMPARE(firstLibrary.rules.first().os->name, QStringLiteral("osx"));

    const auto &firstGame = info.arguments.game.at(0);
    const auto &secondGame = info.arguments.game.at(1);
    QVERIFY(firstGame.rules.isEmpty());
    QCOMPARE(firstGame.values, QStringList{QStringLiteral("--username")});
    QVERIFY(secondGame.rules.isEmpty());
    QCOMPARE(secondGame.values, QStringList{QStringLiteral("${auth_player_name}")});
}

void MetadataTest::parses1182Version()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("1.18.2.json"));
    QVERIFY(!root.isEmpty());

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &info = version.value();

    QCOMPARE(info.id, QStringLiteral("1.18.2"));
    QCOMPARE(info.type, QStringLiteral("release"));
    QCOMPARE(info.assets, QStringLiteral("1.18"));
    QCOMPARE(info.assetIndex.id, QStringLiteral("1.18"));
    QCOMPARE(info.assetIndex.sha1, QStringLiteral("d31a2e85ae149dd1b1a7070b22cb8887892fda6c"));
    QCOMPARE(info.assetIndex.size, qint64(348724));
    QCOMPARE(info.assetIndex.totalSize, qint64(468892705));
    QCOMPARE(info.client.sha1, QStringLiteral("2e9a3e3107cca00d6bc9c97bf7d149cae163ef21"));
    QCOMPARE(info.client.size, qint64(20259661));
    QCOMPARE(info.javaVersion.majorVersion, 17);
    QCOMPARE(info.javaVersion.component, QStringLiteral("java-runtime-beta"));
    QCOMPARE(info.libraries.size(), 60);
    QCOMPARE(info.arguments.jvm.size(), 9);
    QCOMPARE(info.arguments.game.size(), 24);
    QCOMPARE(info.libraries.first().name, QStringLiteral("com.mojang:logging:1.0.0"));
    QVERIFY(info.libraries.first().artifact.has_value());
    QCOMPARE(info.libraries.first().artifact->size, qint64(15343));

    const auto nativeLibrary = std::find_if(info.libraries.cbegin(), info.libraries.cend(), [](const LibraryInfo &library) {
        return library.name == QStringLiteral("org.lwjgl:lwjgl:3.2.2") && !library.natives.isEmpty();
    });
    QVERIFY(nativeLibrary != info.libraries.cend());
    QVERIFY(nativeLibrary->natives.contains(QStringLiteral("linux")));
    QCOMPARE(nativeLibrary->natives.value(QStringLiteral("linux")), QStringLiteral("natives-linux"));
    QVERIFY(nativeLibrary->classifiers.contains(QStringLiteral("natives-linux")));
}

void MetadataTest::parses12111Version()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("1.21.11.json"));
    QVERIFY(!root.isEmpty());

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &info = version.value();

    QCOMPARE(info.id, QStringLiteral("1.21.11"));
    QCOMPARE(info.javaVersion.majorVersion, 21);
    QCOMPARE(info.javaVersion.component, QStringLiteral("java-runtime-delta"));
    QCOMPARE(info.assetIndex.id, QStringLiteral("29"));
    QCOMPARE(info.libraries.size(), 107);
    QCOMPARE(info.arguments.jvm.size(), 11);
    QCOMPARE(info.arguments.game.size(), 26);
    QCOMPARE(info.libraries.first().name, QStringLiteral("at.yawk.lz4:lz4-java:1.8.1"));
    QVERIFY(info.libraries.first().artifact.has_value());
    QCOMPARE(info.libraries.first().artifact->size, qint64(683071));
}

void MetadataTest::parses2641Version()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("26.4.1.json"));
    QVERIFY(!root.isEmpty());

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &info = version.value();

    QCOMPARE(info.id, QStringLiteral("26.4.1"));
    QCOMPARE(info.type, QStringLiteral("release"));
    QCOMPARE(info.assets, QStringLiteral("36"));
    QCOMPARE(info.assetIndex.id, QStringLiteral("36"));
    QCOMPARE(info.assetIndex.sha1, QStringLiteral("0ce67b61b37acccf33b9851b92095c2b8343f9a9"));
    QCOMPARE(info.assetIndex.size, qint64(626816));
    QCOMPARE(info.assetIndex.totalSize, qint64(485393412));
    QCOMPARE(info.client.sha1, QStringLiteral("c51ee711a01fe08367403248f57ab6be85b372ac"));
    QCOMPARE(info.client.size, qint64(42629497));
    QCOMPARE(info.javaVersion.majorVersion, 25);
    QCOMPARE(info.javaVersion.component, QStringLiteral("java-runtime-epsilon"));
    QCOMPARE(info.libraries.size(), 115);
    QCOMPARE(info.arguments.jvm.size(), 15);
    QCOMPARE(info.arguments.game.size(), 26);
    QCOMPARE(info.libraries.first().name, QStringLiteral("at.yawk.lz4:lz4-java:1.12.1-mojang"));
    QVERIFY(info.libraries.first().artifact.has_value());
    QCOMPARE(info.libraries.first().artifact->size, qint64(911015));
    QCOMPARE(info.arguments.jvm.at(3).values, QStringList{QStringLiteral("-XX:StackShadowPages=32")});
    QCOMPARE(info.arguments.jvm.at(4).values, QStringList{QStringLiteral("--enable-native-access=ALL-UNNAMED")});
    QVERIFY(info.arguments.game.at(20).rules.first().features.contains(QStringLiteral("is_demo_user")));
}

void MetadataTest::parses1710Version()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("1.7.10.json"));
    QVERIFY(!root.isEmpty());

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &info = version.value();

    QCOMPARE(info.id, QStringLiteral("1.7.10"));
    QCOMPARE(info.type, QStringLiteral("release"));
    QCOMPARE(info.mainClass, QStringLiteral("net.minecraft.client.main.Main"));
    QCOMPARE(info.assets, QStringLiteral("1.7.10"));
    QCOMPARE(info.assetIndex.id, QStringLiteral("1.7.10"));
    QCOMPARE(info.assetIndex.sha1, QStringLiteral("1863782e33ce7b584fc45b037325a1964e095d3e"));
    QCOMPARE(info.client.sha1, QStringLiteral("e80d9b3bf5085002218d4be59e668bac718abbc6"));
    QCOMPARE(info.javaVersion.majorVersion, 8);
    QCOMPARE(info.javaVersion.component, QStringLiteral("jre-legacy"));
    QCOMPARE(info.libraries.size(), 33);
    QVERIFY(info.arguments.jvm.isEmpty());
    QCOMPARE(info.arguments.game.size(), 1);

    const QStringList expectedGameArgs = {
        QStringLiteral("--username"), QStringLiteral("${auth_player_name}"),
        QStringLiteral("--version"), QStringLiteral("${version_name}"),
        QStringLiteral("--gameDir"), QStringLiteral("${game_directory}"),
        QStringLiteral("--assetsDir"), QStringLiteral("${assets_root}"),
        QStringLiteral("--assetIndex"), QStringLiteral("${assets_index_name}"),
        QStringLiteral("--uuid"), QStringLiteral("${auth_uuid}"),
        QStringLiteral("--accessToken"), QStringLiteral("${auth_access_token}"),
        QStringLiteral("--userProperties"), QStringLiteral("${user_properties}"),
        QStringLiteral("--userType"), QStringLiteral("${user_type}"),
    };
    QCOMPARE(info.arguments.game.first().values, expectedGameArgs);

    const auto nativeLibrary = std::find_if(info.libraries.cbegin(), info.libraries.cend(), [](const LibraryInfo &library) {
        return library.name == QStringLiteral("org.lwjgl.lwjgl:lwjgl-platform:2.9.1");
    });
    QVERIFY(nativeLibrary != info.libraries.cend());
    QVERIFY(!nativeLibrary->artifact.has_value());
    QVERIFY(nativeLibrary->classifiers.contains(QStringLiteral("natives-linux")));
}

void MetadataTest::parses1122Version()
{
    const QJsonObject root = loadVersionObject(QStringLiteral("1.12.2.json"));
    QVERIFY(!root.isEmpty());

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const VersionInfo &info = version.value();

    QCOMPARE(info.id, QStringLiteral("1.12.2"));
    QCOMPARE(info.assetIndex.id, QStringLiteral("1.12"));
    QCOMPARE(info.javaVersion.majorVersion, 8);
    QCOMPARE(info.libraries.size(), 39);
    QVERIFY(info.arguments.jvm.isEmpty());
    QCOMPARE(info.arguments.game.size(), 1);
    const QStringList gameValues = info.arguments.game.first().values;
    QVERIFY(gameValues.contains(QStringLiteral("--userType")));
    QVERIFY(gameValues.contains(QStringLiteral("${version_type}")));
}

void MetadataTest::rejectsVersionWithoutArguments()
{
    QJsonObject root = loadVersionObject(QStringLiteral("1.20.1.json"));
    QVERIFY(!root.isEmpty());
    root.remove(QStringLiteral("arguments"));

    const auto version = VersionInfo::fromJson(root);
    QVERIFY(!version.isOk());
    QVERIFY(version.error().contains(QStringLiteral("arguments")));

    QJsonObject legacy = loadVersionObject(QStringLiteral("1.7.10.json"));
    QVERIFY(!legacy.isEmpty());
    legacy.remove(QStringLiteral("minecraftArguments"));

    const auto legacyVersion = VersionInfo::fromJson(legacy);
    QVERIFY(!legacyVersion.isOk());
    QVERIFY(legacyVersion.error().contains(QStringLiteral("minecraftArguments")));
}

void MetadataTest::rejectsInvalidLegacyArguments()
{
    QJsonObject root = loadVersionObject(QStringLiteral("1.7.10.json"));
    QVERIFY(!root.isEmpty());

    QJsonObject empty = root;
    empty.insert(QStringLiteral("minecraftArguments"), QStringLiteral("   "));
    const auto emptyResult = VersionInfo::fromJson(empty);
    QVERIFY(!emptyResult.isOk());
    QVERIFY(emptyResult.error().contains(QStringLiteral("minecraftArguments")));

    QJsonObject notString = root;
    notString.insert(QStringLiteral("minecraftArguments"), QJsonArray{});
    const auto typeResult = VersionInfo::fromJson(notString);
    QVERIFY(!typeResult.isOk());
    QVERIFY(typeResult.error().contains(QStringLiteral("minecraftArguments")));
}

void MetadataTest::rejectsMalformedLibrary()
{
    QJsonObject root = loadVersionObject(QStringLiteral("1.20.1.json"));
    QVERIFY(!root.isEmpty());

    QJsonArray libraries = root.value(QStringLiteral("libraries")).toArray();
    libraries.replace(0, QJsonObject{{QStringLiteral("name"), QStringLiteral("example:broken:1.0")}});
    root.insert(QStringLiteral("libraries"), libraries);

    const auto version = VersionInfo::fromJson(root);
    QVERIFY(!version.isOk());
    QVERIFY(version.error().contains(QStringLiteral("libraries[0].downloads")));
}

void MetadataTest::parsesMavenLibraries()
{
    QJsonObject root = loadVersionObject(QStringLiteral("1.20.1.json"));
    QVERIFY(!root.isEmpty());

    QJsonArray libraries = root.value(QStringLiteral("libraries")).toArray();
    const QString sha1 = QStringLiteral("0123456789abcdef0123456789abcdef01234567");
    libraries.append(QJsonObject{
        {QStringLiteral("name"), QStringLiteral("org.ow2.asm:asm:9.7.1")},
        {QStringLiteral("url"), QStringLiteral("https://maven.example/")},
        {QStringLiteral("sha1"), sha1},
    });
    libraries.append(QJsonObject{
        {QStringLiteral("name"), QStringLiteral("org.example:lib:1.0")},
        {QStringLiteral("url"), QStringLiteral("https://maven.example/base")},
        {QStringLiteral("sha1"), sha1},
        {QStringLiteral("size"), 42},
    });
    root.insert(QStringLiteral("libraries"), libraries);

    const auto parsed = VersionInfo::fromJson(root);
    QVERIFY2(parsed.isOk(), qPrintable(parsed.error()));
    const auto &parsedLibraries = parsed.value().libraries;
    QCOMPARE(parsedLibraries.size(), libraries.size());

    const LibraryInfo &asmLibrary = parsedLibraries.at(parsedLibraries.size() - 2);
    QVERIFY(asmLibrary.artifact.has_value());
    QCOMPARE(asmLibrary.artifact->path, QStringLiteral("org/ow2/asm/asm/9.7.1/asm-9.7.1.jar"));
    QCOMPARE(asmLibrary.artifact->url,
             QStringLiteral("https://maven.example/org/ow2/asm/asm/9.7.1/asm-9.7.1.jar"));
    QCOMPARE(asmLibrary.artifact->sha1, sha1);
    QCOMPARE(asmLibrary.artifact->size, qint64(-1));

    const LibraryInfo &sizedLibrary = parsedLibraries.last();
    QVERIFY(sizedLibrary.artifact.has_value());
    QCOMPARE(sizedLibrary.artifact->url,
             QStringLiteral("https://maven.example/base/org/example/lib/1.0/lib-1.0.jar"));
    QCOMPARE(sizedLibrary.artifact->size, qint64(42));

    QJsonObject missingSha1{{QStringLiteral("name"), QStringLiteral("org.example:lib:1.0")},
                            {QStringLiteral("url"), QStringLiteral("https://maven.example/")}};
    QJsonArray brokenLibraries{libraries.at(0), missingSha1};
    QJsonObject broken = root;
    broken.insert(QStringLiteral("libraries"), brokenLibraries);
    const auto missingResult = VersionInfo::fromJson(broken);
    QVERIFY(!missingResult.isOk());
    QVERIFY(missingResult.error().contains(QStringLiteral("sha1")));
}

void MetadataTest::rejectsInvalidJson()
{
    const auto malformed = parseJsonObject(QByteArrayLiteral("{\"latest\":"));
    QVERIFY(!malformed.isOk());
    QVERIFY(malformed.error().contains(QStringLiteral("Invalid JSON")));

    const auto notObject = parseJsonObject(QByteArrayLiteral("[]"));
    QVERIFY(!notObject.isOk());
    QVERIFY(notObject.error().contains(QStringLiteral("object")));
}

QTEST_GUILESS_MAIN(MetadataTest)

#include "tst_metadata.moc"
