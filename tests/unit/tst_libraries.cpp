// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include "fixture_utils.hpp"
#include "meta/library_resolver.hpp"
#include "meta/maven_coordinate.hpp"
#include "meta/version_info.hpp"

using namespace modtaker;

namespace {

Environment makeEnvironment(const QString &osName, const QString &arch = QStringLiteral("x86_64"))
{
    Environment environment;
    environment.osName = osName;
    environment.osVersion = QStringLiteral("10.0.19045");
    environment.arch = arch;
    return environment;
}

Result<VersionInfo> loadVersion(const QString &fixtureName)
{
    auto root = testutil::loadFixture(QStringLiteral("mojang/") + fixtureName);
    if (!root) {
        return Result<VersionInfo>::failure(root.error());
    }
    return VersionInfo::fromJson(root.value());
}

const ResolvedArtifact *findArtifact(const QList<ResolvedArtifact> &artifacts, const QString &name)
{
    for (const ResolvedArtifact &artifact : artifacts) {
        if (artifact.name == name) {
            return &artifact;
        }
    }
    return nullptr;
}

ArtifactInfo makeArtifact(const QString &path, const QString &tag)
{
    ArtifactInfo artifact;
    artifact.path = path;
    artifact.url = QStringLiteral("https://example.invalid/") + tag;
    artifact.sha1 = QStringLiteral("sha1-") + tag;
    artifact.size = 10;
    return artifact;
}

QList<Rule> allowExceptOs(const QString &osName)
{
    Rule allowAll;
    allowAll.allow = true;

    Rule disallow;
    disallow.allow = false;
    OsRule os;
    os.name = osName;
    disallow.os = os;
    return {allowAll, disallow};
}

} // namespace

class LibrariesTest : public QObject
{
    Q_OBJECT

private slots:
    void mavenCoordinateBuildsRelativePath();
    void resolves1201OnLinux();
    void resolves1182OnLinux();
    void resolves1710OnLinux();
    void resolves1122OnLinux();
    void resolves2641OnLinux();
    void resolves12111OnWindows();
    void resolves12111OnMacos();
    void legacyNativesUseArchAndStayOffClasspath();
    void missingNativeClassifierFails();
    void disallowedLibraryIsSkipped();
    void artifactPathTraversalIsRejected();
    void mavenFallbackWhenArtifactPathIsMissing();
    void resolvesMavenLibraryWithoutDownloads();
};

void LibrariesTest::mavenCoordinateBuildsRelativePath()
{
    const auto basic = MavenCoordinate::parse(QStringLiteral("org.lwjgl:lwjgl:3.3.1"));
    QVERIFY(basic.isOk());
    QCOMPARE(basic.value().relativePath(), QStringLiteral("org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1.jar"));

    const auto classified = MavenCoordinate::parse(QStringLiteral("org.lwjgl:lwjgl:3.3.1:natives-linux"));
    QVERIFY(classified.isOk());
    QCOMPARE(classified.value().classifier, QStringLiteral("natives-linux"));
    QCOMPARE(classified.value().relativePath(),
             QStringLiteral("org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1-natives-linux.jar"));

    const auto zipped = MavenCoordinate::parse(QStringLiteral("com.example:lib:1.0:all@zip"));
    QVERIFY(zipped.isOk());
    QCOMPARE(zipped.value().extension, QStringLiteral("zip"));
    QCOMPARE(zipped.value().relativePath(), QStringLiteral("com/example/lib/1.0/lib-1.0-all.zip"));

    QVERIFY(!MavenCoordinate::parse(QStringLiteral("a:b")).isOk());
    QVERIFY(!MavenCoordinate::parse(QStringLiteral("a:b:c:")).isOk());
    QVERIFY(!MavenCoordinate::parse(QStringLiteral("a:b:c@")).isOk());
}

void LibrariesTest::resolves1201OnLinux()
{
    const auto version = loadVersion(QStringLiteral("1.20.1.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 52);
    QVERIFY(libraries.nativeJars.isEmpty());

    const ResolvedArtifact *nativeLinux = findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl:3.3.1:natives-linux"));
    QVERIFY(nativeLinux != nullptr);
    QCOMPARE(nativeLinux->relativePath, QStringLiteral("org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1-natives-linux.jar"));

    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("com.github.oshi:oshi-core:6.2.2")) != nullptr);
    for (const ResolvedArtifact &artifact : libraries.classpath) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-windows")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-macos")), qPrintable(artifact.name));
        QVERIFY(!artifact.url.isEmpty());
        QVERIFY(!artifact.sha1.isEmpty());
        QVERIFY(artifact.size > 0);
    }
}

