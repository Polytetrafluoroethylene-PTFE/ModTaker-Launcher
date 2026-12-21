// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "version_installer.hpp"

#include "common/json.hpp"
#include "common/path_validation.hpp"
#include "meta/asset_index.hpp"
#include "meta/maven_coordinate.hpp"
#include "meta/rule.hpp"
#include "net/download_queue.hpp"
#include "store/content_store.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <utility>

namespace modtaker {

namespace {

QNetworkRequest makeRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", "ModTakerLauncher/0.1.0");
    request.setTransferTimeout(30000);
    return request;
}

QString loaderDisplayName(LoaderKind loader)
{
    switch (loader) {
    case LoaderKind::Fabric:
        return QStringLiteral("Fabric");
    case LoaderKind::Quilt:
        return QStringLiteral("Quilt");
    case LoaderKind::None:
        break;
    }
    return QStringLiteral("loader");
}

QString loaderIdPrefix(LoaderKind loader)
{
    return loader == LoaderKind::Quilt ? QStringLiteral("quilt-loader-") : QStringLiteral("fabric-loader-");
}

const QUrl &loaderMetaBaseUrl(const InstallOptions &options, LoaderKind loader)
{
    return loader == LoaderKind::Quilt ? options.quiltMetaBaseUrl : options.fabricMetaBaseUrl;
}

QUrl appendUrlPath(const QUrl &base, const QString &relative)
{
    QString prefix = base.toString(QUrl::FullyEncoded);
    if (!prefix.endsWith(QLatin1Char('/'))) {
        prefix += QLatin1Char('/');
    }
    return QUrl(prefix + relative);
}

QString encodePathSegment(const QString &segment)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(segment));
}

Result<QJsonArray> parseJsonArray(const QByteArray &data)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return Result<QJsonArray>::failure(
            QStringLiteral("Invalid JSON at offset %1: %2").arg(parseError.offset).arg(parseError.errorString()));
    }
    if (!document.isArray()) {
        return Result<QJsonArray>::failure(QStringLiteral("JSON root must be an array"));
    }
    return Result<QJsonArray>::success(document.array());
}

Result<QString> selectLoaderVersion(const QByteArray &data)
{
    auto parsed = parseJsonArray(data);
    if (!parsed) {
        return Result<QString>::failure(parsed.error());
    }

    QString firstVersion;
    const QJsonArray entries = parsed.value();
    for (const QJsonValue &entry : entries) {
        if (!entry.isObject()) {
            continue;
        }
        const QJsonValue loaderValue = entry.toObject().value(QStringLiteral("loader"));
        if (!loaderValue.isObject()) {
            continue;
        }
        const QJsonObject loader = loaderValue.toObject();
        const QJsonValue versionValue = loader.value(QStringLiteral("version"));
        if (!versionValue.isString() || versionValue.toString().isEmpty()) {
            continue;
        }
        const QString version = versionValue.toString();
        if (!isSafePathComponent(version)) {
            return Result<QString>::failure(QStringLiteral("Loader version \"%1\" is not a safe path component").arg(version));
        }
        if (firstVersion.isEmpty()) {
            firstVersion = version;
        }
        if (loader.value(QStringLiteral("stable")).toBool(false)) {
            return Result<QString>::success(version);
        }
    }
    if (firstVersion.isEmpty()) {
        return Result<QString>::failure(QStringLiteral("No loader versions are available"));
    }
    return Result<QString>::success(firstVersion);
}

Result<QString> libraryKey(const QString &name)
{
    auto coordinate = MavenCoordinate::parse(name);
    if (!coordinate) {
        return Result<QString>::failure(coordinate.error());
    }
    return Result<QString>::success(coordinate.value().group + QLatin1Char(':') + coordinate.value().artifact);
}

bool isSafeCoordinate(const MavenCoordinate &coordinate)
{
    QStringList parts{coordinate.group, coordinate.artifact, coordinate.version, coordinate.extension};
    if (!coordinate.classifier.isEmpty()) {
        parts.append(coordinate.classifier);
    }
    return std::all_of(parts.cbegin(), parts.cend(), [](const QString &part) {
        return isSafePathComponent(part);
    });
}

QString replyFailureMessage(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QString message = reply->errorString();
    if (status != 0 && !message.contains(QString::number(status))) {
        message += QStringLiteral(" (HTTP %1)").arg(status);
    }
    return message;
}

} // namespace

