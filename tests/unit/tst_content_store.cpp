// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "store/content_store.hpp"

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

using namespace modtaker;

namespace {

QString sha1Of(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

bool writeAll(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(data) == data.size();
}

QString rawLinkTarget(const QString &path)
{
#ifdef Q_OS_UNIX
    char buffer[4096];
    const ssize_t size = ::readlink(QFile::encodeName(path).constData(), buffer, sizeof(buffer) - 1);
    if (size < 0) {
        return {};
    }
    return QString::fromLocal8Bit(QByteArray(buffer, static_cast<qsizetype>(size)));
#else
    Q_UNUSED(path);
    return {};
#endif
}

} // namespace

class ContentStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void storesBytesAndDeduplicates();
    void storesAndMovesFiles();
    void repairsCorruptObject();
    void linksObjectsRelativelyAndShares();
    void refusesToOverwriteWithoutReplace();
    void rejectsInvalidShaAndMismatches();
};

void ContentStoreTest::storesBytesAndDeduplicates()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QByteArray data = QByteArrayLiteral("shared-object-content");
    const QString sha1 = sha1Of(data);

    ContentStore store(root.filePath(QStringLiteral("store")));
    auto stored = store.storeBytes(data, sha1);
    QVERIFY2(stored.isOk(), qPrintable(stored.error()));
    const QString expectedObject = root.filePath(QStringLiteral("store/") + sha1.left(2) + QLatin1Char('/') + sha1);
    QCOMPARE(stored.value(), expectedObject);
    QCOMPARE(readAll(expectedObject), data);
    QVERIFY(store.hasValidObject(sha1));
    QVERIFY(store.hasValidObject(sha1.toUpper()));

    auto again = store.storeBytes(data, sha1);
    QVERIFY(again.isOk());
    QCOMPARE(again.value(), expectedObject);
    QCOMPARE(readAll(expectedObject), data);
}

void ContentStoreTest::storesAndMovesFiles()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QByteArray data = QByteArrayLiteral("source-file-content");
    const QString sha1 = sha1Of(data);
    const QString sourceCopy = root.filePath(QStringLiteral("copy.bin"));
    QVERIFY(writeAll(sourceCopy, data));

    ContentStore store(root.filePath(QStringLiteral("store")));
    auto copied = store.storeFile(sourceCopy, sha1, false);
    QVERIFY2(copied.isOk(), qPrintable(copied.error()));
    QVERIFY(QFileInfo::exists(sourceCopy));
    QCOMPARE(readAll(copied.value()), data);

    const QByteArray movedData = QByteArrayLiteral("moved-file-content");
    const QString movedSha1 = sha1Of(movedData);
    const QString sourceMove = root.filePath(QStringLiteral("move.bin"));
    QVERIFY(writeAll(sourceMove, movedData));
    auto moved = store.storeFile(sourceMove, movedSha1, true);
    QVERIFY2(moved.isOk(), qPrintable(moved.error()));
    QVERIFY(!QFileInfo::exists(sourceMove));
    QCOMPARE(readAll(moved.value()), movedData);
    QVERIFY(store.hasValidObject(movedSha1));

    const QString sourceExisting = root.filePath(QStringLiteral("existing.bin"));
    QVERIFY(writeAll(sourceExisting, movedData));
    auto movedExisting = store.storeFile(sourceExisting, movedSha1, true);
    QVERIFY2(movedExisting.isOk(), qPrintable(movedExisting.error()));
    QVERIFY(!QFileInfo::exists(sourceExisting));
    QCOMPARE(readAll(movedExisting.value()), movedData);
}

void ContentStoreTest::repairsCorruptObject()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QByteArray data = QByteArrayLiteral("good-content");
    const QString sha1 = sha1Of(data);
    ContentStore store(root.filePath(QStringLiteral("store")));

    auto stored = store.storeBytes(data, sha1);
    QVERIFY(stored.isOk());
    QVERIFY(writeAll(stored.value(), QByteArrayLiteral("corrupt")));
    QVERIFY(!store.hasValidObject(sha1));

    const QString source = root.filePath(QStringLiteral("repair.bin"));
    QVERIFY(writeAll(source, data));
    auto repaired = store.storeFile(source, sha1, true);
    QVERIFY2(repaired.isOk(), qPrintable(repaired.error()));
    QVERIFY(store.hasValidObject(sha1));
    QCOMPARE(readAll(repaired.value()), data);
    QVERIFY(!QFileInfo::exists(source));
}

