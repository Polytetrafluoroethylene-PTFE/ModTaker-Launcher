// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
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

ResolvedLibraries librariesWithNative(const QString &sha1 = QString())
{
    ResolvedArtifact native;
    native.name = QStringLiteral("com.example:native:1.0:natives-linux");
    native.relativePath = kNativeRelativePath;
    native.sha1 = sha1;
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
    paths.storeDirectory = QDir(root).filePath(QStringLiteral("store"));
    return paths;
}

QString sha1Of(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
}

QByteArray incompressibleBytes(qsizetype size)
{
    QByteArray data;
    data.resize(size);
    quint32 state = 0x12345678u;
    for (char &byte : data) {
        state = state * 1664525u + 1013904223u;
        byte = static_cast<char>(state >> 24);
    }
    return data;
}

QStringList tempNativeFiles(const QString &nativesDirectory)
{
    return QDir(nativesDirectory).entryList({QStringLiteral(".modtaker-native-*")}, QDir::Files);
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
    void streamsLargeStoredAndDeflatedEntries();
    void rejectsCorruptDeflatedEntryWithoutLeftovers();
    void skipsMetaInfAndDirectories();
    void rejectsUnsafeAndCorruptArchives();
    void missingJarFails();
    void skipsExtractionWhenMarkerMatches();
    void reextractsWhenMarkerIsStale();
    void reextractsWhenExtractedFileIsDeleted();
    void reextractsWhenSymlinkIsBroken();
    void sharesStoredNativesBetweenInstances();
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
    QVERIFY(QFileInfo(storedPath).isSymLink());
    QVERIFY(QFileInfo(storedPath).canonicalFilePath().startsWith(
        QFileInfo(paths.storeDirectory).canonicalFilePath() + QLatin1Char('/')));
}

void NativeExtractorTest::streamsLargeStoredAndDeflatedEntries()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const QByteArray storedData = incompressibleBytes(200 * 1024);
    const QByteArray deflatedData = incompressibleBytes(300 * 1024);
    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("linux/x64/libbig-stored.so"), storedData, false},
        {QByteArrayLiteral("linux/x64/libbig-deflated.so"), deflatedData, true},
    });

    const auto result = extractArchive(temp.path(), archive);
    QVERIFY2(result.isOk(), qPrintable(result.error()));

    const LaunchPaths paths = pathsFor(temp.path());
    const QDir natives(paths.nativesDirectory);
    const QString storedPath = natives.filePath(QStringLiteral("linux/x64/libbig-stored.so"));
    const QString deflatedPath = natives.filePath(QStringLiteral("linux/x64/libbig-deflated.so"));
    QCOMPARE(readBytes(storedPath), storedData);
    QCOMPARE(readBytes(deflatedPath), deflatedData);
    QVERIFY(QFileInfo(storedPath).isSymLink());
    QVERIFY(QFileInfo(deflatedPath).isSymLink());
    QCOMPARE(QFileInfo(storedPath).canonicalFilePath(),
             QFileInfo(QDir(paths.storeDirectory).filePath(
                 sha1Of(storedData).left(2) + QLatin1Char('/') + sha1Of(storedData))).canonicalFilePath());
    QCOMPARE(QFileInfo(deflatedPath).canonicalFilePath(),
             QFileInfo(QDir(paths.storeDirectory).filePath(
                 sha1Of(deflatedData).left(2) + QLatin1Char('/') + sha1Of(deflatedData))).canonicalFilePath());
    QVERIFY(tempNativeFiles(paths.nativesDirectory).isEmpty());

    int storedFiles = 0;
    QDirIterator it(paths.storeDirectory, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        ++storedFiles;
    }
    QCOMPARE(storedFiles, 2);
}

void NativeExtractorTest::rejectsCorruptDeflatedEntryWithoutLeftovers()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray payload = incompressibleBytes(200 * 1024);
    QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("libcorrupt.so"), payload, true},
    });
    const qsizetype payloadStart = archive.indexOf(QByteArrayLiteral("libcorrupt.so"))
        + QByteArrayLiteral("libcorrupt.so").size();
    QVERIFY(payloadStart > 0);
    archive[payloadStart + 100] = static_cast<char>(archive[payloadStart + 100] ^ 0xFF);

    const auto result = extractArchive(temp.path(), archive);
    QVERIFY(!result.isOk());
    const LaunchPaths paths = pathsFor(temp.path());
    QVERIFY(!QFileInfo::exists(QDir(paths.nativesDirectory).filePath(QStringLiteral("libcorrupt.so"))));
    QVERIFY(tempNativeFiles(paths.nativesDirectory).isEmpty());
    QVERIFY(!QFileInfo::exists(QDir(paths.storeDirectory).filePath(
        sha1Of(payload).left(2) + QLatin1Char('/') + sha1Of(payload))));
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

void NativeExtractorTest::skipsExtractionWhenMarkerMatches()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("libdemo.so"), QByteArrayLiteral("first"), false},
    });
    const auto first = extractArchive(temp.path(), archive);
    QVERIFY2(first.isOk(), qPrintable(first.error()));

    const LaunchPaths paths = pathsFor(temp.path());
    const QString nativePath = QDir(paths.nativesDirectory).filePath(QStringLiteral("libdemo.so"));
    QCOMPARE(readBytes(nativePath), QByteArrayLiteral("first"));

    // Without the jar a re-extraction would fail; a matching marker must skip it.
    QVERIFY(QFile::remove(QDir(paths.librariesDirectory).filePath(kNativeRelativePath)));
    const auto second = extractNativeLibraries(librariesWithNative(), paths);
    QVERIFY2(second.isOk(), qPrintable(second.error()));
    QCOMPARE(readBytes(nativePath), QByteArrayLiteral("first"));
}