VersionInstaller::VersionInstaller(const InstallOptions &options, QObject *parent)
    : QObject(parent)
    , m_options(options)
    , m_queue(new DownloadQueue(this))
{
    connect(m_queue, &DownloadQueue::progress, this, [this](qint64 completed, qint64 total) {
        if (m_operation == Operation::Install
            && (m_stage == InstallStage::GameFiles || m_stage == InstallStage::LoaderFiles)) {
            emit progress(completed, total);
        }
    });
    connect(m_queue, &DownloadQueue::finished, this, &VersionInstaller::handleQueueFinished);
    connect(m_queue, &DownloadQueue::failed, this, &VersionInstaller::handleQueueFailed);
}

VersionInstaller::~VersionInstaller()
{
    clearLoaderRequests();
    if (m_manifestReply != nullptr) {
        QObject::disconnect(m_manifestReply, nullptr, this, nullptr);
        m_manifestReply->abort();
        m_manifestReply->deleteLater();
        m_manifestReply = nullptr;
    }
}

void VersionInstaller::fetchManifest()
{
    if (m_operation != Operation::None) {
        return;
    }
    m_errorString.clear();
    m_operation = Operation::Manifest;
    requestManifest();
}

bool VersionInstaller::install(const QString &gameRoot, const QString &versionId, LoaderKind loader)
{
    if (m_operation != Operation::None) {
        m_errorString = QStringLiteral("Another installation operation is already running");
        return false;
    }

    const QString root = gameRoot.trimmed();
    const QString id = versionId.trimmed();
    if (root.isEmpty() || id.isEmpty()) {
        m_errorString = QStringLiteral("Game folder and version id must not be empty");
        return false;
    }
    if (!isSafePathComponent(id)) {
        m_errorString = QStringLiteral("Invalid version id \"%1\"").arg(id);
        return false;
    }

    m_errorString.clear();
    m_gameRoot = QDir(root).absolutePath();
    m_queue->setStoreRoot(QDir(m_gameRoot).filePath(QStringLiteral("store")));
    m_versionId = id;
    m_installedVersionId = id;
    m_loader = loader;
    m_loaderProfile = QJsonObject{};
    m_stage = InstallStage::None;
    m_operation = Operation::Install;

    if (m_manifest.versions.isEmpty()) {
        requestManifest();
    } else {
        const bool known = std::any_of(m_manifest.versions.cbegin(), m_manifest.versions.cend(),
                                       [&id](const VersionEntry &candidate) { return candidate.id == id; });
        if (!known) {
            m_operation = Operation::None;
            m_errorString = QStringLiteral("Version %1 was not found in the manifest").arg(id);
            return false;
        }
        startVersionJsonDownload();
    }
    return true;
}

void VersionInstaller::cancel()
{
    if (m_operation == Operation::None) {
        return;
    }
    if (m_manifestReply != nullptr) {
        QObject::disconnect(m_manifestReply, nullptr, this, nullptr);
        m_manifestReply->abort();
        m_manifestReply->deleteLater();
        m_manifestReply = nullptr;
    }
    clearLoaderRequests();
    m_queue->cancel();
    m_operation = Operation::None;
    m_stage = InstallStage::None;
    m_loader = LoaderKind::None;
    m_loaderProfile = QJsonObject{};
    m_version = VersionInfo{};
    m_libraries = ResolvedLibraries{};
    m_errorString.clear();
    emit cancelled();
}

void VersionInstaller::requestManifest()
{
    m_manifestReply = m_network.get(makeRequest(m_options.manifestUrl));
    QNetworkReply *reply = m_manifestReply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { handleManifestReply(reply); });
}

void VersionInstaller::handleManifestReply(QNetworkReply *reply)
{
    if (m_manifestReply == reply) {
        m_manifestReply = nullptr;
    }

    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorString = reply->errorString();
    reply->deleteLater();

    const Operation operation = m_operation;
    if (networkError != QNetworkReply::NoError) {
        failOperation(QStringLiteral("Failed to fetch version manifest: %1").arg(networkErrorString));
        return;
    }

    auto json = parseJsonObject(data);
    if (!json) {
        failOperation(QStringLiteral("Invalid version manifest: %1").arg(json.error()));
        return;
    }
    auto manifest = VersionManifest::fromJson(json.value());
    if (!manifest) {
        failOperation(QStringLiteral("Invalid version manifest: %1").arg(manifest.error()));
        return;
    }
    m_manifest = std::move(manifest.value());

    if (operation == Operation::Manifest) {
        m_operation = Operation::None;
        emit manifestReady();
        return;
    }
    startVersionJsonDownload();
}

