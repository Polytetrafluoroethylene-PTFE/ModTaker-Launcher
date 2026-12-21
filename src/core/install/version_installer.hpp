// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "meta/library_resolver.hpp"
#include "meta/version_info.hpp"
#include "meta/version_manifest.hpp"

#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkReply;

namespace modtaker {

class DownloadQueue;

enum class LoaderKind { None, Fabric, Quilt };

struct InstallOptions {
    QUrl manifestUrl = QUrl(QStringLiteral("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"));
    QUrl resourcesBaseUrl = QUrl(QStringLiteral("https://resources.download.minecraft.net/"));
    QUrl fabricMetaBaseUrl = QUrl(QStringLiteral("https://meta.fabricmc.net/"));
    QUrl quiltMetaBaseUrl = QUrl(QStringLiteral("https://meta.quiltmc.org/"));
};

class VersionInstaller : public QObject
{
    Q_OBJECT

public:
    explicit VersionInstaller(const InstallOptions &options = InstallOptions{}, QObject *parent = nullptr);
    ~VersionInstaller() override;

    void fetchManifest();
    bool install(const QString &gameRoot, const QString &versionId, LoaderKind loader = LoaderKind::None);
    void cancel();
    bool isBusy() const { return m_operation != Operation::None; }
    const VersionManifest &manifest() const { return m_manifest; }
    QString errorString() const { return m_errorString; }

signals:
    void manifestReady();
    void manifestFailed(const QString &message);
    void progress(qint64 completedBytes, qint64 totalBytes);
    void statusChanged(const QString &status);
    void finished(const QString &versionId);
    void cancelled();
    void failed(const QString &message);

private:
    enum class Operation { None, Manifest, Install };
    enum class InstallStage {
        None,
        VersionJson,
        AssetIndex,
        GameFiles,
        LoaderList,
        LoaderProfile,
        LoaderHashes,
        LoaderFiles,
    };

    void requestManifest();
    void handleManifestReply(QNetworkReply *reply);
    void startVersionJsonDownload();
    void startLoaderList();
    void startLoaderProfile(const QString &loaderVersion);
    void requestLoaderMeta(const QUrl &url);
    void handleLoaderMetaReply(QNetworkReply *reply);
    void startLoaderHashes();
    void handleLoaderHashReply(QNetworkReply *reply);
    void mergeLoaderProfile();
    void startLoaderFiles();
    void handleQueueFinished();
    void handleQueueFailed(const QString &message);
    void finishInstall();
    void clearLoaderRequests();
    void failOperation(const QString &message);

    InstallOptions m_options;
    QNetworkAccessManager m_network;
    QNetworkReply *m_manifestReply = nullptr;
    QNetworkReply *m_loaderMetaReply = nullptr;
    QHash<QNetworkReply *, qsizetype> m_loaderHashReplies;
    qsizetype m_pendingLoaderHashes = 0;
    DownloadQueue *m_queue = nullptr;
    VersionManifest m_manifest;
    Operation m_operation = Operation::None;
    InstallStage m_stage = InstallStage::None;
    LoaderKind m_loader = LoaderKind::None;
    QString m_errorString;
    QString m_gameRoot;
    QString m_versionId;
    QString m_installedVersionId;
    QJsonObject m_loaderProfile;
    VersionInfo m_version;
    ResolvedLibraries m_libraries;
};

} // namespace modtaker