void NativeExtractorTest::reextractsWhenMarkerIsStale()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray archiveOne = makeZipArchive({
        {QByteArrayLiteral("libdemo.so"), QByteArrayLiteral("one"), false},
    });
    const auto first = extractArchive(temp.path(), archiveOne);
    QVERIFY2(first.isOk(), qPrintable(first.error()));

    const LaunchPaths paths = pathsFor(temp.path());
    const QString nativePath = QDir(paths.nativesDirectory).filePath(QStringLiteral("libdemo.so"));
    QCOMPARE(readBytes(nativePath), QByteArrayLiteral("one"));

    const QByteArray archiveTwo = makeZipArchive({
        {QByteArrayLiteral("libdemo.so"), QByteArrayLiteral("two"), false},
    });
    QVERIFY(writeBytes(QDir(paths.librariesDirectory).filePath(kNativeRelativePath), archiveTwo));
    const auto second = extractNativeLibraries(librariesWithNative(QStringLiteral("new-sha1")), paths);
    QVERIFY2(second.isOk(), qPrintable(second.error()));
    QCOMPARE(readBytes(nativePath), QByteArrayLiteral("two"));
}

void NativeExtractorTest::reextractsWhenExtractedFileIsDeleted()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("libdemo.so"), QByteArrayLiteral("payload"), false},
    });
    const auto first = extractArchive(temp.path(), archive);
    QVERIFY2(first.isOk(), qPrintable(first.error()));

    const LaunchPaths paths = pathsFor(temp.path());
    const QString nativePath = QDir(paths.nativesDirectory).filePath(QStringLiteral("libdemo.so"));
    QVERIFY(QFile::remove(nativePath));

    const auto second = extractNativeLibraries(librariesWithNative(), paths);
    QVERIFY2(second.isOk(), qPrintable(second.error()));
    QCOMPARE(readBytes(nativePath), QByteArrayLiteral("payload"));
}

void NativeExtractorTest::reextractsWhenSymlinkIsBroken()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray payload = QByteArrayLiteral("payload");
    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("libdemo.so"), payload, false},
    });
    const auto first = extractArchive(temp.path(), archive);
    QVERIFY2(first.isOk(), qPrintable(first.error()));

    const LaunchPaths paths = pathsFor(temp.path());
    const QString nativePath = QDir(paths.nativesDirectory).filePath(QStringLiteral("libdemo.so"));
    const QString objectPath = QDir(paths.storeDirectory).filePath(
        sha1Of(payload).left(2) + QLatin1Char('/') + sha1Of(payload));
    QVERIFY(QFileInfo(nativePath).isSymLink());
    QVERIFY(QFile::remove(objectPath));
    QVERIFY(QFileInfo(nativePath).isSymLink());
    QVERIFY(!QFileInfo(nativePath).isFile());

    const auto second = extractNativeLibraries(librariesWithNative(), paths);
    QVERIFY2(second.isOk(), qPrintable(second.error()));
    QCOMPARE(readBytes(nativePath), payload);
    QCOMPARE(readBytes(objectPath), payload);
    QVERIFY(QFileInfo(nativePath).isSymLink());
}

void NativeExtractorTest::sharesStoredNativesBetweenInstances()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QByteArray payload = QByteArrayLiteral("shared-native-payload");
    const QByteArray archive = makeZipArchive({
        {QByteArrayLiteral("libdemo.so"), payload, false},
    });
    const LaunchPaths pathsA = pathsFor(temp.path());
    QVERIFY(writeBytes(QDir(pathsA.librariesDirectory).filePath(kNativeRelativePath), archive));

    LaunchPaths pathsB = pathsA;
    pathsB.nativesDirectory = QDir(temp.path()).filePath(QStringLiteral("instances/two/natives"));
    const ResolvedLibraries libraries = librariesWithNative(sha1Of(archive));

    auto first = extractNativeLibraries(libraries, pathsA);
    auto second = extractNativeLibraries(libraries, pathsB);
    QVERIFY2(first.isOk(), qPrintable(first.error()));
    QVERIFY2(second.isOk(), qPrintable(second.error()));

    const QString nativeA = QDir(pathsA.nativesDirectory).filePath(QStringLiteral("libdemo.so"));
    const QString nativeB = QDir(pathsB.nativesDirectory).filePath(QStringLiteral("libdemo.so"));
    const QString objectPath = QDir(pathsA.storeDirectory).filePath(
        sha1Of(payload).left(2) + QLatin1Char('/') + sha1Of(payload));
    QVERIFY(QFileInfo(nativeA).isSymLink());
    QVERIFY(QFileInfo(nativeB).isSymLink());
    QCOMPARE(QFileInfo(nativeA).canonicalFilePath(), QFileInfo(objectPath).canonicalFilePath());
    QCOMPARE(QFileInfo(nativeB).canonicalFilePath(), QFileInfo(objectPath).canonicalFilePath());
    QCOMPARE(readBytes(nativeA), payload);
    QCOMPARE(readBytes(nativeB), payload);

    int storedFiles = 0;
    QDirIterator it(pathsA.storeDirectory, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        ++storedFiles;
    }
    QCOMPARE(storedFiles, 1);
}

QTEST_GUILESS_MAIN(NativeExtractorTest)

#include "tst_native_extractor.moc"