void VersionInstaller::startVersionJsonDownload()
{
    const auto entry = std::find_if(m_manifest.versions.cbegin(), m_manifest.versions.cend(),
                                    [this](const VersionEntry &candidate) { return candidate.id == m_versionId; });
    if (entry == m_manifest.versions.cend()) {
        failOperation(QStringLiteral("Version %1 was not found in the manifest").arg(m_versionId));
        return;
    }

    m_stage = InstallStage::VersionJson;
    emit statusChanged(QStringLiteral("Descargando metadatos de la versión..."));

    DownloadItem item;
    item.url = QUrl(entry->url);
    item.destinationPath = QDir(m_gameRoot).filePath(
        QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId + QStringLiteral(".json"));
    item.sha1 = entry->sha1;
    item.size = -1;

    if (!m_queue->start({item}, 1)) {
        failOperation(m_queue->errorString());
    }
}

void VersionInstaller::handleQueueFinished()
{
    if (m_operation != Operation::Install) {
        return;
    }

    const QDir root(m_gameRoot);

    if (m_stage == InstallStage::VersionJson) {
        const QString versionJsonPath = root.filePath(
            QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId + QStringLiteral(".json"));
        {
            QFile file(versionJsonPath);
            if (!file.open(QIODevice::ReadOnly)) {
                failOperation(QStringLiteral("Cannot read %1").arg(versionJsonPath));
                return;
            }
            auto json = parseJsonObject(file.readAll());
            if (!json) {
                failOperation(QStringLiteral("Invalid version JSON: %1").arg(json.error()));
                return;
            }
            auto version = VersionInfo::fromJson(json.value());
            if (!version) {
                failOperation(QStringLiteral("Invalid version JSON: %1").arg(version.error()));
                return;
            }
            m_version = std::move(version.value());
        }

        auto libraries = resolveLibraries(m_version.libraries, Environment::current());
        if (!libraries) {
            failOperation(libraries.error());
            return;
        }
        m_libraries = std::move(libraries.value());

        m_stage = InstallStage::AssetIndex;
        emit statusChanged(QStringLiteral("Descargando índice de assets..."));

        DownloadItem item;
        item.url = QUrl(m_version.assetIndex.url);
        item.destinationPath = root.filePath(
            QStringLiteral("assets/indexes/") + m_version.assetIndex.id + QStringLiteral(".json"));
        item.sha1 = m_version.assetIndex.sha1;
        item.size = m_version.assetIndex.size;
        if (!m_queue->start({item}, 1)) {
            failOperation(m_queue->errorString());
        }
        return;
    }

    if (m_stage == InstallStage::AssetIndex) {
        const QString indexPath = root.filePath(
            QStringLiteral("assets/indexes/") + m_version.assetIndex.id + QStringLiteral(".json"));
        AssetIndex index;
        {
            QFile file(indexPath);
            if (!file.open(QIODevice::ReadOnly)) {
                failOperation(QStringLiteral("Cannot read %1").arg(indexPath));
                return;
            }
            auto json = parseJsonObject(file.readAll());
            if (!json) {
                failOperation(QStringLiteral("Invalid asset index: %1").arg(json.error()));
                return;
            }
            auto parsedIndex = AssetIndex::fromJson(json.value());
            if (!parsedIndex) {
                failOperation(QStringLiteral("Invalid asset index: %1").arg(parsedIndex.error()));
                return;
            }
            index = std::move(parsedIndex.value());
        }

        QList<DownloadItem> items;
        {
            const qsizetype estimatedItems = index.objects.size() + m_libraries.classpath.size()
                + m_libraries.nativeJars.size() + 1;
            items.reserve(estimatedItems);
            QSet<QString> destinations;
            destinations.reserve(estimatedItems);
            auto addItem = [&items, &destinations](const QString &destination,
                                                   const QString &url,
                                                   const QString &sha1,
                                                   qint64 size) {
                const QString cleaned = QDir::cleanPath(destination);
                if (destinations.contains(cleaned)) {
                    return;
                }
                destinations.insert(cleaned);
                DownloadItem item;
                item.url = QUrl(url);
                item.destinationPath = cleaned;
                item.sha1 = sha1;
                item.size = size;
                items.append(std::move(item));
            };

            addItem(root.filePath(QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId
                                  + QStringLiteral(".jar")),
                    m_version.client.url, m_version.client.sha1, m_version.client.size);

            const QDir librariesDirectory(root.filePath(QStringLiteral("libraries")));
            auto addLibrary = [&](const ResolvedArtifact &artifact) {
                addItem(librariesDirectory.filePath(artifact.relativePath), artifact.url, artifact.sha1, artifact.size);
            };
            for (const ResolvedArtifact &artifact : m_libraries.classpath) {
                addLibrary(artifact);
            }
            for (const ResolvedArtifact &artifact : m_libraries.nativeJars) {
                addLibrary(artifact);
            }

            QString baseUrl = m_options.resourcesBaseUrl.toString();
            if (!baseUrl.endsWith(QLatin1Char('/'))) {
                baseUrl += QLatin1Char('/');
            }
            const QDir objectsDirectory(root.filePath(QStringLiteral("assets/objects")));
            QSet<QString> seenHashes;
            seenHashes.reserve(index.objects.size());
            for (auto it = index.objects.cbegin(); it != index.objects.cend(); ++it) {
                const AssetObject &object = it.value();
                if (seenHashes.contains(object.hash)) {
                    continue;
                }
                seenHashes.insert(object.hash);
                const QString relative = object.hash.left(2) + QLatin1Char('/') + object.hash;
                addItem(objectsDirectory.filePath(relative), baseUrl + relative, object.hash, object.size);
            }
        }

        m_stage = InstallStage::GameFiles;
        emit statusChanged(QStringLiteral("Descargando archivos del juego..."));
        m_version = VersionInfo{};
        m_libraries = ResolvedLibraries{};
        if (!m_queue->start(std::move(items), 4)) {
            failOperation(m_queue->errorString());
        }
        return;
    }

    if (m_stage == InstallStage::GameFiles) {
        emit progress(m_queue->completedBytes(), m_queue->totalBytes());
        if (m_loader != LoaderKind::None) {
            startLoaderList();
            return;
        }
        finishInstall();
        return;
    }

    if (m_stage == InstallStage::LoaderFiles) {
        emit progress(m_queue->completedBytes(), m_queue->totalBytes());
        finishInstall();
    }
}

