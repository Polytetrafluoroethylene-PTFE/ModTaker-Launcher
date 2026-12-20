// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "http_test_server.hpp"
#include "net/download_queue.hpp"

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

DownloadItem makeItem(TestHttpServer &server,
                      const QString &requestPath,
                      const QByteArray &data,
                      const QString &destinationPath)
{
    DownloadItem item;
    item.url = server.url(requestPath);
    item.destinationPath = destinationPath;
    item.sha1 = QString::fromLatin1(TestHttpServer::sha1(data));
    item.size = data.size();
    return item;
}

} // namespace

class DownloadQueueTest : public QObject
{
    Q_OBJECT

private slots:
    void downloadsAndSkipsValidFiles();
    void redownloadsCorruptFile();
    void sha1MismatchFailsAndCleansPartial();
    void http404Fails();
    void cancelStopsDownloadCleansPartialAndAllowsReuse();
    void rejectsInvalidStart();
    void rejectsDuplicateDestinations();
    void cancelDuringVerificationStopsCleanly();
};

void DownloadQueueTest::downloadsAndSkipsValidFiles()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QByteArray dataA = QByteArrayLiteral("alpha-content");
    const QByteArray dataB = QByteArrayLiteral("beta-content");
    server.addFile(QStringLiteral("/a.bin"), dataA);
    server.addFile(QStringLiteral("/b.bin"), dataB);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QString pathA = root.filePath(QStringLiteral("a.bin"));
    const QString pathB = root.filePath(QStringLiteral("nested/b.bin"));

    DownloadQueue queue;
    QSignalSpy progressSpy(&queue, &DownloadQueue::progress);
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);

    QVERIFY(queue.start({makeItem(server, QStringLiteral("/a.bin"), dataA, pathA),
                         makeItem(server, QStringLiteral("/b.bin"), dataB, pathB)}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(readAll(pathA), dataA);
    QCOMPARE(readAll(pathB), dataB);
    QVERIFY(!progressSpy.isEmpty());
    const QList<QVariant> lastProgress = progressSpy.last();
    QCOMPARE(lastProgress.at(0).toLongLong(), lastProgress.at(1).toLongLong());
    QCOMPARE(lastProgress.at(1).toLongLong(), qint64(dataA.size() + dataB.size()));
    QVERIFY(!queue.isRunning());

    server.resetRequests();
    QVERIFY(queue.start({makeItem(server, QStringLiteral("/a.bin"), dataA, pathA),
                         makeItem(server, QStringLiteral("/b.bin"), dataB, pathB)}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 2 || failedSpy.count() >= 1, 5000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(finishedSpy.count(), 2);
    QCOMPARE(server.totalRequests(), 0);
    QCOMPARE(readAll(pathA), dataA);
    QCOMPARE(readAll(pathB), dataB);
}

void DownloadQueueTest::redownloadsCorruptFile()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QByteArray data = QByteArrayLiteral("correct-content");
    server.addFile(QStringLiteral("/file.bin"), data);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString destination = QDir(temp.path()).filePath(QStringLiteral("file.bin"));
    writeAll(destination, QByteArrayLiteral("corrupt"));

    DownloadQueue queue;
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);
    QVERIFY(queue.start({makeItem(server, QStringLiteral("/file.bin"), data, destination)}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(server.requestCount(QStringLiteral("/file.bin")), 1);
    QCOMPARE(readAll(destination), data);
}

void DownloadQueueTest::sha1MismatchFailsAndCleansPartial()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QByteArray expected = QByteArrayLiteral("abcd");
    const QByteArray served = QByteArrayLiteral("wxyz");
    server.addFile(QStringLiteral("/bad.bin"), served);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString destination = QDir(temp.path()).filePath(QStringLiteral("bad.bin"));
    DownloadItem item = makeItem(server, QStringLiteral("/bad.bin"), expected, destination);

    DownloadQueue queue;
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);
    QVERIFY(queue.start({item}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("SHA1")));
    QVERIFY(!QFileInfo::exists(destination));
    QVERIFY(!QFileInfo::exists(destination + QStringLiteral(".part")));
    QVERIFY(!queue.isRunning());
}

void DownloadQueueTest::http404Fails()
{
    TestHttpServer server;
    QVERIFY(server.isValid());

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString destination = QDir(temp.path()).filePath(QStringLiteral("missing.bin"));
    DownloadItem item;
    item.url = server.url(QStringLiteral("/missing.bin"));
    item.destinationPath = destination;
    item.sha1 = QStringLiteral("0000000000000000000000000000000000000000");
    item.size = 3;

    DownloadQueue queue;
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);
    QVERIFY(queue.start({item}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(failedSpy.count(), 1);
    QVERIFY(failedSpy.at(0).at(0).toString().contains(QStringLiteral("missing.bin")));
    QVERIFY(!QFileInfo::exists(destination));
    QVERIFY(!QFileInfo::exists(destination + QStringLiteral(".part")));
}

void DownloadQueueTest::cancelStopsDownloadCleansPartialAndAllowsReuse()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QByteArray slowData = QByteArrayLiteral("slow-content");
    const QByteArray fastData = QByteArrayLiteral("fast-content");
    server.addFile(QStringLiteral("/slow.bin"), slowData, 200, 5000);
    server.addFile(QStringLiteral("/fast.bin"), fastData);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QString slowPath = root.filePath(QStringLiteral("slow.bin"));
    const QString fastPath = root.filePath(QStringLiteral("fast.bin"));

    DownloadQueue queue;
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);

    QVERIFY(queue.start({makeItem(server, QStringLiteral("/slow.bin"), slowData, slowPath)}));
    QTRY_VERIFY_WITH_TIMEOUT(server.requestCount(QStringLiteral("/slow.bin")) == 1, 5000);
    QVERIFY(queue.isRunning());
    QVERIFY(QFileInfo::exists(slowPath + QStringLiteral(".part")));

    queue.cancel();
    QVERIFY(!queue.isRunning());
    QVERIFY(finishedSpy.isEmpty());
    QVERIFY(failedSpy.isEmpty());
    QVERIFY(!QFileInfo::exists(slowPath));
    QVERIFY(!QFileInfo::exists(slowPath + QStringLiteral(".part")));

    QVERIFY(queue.start({makeItem(server, QStringLiteral("/fast.bin"), fastData, fastPath)}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1, 5000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(readAll(fastPath), fastData);
}

void DownloadQueueTest::rejectsInvalidStart()
{
    DownloadQueue queue;
    QVERIFY(!queue.start({DownloadItem{}}));
    QVERIFY(!queue.errorString().isEmpty());

    DownloadItem item;
    item.url = QUrl(QStringLiteral("http://127.0.0.1/file"));
    item.destinationPath = QStringLiteral("/tmp/x");
    QVERIFY(!queue.start({item}));

    item.sha1 = QStringLiteral("abc");
    QVERIFY(queue.start({item}));
    QVERIFY(!queue.start({item}));
    QVERIFY(!queue.errorString().isEmpty());
}

void DownloadQueueTest::rejectsDuplicateDestinations()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QByteArray data = QByteArrayLiteral("same-content");
    server.addFile(QStringLiteral("/a.bin"), data);
    server.addFile(QStringLiteral("/b.bin"), data);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString destination = QDir(temp.path()).filePath(QStringLiteral("same.bin"));

    DownloadQueue queue;
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);
    QVERIFY(!queue.start({makeItem(server, QStringLiteral("/a.bin"), data, destination),
                          makeItem(server, QStringLiteral("/b.bin"), data, destination)}));
    QVERIFY(queue.errorString().contains(QStringLiteral("Duplicate")));
    QVERIFY(!queue.isRunning());
    QCOMPARE(server.totalRequests(), 0);
    QVERIFY(finishedSpy.isEmpty());
    QVERIFY(failedSpy.isEmpty());
}

