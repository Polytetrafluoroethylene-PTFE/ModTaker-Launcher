// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "launch/native_extractor.hpp"
#include "zip_builder.hpp"

using namespace modtaker;

namespace {

const QString kNativeRelativePath = QStringLiteral("com/example/native/1.0/native-1.0-natives-linux.jar");

bool writeBytes(const QString &path, const QByteArray &data)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(data) == data.size();
}

QByteArray readBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

ResolvedLibraries librariesWithNative()
{
    ResolvedArtifact native;
    native.name = QStringLiteral("com.example:native:1.0:natives-linux");
    native.relativePath = kNativeRelativePath;
    ResolvedLibraries libraries;
    libraries.nativeJars.append(native);
    return libraries;
}

LaunchPaths pathsFor(const QString &root)
{
    LaunchPaths paths;
    paths.gameDirectory = root;
    paths.librariesDirectory = QDir(root).filePath(QStringLiteral("libraries"));
    paths.nativesDirectory = QDir(root).filePath(QStringLiteral("natives/demo"));
    paths.assetsDirectory = QDir(root).filePath(QStringLiteral("assets"));
    paths.versionJar = QDir(root).filePath(QStringLiteral("versions/demo/demo.jar"));
    paths.javaExecutable = QStringLiteral("/jdk/bin/java");
    return paths;
}

Result<bool> extractArchive(const QString &root, const QByteArray &archive)
{
    const LaunchPaths paths = pathsFor(root);
    if (!writeBytes(QDir(paths.librariesDirectory).filePath(kNativeRelativePath), archive)) {
        return Result<bool>::failure(QStringLiteral("test could not write jar"));
    }
    return extractNativeLibraries(librariesWithNative(), paths);
}

} // namespace

class NativeExtractorTest : public QObject
{
    Q_OBJECT

private slots:
    void extractsStoredAndDeflatedEntries();
    void skipsMetaInfAndDirectories();
    void rejectsUnsafeAndCorruptArchives();
    void missingJarFails();
};

void NativeExtractorTest::extractsStoredAndDeflatedEntries()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const QByteArray largeData = QByteArray(4096, 'A') + "tail";
    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("linux/x64/liblwjgl.so"), largeData, true},
        {QByteArrayLiteral("libopenal.so"), QByteArrayLiteral("stored-bytes"), false},
    });

    const LaunchPaths paths = pathsFor(temp.path());
    const QString storedPath = QDir(paths.nativesDirectory).filePath(QStringLiteral("libopenal.so"));
    QVERIFY(writeBytes(storedPath, QByteArrayLiteral("old-content")));

    const auto result = extractArchive(temp.path(), archive);
    QVERIFY2(result.isOk(), qPrintable(result.error()));

    QCOMPARE(readBytes(QDir(paths.nativesDirectory).filePath(QStringLiteral("linux/x64/liblwjgl.so"))), largeData);
    QCOMPARE(readBytes(storedPath), QByteArrayLiteral("stored-bytes"));
}

void NativeExtractorTest::skipsMetaInfAndDirectories()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("META-INF/MANIFEST.MF"), QByteArrayLiteral("Manifest-Version: 1.0\n"), false},
        {QByteArrayLiteral("META-INF/"), QByteArray(), false},
        {QByteArrayLiteral("nested/"), QByteArray(), false},
        {QByteArrayLiteral("nested/libdemo.so"), QByteArrayLiteral("demo"), false},
    });

    const auto result = extractArchive(temp.path(), archive);
    QVERIFY2(result.isOk(), qPrintable(result.error()));

    const QDir natives(pathsFor(temp.path()).nativesDirectory);
    QVERIFY(QFileInfo::exists(natives.filePath(QStringLiteral("nested/libdemo.so"))));
    QVERIFY(QFileInfo(natives.filePath(QStringLiteral("nested"))).isDir());
    QVERIFY(!QFileInfo::exists(natives.filePath(QStringLiteral("META-INF/MANIFEST.MF"))));
}

void NativeExtractorTest::rejectsUnsafeAndCorruptArchives()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir sandbox(temp.path());
    const QString root = sandbox.filePath(QStringLiteral("game"));

    const QList<QByteArray> unsafeArchives = {
        makeZipArchive({{QByteArrayLiteral("../evil.so"), QByteArrayLiteral("x"), false}}),
        makeZipArchive({{QByteArrayLiteral("/tmp/evil.so"), QByteArrayLiteral("x"), false}}),
        makeZipArchive({{QByteArrayLiteral("a/../../evil.so"), QByteArrayLiteral("x"), false}}),
        makeZipArchive({{QByteArrayLiteral("dir\\evil.so"), QByteArrayLiteral("x"), false}}),
        makeZipArchive({{QByteArrayLiteral("a//b.so"), QByteArrayLiteral("x"), false}}),
    };
    for (const QByteArray &archive : unsafeArchives) {
        const auto result = extractArchive(root, archive);
        QVERIFY(!result.isOk());
        QVERIFY(result.error().contains(QStringLiteral("unsafe path")));
    }
    QVERIFY(!QFileInfo::exists(sandbox.filePath(QStringLiteral("evil.so"))));
    QVERIFY(!QFileInfo::exists(QDir(root).filePath(QStringLiteral("evil.so"))));

    const auto corrupted = extractArchive(root, QByteArrayLiteral("not a zip archive"));
    QVERIFY(!corrupted.isOk());

    QByteArray valid = makeZipArchive({{QByteArrayLiteral("libdemo.so"), QByteArrayLiteral("payload-bytes"), false}});
    const qsizetype payloadIndex = valid.indexOf(QByteArrayLiteral("payload-bytes"));
    QVERIFY(payloadIndex >= 0);
    valid[payloadIndex] = 'X';
    const auto badCrc = extractArchive(root, valid);
    QVERIFY(!badCrc.isOk());
    QVERIFY(badCrc.error().contains(QStringLiteral("CRC")));

    QByteArray truncated = makeZipArchive({{QByteArrayLiteral("libdemo.so"), QByteArrayLiteral("payload-bytes"), true}});
    truncated.chop(12);
    const auto truncatedResult = extractArchive(root, truncated);
    QVERIFY(!truncatedResult.isOk());
}

void NativeExtractorTest::missingJarFails()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto result = extractNativeLibraries(librariesWithNative(), pathsFor(temp.path()));
    QVERIFY(!result.isOk());
    QVERIFY(result.error().contains(QStringLiteral("Cannot open native jar")));

    ResolvedLibraries empty;
    const auto noop = extractNativeLibraries(empty, pathsFor(temp.path()));
    QVERIFY(noop.isOk());
}

QTEST_GUILESS_MAIN(NativeExtractorTest)

#include "tst_native_extractor.moc"