void VersionInstaller::startLoaderList()
{
    m_stage = InstallStage::LoaderList;
    const QString loaderName = loaderDisplayName(m_loader);
    emit statusChanged(QStringLiteral("Consultando versiones de %1...").arg(loaderName));

    const QString prefix = m_loader == LoaderKind::Quilt ? QStringLiteral("v3/versions/loader/")
                                                         : QStringLiteral("v2/versions/loader/");
    const QUrl url = appendUrlPath(
        loaderMetaBaseUrl(m_options, m_loader),
        prefix + encodePathSegment(m_versionId));
    requestLoaderMeta(url);
}

void VersionInstaller::startLoaderProfile(const QString &loaderVersion)
{
    m_stage = InstallStage::LoaderProfile;
    const QString loaderName = loaderDisplayName(m_loader);
    emit statusChanged(QStringLiteral("Descargando perfil de %1...").arg(loaderName));

    const QString prefix = m_loader == LoaderKind::Quilt ? QStringLiteral("v3/versions/loader/")
                                                         : QStringLiteral("v2/versions/loader/");
    const QString relative = prefix + encodePathSegment(m_versionId) + QLatin1Char('/')
        + encodePathSegment(loaderVersion) + QStringLiteral("/profile/json");
    requestLoaderMeta(appendUrlPath(loaderMetaBaseUrl(m_options, m_loader), relative));
}

void VersionInstaller::requestLoaderMeta(const QUrl &url)
{
    m_loaderMetaReply = m_network.get(makeRequest(url));
    QNetworkReply *reply = m_loaderMetaReply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { handleLoaderMetaReply(reply); });
}