void ContentStoreTest::linksObjectsRelativelyAndShares()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QByteArray data = QByteArrayLiteral("mod-jar-content");
    const QString sha1 = sha1Of(data);
    ContentStore store(root.filePath(QStringLiteral("store")));
    auto stored = store.storeBytes(data, sha1);
    QVERIFY(stored.isOk());

    const QString linkA = root.filePath(QStringLiteral("instances/one/.minecraft/mods/demo.jar"));
    const QString linkB = root.filePath(QStringLiteral("instances/two/.minecraft/mods/demo.jar"));
    auto linkedA = store.linkObject(sha1, linkA);
    auto linkedB = store.linkObject(sha1, linkB);
    QVERIFY2(linkedA.isOk(), qPrintable(linkedA.error()));
    QVERIFY2(linkedB.isOk(), qPrintable(linkedB.error()));

    QVERIFY(QFileInfo(linkA).isSymLink());
    QVERIFY(QFileInfo(linkB).isSymLink());
    QCOMPARE(QFileInfo(linkA).canonicalFilePath(), QFileInfo(stored.value()).canonicalFilePath());
    QCOMPARE(QFileInfo(linkB).canonicalFilePath(), QFileInfo(stored.value()).canonicalFilePath());
    QCOMPARE(readAll(linkA), data);
    QCOMPARE(readAll(linkB), data);
    QVERIFY(QDir::isRelativePath(rawLinkTarget(linkA)));
    QVERIFY(QDir::isRelativePath(rawLinkTarget(linkB)));
}

void ContentStoreTest::refusesToOverwriteWithoutReplace()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QByteArray data = QByteArrayLiteral("store-data");
    const QString sha1 = sha1Of(data);
    ContentStore store(root.filePath(QStringLiteral("store")));
    QVERIFY(store.storeBytes(data, sha1).isOk());

    const QString linkPath = root.filePath(QStringLiteral("existing.bin"));
    QVERIFY(writeAll(linkPath, QByteArrayLiteral("keep-me")));
    auto refused = store.linkObject(sha1, linkPath, false);
    QVERIFY(!refused.isOk());
    QCOMPARE(readAll(linkPath), QByteArrayLiteral("keep-me"));
    QVERIFY(!QFileInfo(linkPath).isSymLink());

    auto replaced = store.linkObject(sha1, linkPath, true);
    QVERIFY2(replaced.isOk(), qPrintable(replaced.error()));
    QVERIFY(QFileInfo(linkPath).isSymLink());
    QCOMPARE(readAll(linkPath), data);
}

void ContentStoreTest::rejectsInvalidShaAndMismatches()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    ContentStore store(root.filePath(QStringLiteral("store")));
    const QByteArray data = QByteArrayLiteral("data");

    QVERIFY(!store.storeBytes(data, QStringLiteral("abc")).isOk());
    QVERIFY(!store.storeBytes(data, QString(40, QLatin1Char('0'))).isOk());
    QVERIFY(!ContentStore::isValidSha1(QStringLiteral("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")));
    QVERIFY(store.objectPath(QStringLiteral("not-a-sha")).isEmpty());
    QVERIFY(!store.linkObject(QStringLiteral("not-a-sha"), root.filePath(QStringLiteral("x"))).isOk());

    const QByteArray other = QByteArrayLiteral("other");
    const QString source = root.filePath(QStringLiteral("wrong.bin"));
    QVERIFY(writeAll(source, other));
    QVERIFY(!store.storeFile(source, sha1Of(data), true).isOk());
    QVERIFY(QFileInfo::exists(source));
    QVERIFY(!store.hasValidObject(sha1Of(data)));
}

QTEST_GUILESS_MAIN(ContentStoreTest)

#include "tst_content_store.moc"
