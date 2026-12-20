// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>

class QFile;

namespace modtaker {

struct DownloadItem {
    QUrl url;
    QString destinationPath;
    QString sha1;
    qint64 size = -1;
};

class DownloadQueue : public QObject
{
    Q_OBJECT

public:
    explicit DownloadQueue(QObject *parent = nullptr);
    ~DownloadQueue() override;

    void setStoreRoot(const QString &storeRoot);
    bool start(QList<DownloadItem> items, int maxConcurrent = 4);
    void cancel();
    bool isRunning() const { return m_running; }
    QString errorString() const { return m_errorString; }
    qint64 completedBytes() const { return m_completedBytes; }
    qint64 totalBytes() const { return m_totalBytes; }

signals:
    void progress(qint64 completedBytes, qint64 totalBytes);
    void finished();
    void failed(const QString &message);

private:
    struct ActiveDownload {
        DownloadItem item;
        QFile *file = nullptr;
        qint64 received = 0;
    };

    void startNext();
    void launch(const DownloadItem &item);
    void handleReadyRead(QNetworkReply *reply);
    void handleReplyFinished(QNetworkReply *reply);
    void emitProgress(bool force = false);
    void fail(const QString &message);
    void cleanupActive();

    QNetworkAccessManager m_network;
    QThreadPool m_pool;
    QList<DownloadItem> m_pending;
    QHash<QNetworkReply *, ActiveDownload> m_activeDownloads;
    QStringList m_verifyingParts;
    quint64 m_generation = 0;
    qsizetype m_nextIndex = 0;
    int m_activeCount = 0;
    int m_maxConcurrent = 4;
    QElapsedTimer m_progressTimer;
    qint64 m_completedBytes = 0;
    qint64 m_totalBytes = 0;
    bool m_running = false;
    bool m_failed = false;
    QString m_errorString;
    QString m_storeRoot;
};

} // namespace modtaker