void VersionInstaller::handleLoaderMetaReply(QNetworkReply *reply)
{
    if (m_loaderMetaReply == reply) {
        m_loaderMetaReply = nullptr;
    }
    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorString = replyFailureMessage(reply);
    reply->deleteLater();

    if (m_operation != Operation::Install) {
        return;
    }
    const QString loaderName = loaderDisplayName(m_loader);
    if (networkError != QNetworkReply::NoError) {
        failOperation(QStringLiteral("Failed to fetch %1 metadata for %2: %3")
                          .arg(loaderName, m_versionId, networkErrorString));
        return;
    }

    if (m_stage == InstallStage::LoaderList) {
        auto selected = selectLoaderVersion(data);
        if (!selected) {
            failOperation(QStringLiteral("No %1 loader available for %2: %3")
                              .arg(loaderName, m_versionId, selected.error()));
            return;
        }
        startLoaderProfile(selected.value());
        return;
    }

    if (m_stage != InstallStage::LoaderProfile) {
        return;
    }

    auto json = parseJsonObject(data);
    if (!json) {
        failOperation(QStringLiteral("Invalid %1 profile: %2").arg(loaderName, json.error()));
        return;
    }
    const QJsonObject profile = json.value();
    const QJsonValue idValue = profile.value(QStringLiteral("id"));
    if (!idValue.isString() || !isSafePathComponent(idValue.toString())
        || !idValue.toString().startsWith(loaderIdPrefix(m_loader))) {
        failOperation(QStringLiteral("Invalid %1 profile id").arg(loaderName));
        return;
    }
    if (profile.value(QStringLiteral("inheritsFrom")).toString() != m_versionId) {
        failOperation(QStringLiteral("Invalid %1 profile: inheritsFrom does not match %2")
                          .arg(loaderName, m_versionId));
        return;
    }
    const QJsonValue mainClassValue = profile.value(QStringLiteral("mainClass"));
    if (!mainClassValue.isString() || mainClassValue.toString().isEmpty()) {
        failOperation(QStringLiteral("Invalid %1 profile: mainClass is missing").arg(loaderName));
        return;
    }
    if (!profile.value(QStringLiteral("libraries")).isArray()) {
        failOperation(QStringLiteral("Invalid %1 profile: libraries must be an array").arg(loaderName));
        return;
    }
    if (profile.contains(QStringLiteral("arguments"))
        && !profile.value(QStringLiteral("arguments")).isObject()) {
        failOperation(QStringLiteral("Invalid %1 profile: arguments must be an object").arg(loaderName));
        return;
    }

    m_loaderProfile = profile;
    startLoaderHashes();
}

