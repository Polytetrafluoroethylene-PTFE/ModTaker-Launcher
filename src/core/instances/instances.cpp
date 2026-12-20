// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "instances.hpp"

#include "common/json.hpp"
#include "common/path_validation.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace modtaker {

namespace {

constexpr int kInstanceFormat = 1;

QString instanceConfigPath(const QString &instanceDirectory)
{
    return QDir(instanceDirectory).filePath(QStringLiteral("instance.json"));
}

Result<Instance> readInstanceDirectory(const QDir &root, const QString &id)
{
    if (!isSafePathComponent(id)) {
        return Result<Instance>::failure(QStringLiteral("Invalid instance id \"%1\"").arg(id));
    }
    const QString instancesDirectory = root.filePath(QStringLiteral("instances"));
    const QString directory = QDir(instancesDirectory).filePath(id);
    const QFileInfo directoryInfo(directory);
    if (directoryInfo.isSymLink() || !directoryInfo.isDir()) {
        return Result<Instance>::failure(QStringLiteral("Instance %1 does not exist").arg(id));
    }

    QFile file(instanceConfigPath(directory));
    if (!file.open(QIODevice::ReadOnly)) {
        return Result<Instance>::failure(QStringLiteral("Cannot read %1").arg(instanceConfigPath(directory)));
    }
    auto json = parseJsonObject(file.readAll());
    if (!json) {
        return Result<Instance>::failure(QStringLiteral("Invalid instance config: %1").arg(json.error()));
    }
    const QJsonObject object = json.value();
    const QString name = object.value(QStringLiteral("name")).toString().trimmed();
    const QString versionId = object.value(QStringLiteral("versionId")).toString().trimmed();
    if (name.isEmpty() || !isSafePathComponent(versionId)) {
        return Result<Instance>::failure(QStringLiteral("Invalid instance config for %1").arg(id));
    }

    Instance instance;
    instance.id = id;
    instance.name = name;
    instance.versionId = versionId;
    instance.directory = directory;
    instance.gameDirectory = QDir(directory).filePath(QStringLiteral(".minecraft"));
    instance.nativesDirectory = QDir(directory).filePath(QStringLiteral("natives"));
    return Result<Instance>::success(instance);
}

Result<bool> writeInstanceObject(const QString &directory, const QJsonObject &object)
{
    QSaveFile file(instanceConfigPath(directory));
    if (!file.open(QIODevice::WriteOnly)) {
        return Result<bool>::failure(QStringLiteral("Cannot write %1: %2").arg(file.fileName(), file.errorString()));
    }
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return Result<bool>::failure(QStringLiteral("Cannot save %1: %2").arg(file.fileName(), file.errorString()));
    }
    return Result<bool>::success(true);
}

Result<bool> writeInstanceConfig(const Instance &instance)
{
    return writeInstanceObject(instance.directory,
                               QJsonObject{
                                   {QStringLiteral("format"), kInstanceFormat},
                                   {QStringLiteral("name"), instance.name},
                                   {QStringLiteral("versionId"), instance.versionId},
                               });
}

Result<bool> versionIsInstalled(const QDir &root, const QString &versionId)
{
    if (!isSafePathComponent(versionId)) {
        return Result<bool>::failure(QStringLiteral("Invalid version id \"%1\"").arg(versionId));
    }
    const QString jsonPath = root.filePath(QStringLiteral("versions/") + versionId + QLatin1Char('/')
                                           + versionId + QStringLiteral(".json"));
    if (!QFileInfo(jsonPath).isFile()) {
        return Result<bool>::failure(QStringLiteral("Version %1 is not installed").arg(versionId));
    }
    return Result<bool>::success(true);
}

bool removeTreeWithoutFollowingSymlinks(const QString &path)
{
    const QFileInfo info(path);
    if (info.isSymLink() || info.isFile()) {
        return QFile::remove(path);
    }
    if (!info.isDir()) {
        return !info.exists();
    }

    const QDir directory(path);
    const QStringList entries = directory.entryList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QString &entry : entries) {
        if (!removeTreeWithoutFollowingSymlinks(directory.filePath(entry))) {
            return false;
        }
    }
    return QDir().rmdir(path);
}

} // namespace

QList<Instance> discoverInstances(const QString &dataRoot)
{
    QList<Instance> instances;
    if (dataRoot.trimmed().isEmpty()) {
        return instances;
    }
    const QDir root(QDir(dataRoot).absolutePath());
    const QDir instancesDirectory(root.filePath(QStringLiteral("instances")));
    const QStringList ids = instancesDirectory.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &id : ids) {
        if (!isSafePathComponent(id)) {
            continue;
        }
        const QFileInfo info(instancesDirectory.filePath(id));
        if (info.isSymLink() || !info.isDir()) {
            continue;
        }
        auto instance = readInstanceDirectory(root, id);
        if (instance) {
            instances.append(instance.value());
        }
    }
    return instances;
}