void LibrariesTest::resolves1182OnLinux()
{
    const auto version = loadVersion(QStringLiteral("1.18.2.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 44);
    QCOMPARE(libraries.nativeJars.size(), 8);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("org.lwjgl:lwjgl:3.2.2:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("com.mojang:text2speech:1.12.4:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("org.lwjgl:lwjgl-tinyfd:3.2.2:natives-linux")) != nullptr);

    for (const ResolvedArtifact &artifact : libraries.classpath) {
        QVERIFY2(!artifact.name.contains(QStringLiteral(":natives-")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("java-objc-bridge")), qPrintable(artifact.name));
    }
    for (const ResolvedArtifact &artifact : libraries.nativeJars) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-windows")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-macos")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-osx")), qPrintable(artifact.name));
    }
}

void LibrariesTest::resolves1710OnLinux()
{
    const auto version = loadVersion(QStringLiteral("1.7.10.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 29);
    QCOMPARE(libraries.nativeJars.size(), 2);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("com.mojang:netty:1.8.8")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("org.lwjgl.lwjgl:lwjgl-platform:2.9.1:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("net.java.jinput:jinput-platform:2.0.5:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl.lwjgl:lwjgl-platform:2.9.1")) == nullptr);
    for (const ResolvedArtifact &artifact : libraries.classpath) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("twitch-platform")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral(":natives-")), qPrintable(artifact.name));
        QVERIFY(!artifact.url.isEmpty());
        QVERIFY(!artifact.sha1.isEmpty());
        QVERIFY(artifact.size > 0);
    }
}

void LibrariesTest::resolves1122OnLinux()
{
    const auto version = loadVersion(QStringLiteral("1.12.2.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 33);
    QCOMPARE(libraries.nativeJars.size(), 3);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl.lwjgl:lwjgl-platform:2.9.4-nightly-20150209")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("org.lwjgl.lwjgl:lwjgl-platform:2.9.4-nightly-20150209:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("net.java.jinput:jinput-platform:2.0.5:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.nativeJars, QStringLiteral("com.mojang:text2speech:1.10.3:natives-linux")) != nullptr);
    for (const ResolvedArtifact &artifact : libraries.nativeJars) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-windows")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-osx")), qPrintable(artifact.name));
    }
}

void LibrariesTest::resolves2641OnLinux()
{
    const auto version = loadVersion(QStringLiteral("26.4.1.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 67);
    QVERIFY(libraries.nativeJars.isEmpty());
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("com.mojang:jtracy:1.14.42:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl:3.4.3-mojang:natives-linux")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("at.yawk.lz4:lz4-java:1.12.1-mojang")) != nullptr);

    for (const ResolvedArtifact &artifact : libraries.classpath) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-windows")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-macos")), qPrintable(artifact.name));
    }
}

void LibrariesTest::resolves12111OnWindows()
{
    const auto version = loadVersion(QStringLiteral("1.21.11.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("windows")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 75);
    QVERIFY(libraries.nativeJars.isEmpty());
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("com.mojang:jtracy:1.0.37:natives-windows")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl-glfw:3.3.3:natives-windows-arm64")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl-glfw:3.3.3:natives-windows-x86")) != nullptr);

    for (const ResolvedArtifact &artifact : libraries.classpath) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-linux")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-macos")), qPrintable(artifact.name));
    }
}

void LibrariesTest::resolves12111OnMacos()
{
    const auto version = loadVersion(QStringLiteral("1.21.11.json"));
    QVERIFY2(version.isOk(), qPrintable(version.error()));

    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("osx"), QStringLiteral("arm64")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    const ResolvedLibraries &libraries = resolved.value();

    QCOMPARE(libraries.classpath.size(), 71);
    QVERIFY(libraries.nativeJars.isEmpty());
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl-freetype:3.3.3:natives-macos-patch")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl:3.3.3:natives-macos-arm64")) != nullptr);
    QVERIFY(findArtifact(libraries.classpath, QStringLiteral("org.lwjgl:lwjgl:3.3.3:natives-macos")) != nullptr);

    for (const ResolvedArtifact &artifact : libraries.classpath) {
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-windows")), qPrintable(artifact.name));
        QVERIFY2(!artifact.name.contains(QStringLiteral("natives-linux")), qPrintable(artifact.name));
    }
}