void VersionInstaller::startLoaderHashes()
{
    m_stage = InstallStage::LoaderHashes;
    const QString loaderName = loaderDisplayName(m_loader);
    emit statusChanged(QStringLiteral("Obteniendo hashes de %1...").arg(loaderName));

    m_pendingLoaderHashes = 0;
    const QJsonArray libraries = m_loaderProfile.value(QStringLiteral("libraries")).toArray();
    for (qsizetype i = 0; i < libraries.size(); ++i) {
        const QJsonValue value = libraries.at(i);
        if (!value.isObject()) {
            failOperation(QStringLiteral("Invalid %1 profile: libraries[%2] must be an object")
                              .arg(loaderName)
                              .arg(i));
            return;
        }
        const QJsonObject library = value.toObject();
        const QJsonValue nameValue = library.value(QStringLiteral("name"));
        if (!nameValue.isString() || nameValue.toString().isEmpty()) {
            failOperation(QStringLiteral("Invalid %1 profile: libraries[%2].name is missing")
                              .arg(loaderName)
                              .arg(i));
            return;
        }
        const QString name = nameValue.toString();
        auto coordinate = MavenCoordinate::parse(name);
        if (!coordinate) {
            failOperation(QStringLiteral("Invalid %1 profile: %2").arg(loaderName, coordinate.error()));
            return;
        }
        if (!isSafeCoordinate(coordinate.value())) {
            failOperation(QStringLiteral("Invalid %1 profile: unsafe library coordinate %2")
                              .arg(loaderName, name));
            return;
        }

        const QJsonValue sha1Value = library.value(QStringLiteral("sha1"));
        if (sha1Value.isString() && !sha1Value.toString().trimmed().isEmpty()) {
            const QString sha1 = sha1Value.toString().trimmed();
            if (!ContentStore::isValidSha1(sha1)) {
                failOperation(QStringLiteral("Invalid SHA1 for %1 library %2").arg(loaderName, name));
                return;
            }
            if (sha1 != sha1Value.toString()) {
                QJsonArray updatedLibraries = m_loaderProfile.value(QStringLiteral("libraries")).toArray();
                QJsonObject updated = updatedLibraries.at(i).toObject();
                updated.insert(QStringLiteral("sha1"), sha1);
                updatedLibraries.replace(i, updated);
                m_loaderProfile.insert(QStringLiteral("libraries"), updatedLibraries);
            }
            continue;
        }
        if (!sha1Value.isUndefined() && !sha1Value.isNull() && !sha1Value.isString()) {
            failOperation(QStringLiteral("Invalid SHA1 for %1 library %2").arg(loaderName, name));
            return;
        }

        const QJsonValue urlValue = library.value(QStringLiteral("url"));
        if (!urlValue.isString() || urlValue.toString().isEmpty()) {
            failOperation(QStringLiteral("Invalid %1 profile: libraries[%2].url is missing")
                              .arg(loaderName)
                              .arg(i));
            return;
        }
        const QUrl sidecarUrl = appendUrlPath(QUrl(urlValue.toString()),
                                              coordinate.value().relativePath() + QStringLiteral(".sha1"));
        QNetworkReply *reply = m_network.get(makeRequest(sidecarUrl));
        m_loaderHashReplies.insert(reply, i);
        ++m_pendingLoaderHashes;
        connect(reply, &QNetworkReply::finished, this, [this, reply]() { handleLoaderHashReply(reply); });
    }

    if (m_pendingLoaderHashes == 0) {
        mergeLoaderProfile();
    }
}

void VersionInstaller::handleLoaderHashReply(QNetworkReply *reply)
{
    auto it = m_loaderHashReplies.find(reply);
    if (it == m_loaderHashReplies.end()) {
        reply->deleteLater();
        return;
    }
    const qsizetype libraryIndex = it.value();
    m_loaderHashReplies.erase(it);

    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorString = replyFailureMessage(reply);
    reply->deleteLater();

    if (m_operation != Operation::Install || m_stage != InstallStage::LoaderHashes) {
        return;
    }

    const QString loaderName = loaderDisplayName(m_loader);
    QJsonArray libraries = m_loaderProfile.value(QStringLiteral("libraries")).toArray();
    QString libraryName = QStringLiteral("libraries[%1]").arg(libraryIndex);
    if (libraryIndex >= 0 && libraryIndex < libraries.size() && libraries.at(libraryIndex).isObject()) {
        const QJsonValue nameValue = libraries.at(libraryIndex).toObject().value(QStringLiteral("name"));
        if (nameValue.isString()) {
            libraryName = nameValue.toString();
        }
    }
    if (networkError != QNetworkReply::NoError) {
        failOperation(QStringLiteral("Failed to fetch SHA1 for %1 library %2: %3")
                          .arg(loaderName, libraryName, networkErrorString));
        return;
    }

    const QString sha1 = QString::fromLatin1(data).trimmed().toLower();
    if (!ContentStore::isValidSha1(sha1)) {
        failOperation(QStringLiteral("Invalid SHA1 response for %1 library %2").arg(loaderName, libraryName));
        return;
    }
    if (libraryIndex < 0 || libraryIndex >= libraries.size() || !libraries.at(libraryIndex).isObject()) {
        failOperation(QStringLiteral("Invalid %1 profile libraries").arg(loaderName));
        return;
    }
    QJsonObject library = libraries.at(libraryIndex).toObject();
    library.insert(QStringLiteral("sha1"), sha1);
    libraries.replace(libraryIndex, library);
    m_loaderProfile.insert(QStringLiteral("libraries"), libraries);

    --m_pendingLoaderHashes;
    if (m_pendingLoaderHashes == 0) {
        mergeLoaderProfile();
    }
}