Result<Instance> createInstance(const QString &dataRoot, const QString &name, const QString &versionId)
{
    const QString rootPath = dataRoot.trimmed();
    if (rootPath.isEmpty()) {
        return Result<Instance>::failure(QStringLiteral("Data directory must not be empty"));
    }
    const QDir root(QDir(rootPath).absolutePath());
    const QString trimmedName = name.trimmed();
    const QString trimmedVersion = versionId.trimmed();
    if (!isSafePathComponent(trimmedName)) {
        return Result<Instance>::failure(QStringLiteral("Invalid instance name \"%1\"").arg(name));
    }
    auto installed = versionIsInstalled(root, trimmedVersion);
    if (!installed) {
        return Result<Instance>::failure(installed.error());
    }

    const QDir instancesDirectory(root.filePath(QStringLiteral("instances")));
    const QString directory = instancesDirectory.filePath(trimmedName);
    if (QFileInfo::exists(directory) || QFileInfo(directory).isSymLink()) {
        return Result<Instance>::failure(QStringLiteral("Instance %1 already exists").arg(trimmedName));
    }

    Instance instance;
    instance.id = trimmedName;
    instance.name = trimmedName;
    instance.versionId = trimmedVersion;
    instance.directory = directory;
    instance.gameDirectory = QDir(directory).filePath(QStringLiteral(".minecraft"));
    instance.nativesDirectory = QDir(directory).filePath(QStringLiteral("natives"));

    if (!QDir().mkpath(instance.gameDirectory) || !QDir().mkpath(instance.nativesDirectory)) {
        removeTreeWithoutFollowingSymlinks(directory);
        return Result<Instance>::failure(QStringLiteral("Cannot create instance directory %1").arg(directory));
    }
    auto written = writeInstanceConfig(instance);
    if (!written) {
        removeTreeWithoutFollowingSymlinks(directory);
        return Result<Instance>::failure(written.error());
    }
    return Result<Instance>::success(instance);
}

Result<Instance> updateInstanceVersion(const QString &dataRoot, const QString &instanceId, const QString &versionId)
{
    const QString rootPath = dataRoot.trimmed();
    if (rootPath.isEmpty()) {
        return Result<Instance>::failure(QStringLiteral("Data directory must not be empty"));
    }
    const QDir root(QDir(rootPath).absolutePath());
    auto installed = versionIsInstalled(root, versionId.trimmed());
    if (!installed) {
        return Result<Instance>::failure(installed.error());
    }
    auto current = readInstanceDirectory(root, instanceId);
    if (!current) {
        return Result<Instance>::failure(current.error());
    }
    QFile file(instanceConfigPath(current.value().directory));
    if (!file.open(QIODevice::ReadOnly)) {
        return Result<Instance>::failure(QStringLiteral("Cannot read %1").arg(file.fileName()));
    }
    auto json = parseJsonObject(file.readAll());
    if (!json) {
        return Result<Instance>::failure(QStringLiteral("Invalid instance config: %1").arg(json.error()));
    }
    QJsonObject object = json.value();
    object.insert(QStringLiteral("versionId"), versionId.trimmed());
    auto written = writeInstanceObject(current.value().directory, object);
    if (!written) {
        return Result<Instance>::failure(written.error());
    }
    Instance updated = current.value();
    updated.versionId = versionId.trimmed();
    return Result<Instance>::success(updated);
}

Result<bool> removeInstance(const QString &dataRoot, const QString &instanceId)
{
    if (dataRoot.trimmed().isEmpty()) {
        return Result<bool>::failure(QStringLiteral("Data directory must not be empty"));
    }
    if (!isSafePathComponent(instanceId)) {
        return Result<bool>::failure(QStringLiteral("Invalid instance id \"%1\"").arg(instanceId));
    }
    const QDir root(QDir(dataRoot.trimmed()).absolutePath());
    auto instance = readInstanceDirectory(root, instanceId);
    if (!instance) {
        return Result<bool>::failure(instance.error());
    }
    // shortcut: no store GC, deleting instances leaves shared objects orphaned until a GC is needed.
    if (!removeTreeWithoutFollowingSymlinks(instance.value().directory)) {
        return Result<bool>::failure(QStringLiteral("Cannot remove instance directory %1").arg(instance.value().directory));
    }
    return Result<bool>::success(true);
}

LaunchPaths makeInstanceLaunchPaths(const QString &dataRoot,
                                    const Instance &instance,
                                    const QString &javaExecutable)
{
    const QDir root(QDir(dataRoot).absolutePath());
    LaunchPaths paths;
    paths.javaExecutable = javaExecutable;
    paths.gameDirectory = instance.gameDirectory;
    paths.assetsDirectory = root.filePath(QStringLiteral("assets"));
    paths.librariesDirectory = root.filePath(QStringLiteral("libraries"));
    paths.nativesDirectory = instance.nativesDirectory;
    paths.versionJar = root.filePath(QStringLiteral("versions/") + instance.versionId + QLatin1Char('/')
                                     + instance.versionId + QStringLiteral(".jar"));
    paths.storeDirectory = root.filePath(QStringLiteral("store"));
    return paths;
}

} // namespace modtaker