void LibrariesTest::legacyNativesUseArchAndStayOffClasspath()
{
    LibraryInfo library;
    library.name = QStringLiteral("org.example:demo:1.0");
    library.artifact = makeArtifact(QStringLiteral("org/example/demo/1.0/demo-1.0.jar"), QStringLiteral("demo"));
    library.classifiers.insert(QStringLiteral("natives-linux-64"),
                               makeArtifact(QStringLiteral("org/example/demo/1.0/demo-1.0-natives-linux-64.jar"),
                                            QStringLiteral("linux64")));
    library.classifiers.insert(QStringLiteral("natives-linux-32"),
                               makeArtifact(QStringLiteral("org/example/demo/1.0/demo-1.0-natives-linux-32.jar"),
                                            QStringLiteral("linux32")));
    library.natives.insert(QStringLiteral("linux"), QStringLiteral("natives-linux-${arch}"));

    const auto on64Bit = resolveLibraries({library}, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86_64")));
    QVERIFY2(on64Bit.isOk(), qPrintable(on64Bit.error()));
    QCOMPARE(on64Bit.value().classpath.size(), 1);
    QCOMPARE(on64Bit.value().nativeJars.size(), 1);
    QCOMPARE(on64Bit.value().nativeJars.first().name, QStringLiteral("org.example:demo:1.0:natives-linux-64"));
    QCOMPARE(on64Bit.value().nativeJars.first().relativePath,
             QStringLiteral("org/example/demo/1.0/demo-1.0-natives-linux-64.jar"));

    const auto on32Bit = resolveLibraries({library}, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86")));
    QVERIFY2(on32Bit.isOk(), qPrintable(on32Bit.error()));
    QCOMPARE(on32Bit.value().nativeJars.size(), 1);
    QCOMPARE(on32Bit.value().nativeJars.first().name, QStringLiteral("org.example:demo:1.0:natives-linux-32"));

    const auto onWindows = resolveLibraries({library}, makeEnvironment(QStringLiteral("windows")));
    QVERIFY2(onWindows.isOk(), qPrintable(onWindows.error()));
    QCOMPARE(onWindows.value().classpath.size(), 1);
    QVERIFY(onWindows.value().nativeJars.isEmpty());
}

void LibrariesTest::missingNativeClassifierFails()
{
    LibraryInfo library;
    library.name = QStringLiteral("org.example:demo:1.0");
    library.artifact = makeArtifact(QStringLiteral("org/example/demo/1.0/demo-1.0.jar"), QStringLiteral("demo"));
    library.natives.insert(QStringLiteral("linux"), QStringLiteral("natives-linux-${arch}"));

    const auto resolved = resolveLibraries({library}, makeEnvironment(QStringLiteral("linux")));
    QVERIFY(!resolved.isOk());
    QVERIFY(resolved.error().contains(QStringLiteral("natives-linux-64")));
}

void LibrariesTest::disallowedLibraryIsSkipped()
{
    LibraryInfo library;
    library.name = QStringLiteral("org.example:demo:1.0");
    library.artifact = makeArtifact(QStringLiteral("org/example/demo/1.0/demo-1.0.jar"), QStringLiteral("demo"));
    library.rules.append(allowExceptOs(QStringLiteral("linux")));

    const auto onLinux = resolveLibraries({library}, makeEnvironment(QStringLiteral("linux")));
    QVERIFY(onLinux.isOk());
    QVERIFY(onLinux.value().classpath.isEmpty());

    const auto onWindows = resolveLibraries({library}, makeEnvironment(QStringLiteral("windows")));
    QVERIFY(onWindows.isOk());
    QCOMPARE(onWindows.value().classpath.size(), 1);
}

void LibrariesTest::artifactPathTraversalIsRejected()
{
    LibraryInfo relative;
    relative.name = QStringLiteral("org.example:demo:1.0");
    relative.artifact = makeArtifact(QStringLiteral("../evil.jar"), QStringLiteral("evil"));

    const auto traversal = resolveLibraries({relative}, makeEnvironment(QStringLiteral("linux")));
    QVERIFY(!traversal.isOk());
    QVERIFY(traversal.error().contains(QStringLiteral("..")));

    LibraryInfo absolute;
    absolute.name = QStringLiteral("org.example:demo:1.0");
    absolute.artifact = makeArtifact(QStringLiteral("/tmp/evil.jar"), QStringLiteral("evil"));

    const auto absoluteResult = resolveLibraries({absolute}, makeEnvironment(QStringLiteral("linux")));
    QVERIFY(!absoluteResult.isOk());
    QVERIFY(absoluteResult.error().contains(QStringLiteral("relative")));

    LibraryInfo backslash;
    backslash.name = QStringLiteral("org.example:demo:1.0");
    backslash.artifact = makeArtifact(QStringLiteral("..\\..\\evil.jar"), QStringLiteral("evil"));

    const auto backslashResult = resolveLibraries({backslash}, makeEnvironment(QStringLiteral("windows")));
    QVERIFY(!backslashResult.isOk());
    QVERIFY(backslashResult.error().contains(QStringLiteral("relative")));

    LibraryInfo driveLetter;
    driveLetter.name = QStringLiteral("org.example:demo:1.0");
    driveLetter.artifact = makeArtifact(QStringLiteral("C:/evil.jar"), QStringLiteral("evil"));

    const auto driveLetterResult = resolveLibraries({driveLetter}, makeEnvironment(QStringLiteral("windows")));
    QVERIFY(!driveLetterResult.isOk());

    LibraryInfo dotComponent;
    dotComponent.name = QStringLiteral("org.example:demo:1.0");
    dotComponent.artifact = makeArtifact(QStringLiteral("org/./evil.jar"), QStringLiteral("evil"));

    const auto dotComponentResult = resolveLibraries({dotComponent}, makeEnvironment(QStringLiteral("linux")));
    QVERIFY(!dotComponentResult.isOk());
    QVERIFY(dotComponentResult.error().contains(QStringLiteral("invalid component")));
}

void LibrariesTest::mavenFallbackWhenArtifactPathIsMissing()
{
    LibraryInfo library;
    library.name = QStringLiteral("org.example:demo:2.0");
    library.artifact = makeArtifact(QString(), QStringLiteral("demo"));
    library.classifiers.insert(QStringLiteral("natives-linux-64"), makeArtifact(QString(), QStringLiteral("linux64")));
    library.natives.insert(QStringLiteral("linux"), QStringLiteral("natives-linux-${arch}"));

    const auto resolved = resolveLibraries({library}, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    QCOMPARE(resolved.value().classpath.first().relativePath,
             QStringLiteral("org/example/demo/2.0/demo-2.0.jar"));
    QCOMPARE(resolved.value().nativeJars.first().relativePath,
             QStringLiteral("org/example/demo/2.0/demo-2.0-natives-linux-64.jar"));
}

void LibrariesTest::resolvesMavenLibraryWithoutDownloads()
{
    const QString sha1 = QStringLiteral("0123456789abcdef0123456789abcdef01234567");
    const QJsonObject root{
        {QStringLiteral("id"), QStringLiteral("loader-test")},
        {QStringLiteral("type"), QStringLiteral("release")},
        {QStringLiteral("mainClass"), QStringLiteral("com.example.Main")},
        {QStringLiteral("assets"), QStringLiteral("test")},
        {QStringLiteral("assetIndex"),
         QJsonObject{{QStringLiteral("id"), QStringLiteral("test")},
                     {QStringLiteral("url"), QStringLiteral("https://example.invalid/index.json")},
                     {QStringLiteral("sha1"), sha1},
                     {QStringLiteral("size"), 1}}},
        {QStringLiteral("downloads"),
         QJsonObject{{QStringLiteral("client"),
                      QJsonObject{{QStringLiteral("url"), QStringLiteral("https://example.invalid/client.jar")},
                                  {QStringLiteral("sha1"), sha1},
                                  {QStringLiteral("size"), 1}}}}},
        {QStringLiteral("javaVersion"), QJsonObject{{QStringLiteral("majorVersion"), 17}}},
        {QStringLiteral("libraries"),
         QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("org.ow2.asm:asm:9.5")},
                                {QStringLiteral("url"), QStringLiteral("https://maven.example/")},
                                {QStringLiteral("sha1"), sha1}}}},
        {QStringLiteral("arguments"),
         QJsonObject{{QStringLiteral("game"), QJsonArray{}}, {QStringLiteral("jvm"), QJsonArray{}}}},
    };

    const auto version = VersionInfo::fromJson(root);
    QVERIFY2(version.isOk(), qPrintable(version.error()));
    const auto resolved = resolveLibraries(version.value().libraries, makeEnvironment(QStringLiteral("linux")));
    QVERIFY2(resolved.isOk(), qPrintable(resolved.error()));
    QCOMPARE(resolved.value().classpath.size(), 1);
    const ResolvedArtifact &artifact = resolved.value().classpath.first();
    QCOMPARE(artifact.name, QStringLiteral("org.ow2.asm:asm:9.5"));
    QCOMPARE(artifact.relativePath, QStringLiteral("org/ow2/asm/asm/9.5/asm-9.5.jar"));
    QCOMPARE(artifact.url, QStringLiteral("https://maven.example/org/ow2/asm/asm/9.5/asm-9.5.jar"));
    QCOMPARE(artifact.sha1, sha1);
    QCOMPARE(artifact.size, qint64(-1));
}

QTEST_GUILESS_MAIN(LibrariesTest)

#include "tst_libraries.moc"