void VersionInstaller::mergeLoaderProfile()
{
    const QString loaderName = loaderDisplayName(m_loader);
    const QDir root(m_gameRoot);
    const QString baseJsonPath = root.filePath(
        QStringLiteral("versions/") + m_versionId + QLatin1Char('/') + m_versionId + QStringLiteral(".json"));
    QJsonObject base;
    {
        QFile file(baseJsonPath);
        if (!file.open(QIODevice::ReadOnly)) {
            failOperation(QStringLiteral("Cannot read %1").arg(baseJsonPath));
            return;
        }
        auto json = parseJsonObject(file.readAll());
        if (!json) {
            failOperation(QStringLiteral("Invalid version JSON: %1").arg(json.error()));
            return;
        }
        base = json.value();
    }

    if (!base.value(QStringLiteral("arguments")).isObject()) {
        failOperation(QStringLiteral("%1 does not support %2 (the base version has no arguments section)")
                          .arg(m_versionId, loaderName));
        return;
    }

    QJsonObject merged = base;
    const QJsonObject profile = m_loaderProfile;
    const QString loaderId = profile.value(QStringLiteral("id")).toString();
    merged.insert(QStringLiteral("id"), loaderId);
    merged.insert(QStringLiteral("mainClass"), profile.value(QStringLiteral("mainClass")).toString());
    merged.remove(QStringLiteral("inheritsFrom"));

    QJsonObject mergedArguments = base.value(QStringLiteral("arguments")).toObject();
    if (profile.contains(QStringLiteral("arguments"))
        && profile.value(QStringLiteral("arguments")).isObject()) {
        const QJsonObject loaderArguments = profile.value(QStringLiteral("arguments")).toObject();
        for (const QString &key : {QStringLiteral("game"), QStringLiteral("jvm")}) {
            QJsonArray combined = mergedArguments.value(key).toArray();
            const QJsonValue extraValue = loaderArguments.value(key);
            if (extraValue.isUndefined() || extraValue.isNull()) {
                mergedArguments.insert(key, combined);
                continue;
            }
            if (!extraValue.isArray()) {
                failOperation(QStringLiteral("Invalid %1 profile: arguments.%2 must be an array")
                                  .arg(loaderName, key));
                return;
            }
            for (const QJsonValue &argument : extraValue.toArray()) {
                combined.append(argument);
            }
            mergedArguments.insert(key, combined);
        }
    }
    merged.insert(QStringLiteral("arguments"), mergedArguments);

    QJsonArray mergedLibraries;
    QSet<QString> loaderKeys;
    const QJsonArray loaderLibraries = profile.value(QStringLiteral("libraries")).toArray();
    for (const QJsonValue &value : loaderLibraries) {
        const QJsonObject library = value.toObject();
        auto key = libraryKey(library.value(QStringLiteral("name")).toString());
        if (!key) {
            failOperation(QStringLiteral("Invalid %1 profile: %2").arg(loaderName, key.error()));
            return;
        }
        loaderKeys.insert(key.value());
        mergedLibraries.append(library);
    }
    const QJsonArray baseLibraries = base.value(QStringLiteral("libraries")).toArray();
    for (const QJsonValue &value : baseLibraries) {
        const QJsonObject library = value.toObject();
        const QString name = library.value(QStringLiteral("name")).toString();
        auto key = libraryKey(name);
        const QString resolvedKey = key ? key.value() : name;
        if (!resolvedKey.isEmpty() && loaderKeys.contains(resolvedKey)) {
            continue;
        }
        mergedLibraries.append(library);
    }
    merged.insert(QStringLiteral("libraries"), mergedLibraries);

    auto version = VersionInfo::fromJson(merged);
    if (!version) {
        failOperation(QStringLiteral("Invalid merged %1 profile: %2").arg(loaderName, version.error()));
        return;
    }
    auto libraries = resolveLibraries(version.value().libraries, Environment::current());
    if (!libraries) {
        failOperation(libraries.error());
        return;
    }

    const QString loaderDirectory = root.filePath(QStringLiteral("versions/") + loaderId);
    if (!QDir().mkpath(loaderDirectory)) {
        failOperation(QStringLiteral("Cannot create directory %1").arg(loaderDirectory));
        return;
    }
    const QString loaderJsonPath = QDir(loaderDirectory).filePath(loaderId + QStringLiteral(".json"));
    QSaveFile output(loaderJsonPath);
    if (!output.open(QIODevice::WriteOnly)) {
        failOperation(QStringLiteral("Cannot write %1: %2").arg(loaderJsonPath, output.errorString()));
        return;
    }
    const QByteArray serialized = QJsonDocument(merged).toJson(QJsonDocument::Indented);
    if (output.write(serialized) != serialized.size()) {
        output.cancelWriting();
        failOperation(QStringLiteral("Cannot write %1: %2").arg(loaderJsonPath, output.errorString()));
        return;
    }
    if (!output.commit()) {
        failOperation(QStringLiteral("Cannot save %1: %2").arg(loaderJsonPath, output.errorString()));
        return;
    }

    m_installedVersionId = loaderId;
    m_version = std::move(version.value());
    m_libraries = std::move(libraries.value());
    m_loaderProfile = QJsonObject{};
    startLoaderFiles();
}