void DownloadQueueTest::cancelDuringVerificationStopsCleanly()
{
    TestHttpServer server;
    QVERIFY(server.isValid());
    const QByteArray fastData = QByteArrayLiteral("fast-content");
    server.addFile(QStringLiteral("/fast.bin"), fastData);

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QString existingPath = root.filePath(QStringLiteral("existing.bin"));
    writeAll(existingPath, QByteArray(16 * 1024 * 1024, 'x'));
    const QString fastPath = root.filePath(QStringLiteral("fast.bin"));

    DownloadQueue queue;
    QSignalSpy finishedSpy(&queue, &DownloadQueue::finished);
    QSignalSpy failedSpy(&queue, &DownloadQueue::failed);

    DownloadItem existing;
    existing.url = server.url(QStringLiteral("/existing.bin"));
    existing.destinationPath = existingPath;
    existing.sha1 = QStringLiteral("0000000000000000000000000000000000000000");
    existing.size = QFileInfo(existingPath).size();

    QVERIFY(queue.start({existing}));
    QVERIFY(queue.isRunning());
    queue.cancel();
    QVERIFY(!queue.isRunning());
    QTest::qWait(200);
    QVERIFY(finishedSpy.isEmpty());
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(QFileInfo(existingPath).size(), qint64(16 * 1024 * 1024));

    QVERIFY(queue.start({makeItem(server, QStringLiteral("/fast.bin"), fastData, fastPath)}));
    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1, 5000);
    QVERIFY(failedSpy.isEmpty());
    QCOMPARE(readAll(fastPath), fastData);
}

QTEST_GUILESS_MAIN(DownloadQueueTest)

#include "tst_download_queue.moc"