void VersionInstaller::startLoaderFiles()
{
    const QDir root(m_gameRoot);
    const QDir librariesDirectory(root.filePath(QStringLiteral("libraries")));
    QList<DownloadItem> items;
    const qsizetype estimatedItems = m_libraries.classpath.size() + m_libraries.nativeJars.size() + 1;
    items.reserve(estimatedItems);
    QSet<QString> destinations;
    destinations.reserve(estimatedItems);
    auto addItem = [&items, &destinations](const QString &destination,
                                           const QString &url,
                                           const QString &sha1,
                                           qint64 size) {
        const QString cleaned = QDir::cleanPath(destination);
        if (destinations.contains(cleaned)) {
            return;
        }
        destinations.insert(cleaned);
        DownloadItem item;
        item.url = QUrl(url);
        item.destinationPath = cleaned;
        item.sha1 = sha1;
        item.size = size;
        items.append(std::move(item));
    };

    addItem(root.filePath(QStringLiteral("versions/") + m_installedVersionId + QLatin1Char('/')
                          + m_installedVersionId + QStringLiteral(".jar")),
            m_version.client.url, m_version.client.sha1, m_version.client.size);
    for (const ResolvedArtifact &artifact : m_libraries.classpath) {
        addItem(librariesDirectory.filePath(artifact.relativePath), artifact.url, artifact.sha1, artifact.size);
    }
    for (const ResolvedArtifact &artifact : m_libraries.nativeJars) {
        addItem(librariesDirectory.filePath(artifact.relativePath), artifact.url, artifact.sha1, artifact.size);
    }

    m_stage = InstallStage::LoaderFiles;
    emit statusChanged(QStringLiteral("Descargando archivos de %1...").arg(loaderDisplayName(m_loader)));
    if (!m_queue->start(std::move(items), 4)) {
        failOperation(m_queue->errorString());
    }
}

void VersionInstaller::finishInstall()
{
    const QString installedId = m_installedVersionId;
    m_operation = Operation::None;
    m_stage = InstallStage::None;
    m_loader = LoaderKind::None;
    m_loaderProfile = QJsonObject{};
    m_version = VersionInfo{};
    m_libraries = ResolvedLibraries{};
    m_errorString.clear();
    emit finished(installedId);
}

void VersionInstaller::clearLoaderRequests()
{
    if (m_loaderMetaReply != nullptr) {
        QObject::disconnect(m_loaderMetaReply, nullptr, this, nullptr);
        m_loaderMetaReply->abort();
        m_loaderMetaReply->deleteLater();
        m_loaderMetaReply = nullptr;
    }
    const QList<QNetworkReply *> replies = m_loaderHashReplies.keys();
    for (QNetworkReply *reply : replies) {
        QObject::disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_loaderHashReplies.clear();
    m_pendingLoaderHashes = 0;
}

void VersionInstaller::handleQueueFailed(const QString &message)
{
    if (m_operation != Operation::Install) {
        return;
    }
    failOperation(message);
}

void VersionInstaller::failOperation(const QString &message)
{
    clearLoaderRequests();
    const Operation operation = m_operation;
    m_operation = Operation::None;
    m_stage = InstallStage::None;
    m_loader = LoaderKind::None;
    m_loaderProfile = QJsonObject{};
    m_version = VersionInfo{};
    m_libraries = ResolvedLibraries{};
    m_errorString = message;

    if (operation == Operation::Manifest) {
        emit manifestFailed(message);
    } else if (operation == Operation::Install) {
        emit failed(message);
    }
}

} // namespace modtaker
