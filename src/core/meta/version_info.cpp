// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "version_info.hpp"

#include "common/path_validation.hpp"
#include "meta/maven_coordinate.hpp"

#include <QJsonArray>
#include <QRegularExpression>

namespace modtaker {

namespace {

Result<QString> requireString(const QJsonObject &object, const QString &key, const QString &context)
{
    const QJsonValue value = object.value(key);
    if (!value.isString() || value.toString().isEmpty()) {
        return Result<QString>::failure(QStringLiteral("%1.%2 must be a non-empty string").arg(context, key));
    }
    return Result<QString>::success(value.toString());
}

Result<QString> optionalString(const QJsonObject &object, const QString &key, const QString &context)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined() || value.isNull()) {
        return Result<QString>::success(QString());
    }
    if (!value.isString()) {
        return Result<QString>::failure(QStringLiteral("%1.%2 must be a string").arg(context, key));
    }
    return Result<QString>::success(value.toString());
}

Result<qint64> requireSize(const QJsonObject &object, const QString &key, const QString &context)
{
    const QJsonValue value = object.value(key);
    if (!value.isDouble()) {
        return Result<qint64>::failure(QStringLiteral("%1.%2 must be a non-negative integer").arg(context, key));
    }
    const qint64 size = value.toInteger(-1);
    if (size < 0) {
        return Result<qint64>::failure(QStringLiteral("%1.%2 must be a non-negative integer").arg(context, key));
    }
    return Result<qint64>::success(size);
}

Result<ArtifactInfo> parseArtifact(const QJsonValue &value, const QString &context)
{
    if (!value.isObject()) {
        return Result<ArtifactInfo>::failure(QStringLiteral("%1 must be an object").arg(context));
    }

    const QJsonObject object = value.toObject();
    ArtifactInfo artifact;

    auto path = optionalString(object, QStringLiteral("path"), context);
    if (!path) {
        return Result<ArtifactInfo>::failure(path.error());
    }
    auto url = requireString(object, QStringLiteral("url"), context);
    if (!url) {
        return Result<ArtifactInfo>::failure(url.error());
    }
    auto sha1 = requireString(object, QStringLiteral("sha1"), context);
    if (!sha1) {
        return Result<ArtifactInfo>::failure(sha1.error());
    }
    auto size = requireSize(object, QStringLiteral("size"), context);
    if (!size) {
        return Result<ArtifactInfo>::failure(size.error());
    }

    artifact.path = path.value();
    artifact.url = url.value();
    artifact.sha1 = sha1.value();
    artifact.size = size.value();
    return Result<ArtifactInfo>::success(artifact);
}

Result<AssetIndexInfo> parseAssetIndex(const QJsonValue &value)
{
    if (!value.isObject()) {
        return Result<AssetIndexInfo>::failure(QStringLiteral("version.assetIndex must be an object"));
    }

    const QJsonObject object = value.toObject();
    AssetIndexInfo index;

    auto id = requireString(object, QStringLiteral("id"), QStringLiteral("version.assetIndex"));
    if (!id) {
        return Result<AssetIndexInfo>::failure(id.error());
    }
    if (!isSafePathComponent(id.value())) {
        return Result<AssetIndexInfo>::failure(
            QStringLiteral("version.assetIndex.id is not a safe path component"));
    }
    auto artifact = parseArtifact(value, QStringLiteral("version.assetIndex"));
    if (!artifact) {
        return Result<AssetIndexInfo>::failure(artifact.error());
    }

    index.id = id.value();
    index.url = artifact.value().url;
    index.sha1 = artifact.value().sha1;
    index.size = artifact.value().size;
    if (object.contains(QStringLiteral("totalSize"))) {
        auto totalSize = requireSize(object, QStringLiteral("totalSize"), QStringLiteral("version.assetIndex"));
        if (!totalSize) {
            return Result<AssetIndexInfo>::failure(totalSize.error());
        }
        index.totalSize = totalSize.value();
    }
    return Result<AssetIndexInfo>::success(index);
}

Result<LibraryInfo> parseLibrary(const QJsonValue &value, qsizetype index)
{
    const QString context = QStringLiteral("libraries[%1]").arg(index);
    if (!value.isObject()) {
        return Result<LibraryInfo>::failure(QStringLiteral("%1 must be an object").arg(context));
    }

    const QJsonObject object = value.toObject();
    LibraryInfo library;

    auto name = requireString(object, QStringLiteral("name"), context);
    if (!name) {
        return Result<LibraryInfo>::failure(name.error());
    }
    library.name = name.value();

    auto rules = parseRules(object.value(QStringLiteral("rules")));
    if (!rules) {
        return Result<LibraryInfo>::failure(QStringLiteral("%1.rules: %2").arg(context, rules.error()));
    }
    library.rules = rules.value();

    const QJsonValue downloadsValue = object.value(QStringLiteral("downloads"));
    if (downloadsValue.isUndefined() || downloadsValue.isNull()) {
        if (!object.contains(QStringLiteral("url")) || !object.contains(QStringLiteral("sha1"))) {
            return Result<LibraryInfo>::failure(
                QStringLiteral("%1.downloads must be an object (or Maven fields url and sha1)").arg(context));
        }
        auto url = requireString(object, QStringLiteral("url"), context);
        if (!url) {
            return Result<LibraryInfo>::failure(url.error());
        }
        auto sha1 = requireString(object, QStringLiteral("sha1"), context);
        if (!sha1) {
            return Result<LibraryInfo>::failure(sha1.error());
        }
        auto coordinate = MavenCoordinate::parse(library.name);
        if (!coordinate) {
            return Result<LibraryInfo>::failure(
                QStringLiteral("%1.name: %2").arg(context, coordinate.error()));
        }

        QString baseUrl = url.value();
        if (!baseUrl.endsWith(QLatin1Char('/'))) {
            baseUrl += QLatin1Char('/');
        }
        ArtifactInfo artifact;
        artifact.path = coordinate.value().relativePath();
        artifact.url = baseUrl + artifact.path;
        artifact.sha1 = sha1.value();
        artifact.size = -1;
        if (object.contains(QStringLiteral("size")) && !object.value(QStringLiteral("size")).isNull()) {
            auto size = requireSize(object, QStringLiteral("size"), context);
            if (!size) {
                return Result<LibraryInfo>::failure(size.error());
            }
            artifact.size = size.value();
        }
        library.artifact = artifact;
    } else {
        if (!downloadsValue.isObject()) {
            return Result<LibraryInfo>::failure(QStringLiteral("%1.downloads must be an object").arg(context));
        }
        const QJsonObject downloads = downloadsValue.toObject();

        if (downloads.contains(QStringLiteral("artifact"))) {
            auto artifact = parseArtifact(downloads.value(QStringLiteral("artifact")), context + QStringLiteral(".downloads.artifact"));
            if (!artifact) {
                return Result<LibraryInfo>::failure(artifact.error());
            }
            library.artifact = artifact.value();
        }

        if (downloads.contains(QStringLiteral("classifiers"))) {
            const QJsonValue classifiersValue = downloads.value(QStringLiteral("classifiers"));
            if (!classifiersValue.isObject()) {
                return Result<LibraryInfo>::failure(QStringLiteral("%1.downloads.classifiers must be an object").arg(context));
            }
            const QJsonObject classifiers = classifiersValue.toObject();
            for (auto it = classifiers.begin(); it != classifiers.end(); ++it) {
                auto artifact = parseArtifact(
                    it.value(), QStringLiteral("%1.downloads.classifiers.%2").arg(context, it.key()));
                if (!artifact) {
                    return Result<LibraryInfo>::failure(artifact.error());
                }
                library.classifiers.insert(it.key(), artifact.value());
            }
        }

        if (!library.artifact.has_value() && library.classifiers.isEmpty()) {
            return Result<LibraryInfo>::failure(
                QStringLiteral("%1.downloads must contain an artifact or classifiers").arg(context));
        }
    }

    if (object.contains(QStringLiteral("natives"))) {
        const QJsonValue nativesValue = object.value(QStringLiteral("natives"));
        if (!nativesValue.isObject()) {
            return Result<LibraryInfo>::failure(QStringLiteral("%1.natives must be an object").arg(context));
        }
        const QJsonObject natives = nativesValue.toObject();
        for (auto it = natives.begin(); it != natives.end(); ++it) {
            if (!it.value().isString() || it.value().toString().isEmpty()) {
                return Result<LibraryInfo>::failure(
                    QStringLiteral("%1.natives.%2 must be a non-empty string").arg(context, it.key()));
            }
            library.natives.insert(it.key(), it.value().toString());
        }
    }

    return Result<LibraryInfo>::success(library);
}

Result<QStringList> parseArgumentValues(const QJsonValue &value, const QString &context)
{
    QStringList values;
    if (value.isString()) {
        values.append(value.toString());
        return Result<QStringList>::success(values);
    }
    if (!value.isArray()) {
        return Result<QStringList>::failure(QStringLiteral("%1 must be a string or an array of strings").arg(context));
    }

    const QJsonArray array = value.toArray();
    for (qsizetype i = 0; i < array.size(); ++i) {
        if (!array.at(i).isString()) {
            return Result<QStringList>::failure(
                QStringLiteral("%1[%2] must be a string").arg(context).arg(i));
        }
        values.append(array.at(i).toString());
    }
    return Result<QStringList>::success(values);
}

Result<QList<ArgumentEntry>> parseArgumentEntries(const QJsonValue &value, const QString &context)
{
    if (!value.isArray()) {
        return Result<QList<ArgumentEntry>>::failure(QStringLiteral("%1 must be an array").arg(context));
    }

    QList<ArgumentEntry> entries;
    const QJsonArray array = value.toArray();
    for (qsizetype i = 0; i < array.size(); ++i) {
        const QString itemContext = QStringLiteral("%1[%2]").arg(context).arg(i);
        const QJsonValue item = array.at(i);
        ArgumentEntry entry;

        if (item.isString()) {
            entry.values.append(item.toString());
        } else if (item.isObject()) {
            const QJsonObject object = item.toObject();
            auto rules = parseRules(object.value(QStringLiteral("rules")));
            if (!rules) {
                return Result<QList<ArgumentEntry>>::failure(
                    QStringLiteral("%1.rules: %2").arg(itemContext, rules.error()));
            }
            entry.rules = rules.value();

            if (!object.contains(QStringLiteral("value"))) {
                return Result<QList<ArgumentEntry>>::failure(QStringLiteral("%1.value is missing").arg(itemContext));
            }
            auto values = parseArgumentValues(object.value(QStringLiteral("value")), itemContext + QStringLiteral(".value"));
            if (!values) {
                return Result<QList<ArgumentEntry>>::failure(values.error());
            }
            entry.values = values.value();
        } else {
            return Result<QList<ArgumentEntry>>::failure(
                QStringLiteral("%1 must be a string or an object").arg(itemContext));
        }

        entries.append(entry);
    }
    return Result<QList<ArgumentEntry>>::success(entries);
}

} // namespace

Result<VersionInfo> VersionInfo::fromJson(const QJsonObject &root)
{
    const QString context = QStringLiteral("version");
    VersionInfo version;

    auto id = requireString(root, QStringLiteral("id"), context);
    if (!id) {
        return Result<VersionInfo>::failure(id.error());
    }
    auto type = requireString(root, QStringLiteral("type"), context);
    if (!type) {
        return Result<VersionInfo>::failure(type.error());
    }
    auto mainClass = requireString(root, QStringLiteral("mainClass"), context);
    if (!mainClass) {
        return Result<VersionInfo>::failure(mainClass.error());
    }
    auto assets = requireString(root, QStringLiteral("assets"), context);
    if (!assets) {
        return Result<VersionInfo>::failure(assets.error());
    }

    auto assetIndex = parseAssetIndex(root.value(QStringLiteral("assetIndex")));
    if (!assetIndex) {
        return Result<VersionInfo>::failure(assetIndex.error());
    }

    const QJsonValue downloadsValue = root.value(QStringLiteral("downloads"));
    if (!downloadsValue.isObject()) {
        return Result<VersionInfo>::failure(QStringLiteral("version.downloads must be an object"));
    }
    const QJsonObject downloads = downloadsValue.toObject();
    auto client = parseArtifact(downloads.value(QStringLiteral("client")), QStringLiteral("version.downloads.client"));
    if (!client) {
        return Result<VersionInfo>::failure(client.error());
    }

    const QJsonValue javaValue = root.value(QStringLiteral("javaVersion"));
    if (!javaValue.isObject()) {
        return Result<VersionInfo>::failure(QStringLiteral("version.javaVersion must be an object"));
    }
    const QJsonObject javaObject = javaValue.toObject();
    const QJsonValue majorValue = javaObject.value(QStringLiteral("majorVersion"));
    if (!majorValue.isDouble() || majorValue.toInt(-1) <= 0) {
        return Result<VersionInfo>::failure(QStringLiteral("version.javaVersion.majorVersion must be a positive integer"));
    }
    auto component = optionalString(javaObject, QStringLiteral("component"), QStringLiteral("version.javaVersion"));
    if (!component) {
        return Result<VersionInfo>::failure(component.error());
    }

    const QJsonValue librariesValue = root.value(QStringLiteral("libraries"));
    if (!librariesValue.isArray()) {
        return Result<VersionInfo>::failure(QStringLiteral("version.libraries must be an array"));
    }
    const QJsonArray librariesArray = librariesValue.toArray();
    for (qsizetype i = 0; i < librariesArray.size(); ++i) {
        auto library = parseLibrary(librariesArray.at(i), i);
        if (!library) {
            return Result<VersionInfo>::failure(library.error());
        }
        version.libraries.append(library.value());
    }

    QList<ArgumentEntry> game;
    QList<ArgumentEntry> jvm;
    if (root.contains(QStringLiteral("arguments"))) {
        const QJsonValue argumentsValue = root.value(QStringLiteral("arguments"));
        if (!argumentsValue.isObject()) {
            return Result<VersionInfo>::failure(QStringLiteral("version.arguments must be an object"));
        }
        const QJsonObject argumentsObject = argumentsValue.toObject();

        auto parsedGame = parseArgumentEntries(argumentsObject.value(QStringLiteral("game")), QStringLiteral("version.arguments.game"));
        if (!parsedGame) {
            return Result<VersionInfo>::failure(parsedGame.error());
        }
        auto parsedJvm = parseArgumentEntries(argumentsObject.value(QStringLiteral("jvm")), QStringLiteral("version.arguments.jvm"));
        if (!parsedJvm) {
            return Result<VersionInfo>::failure(parsedJvm.error());
        }
        game = parsedGame.value();
        jvm = parsedJvm.value();
    } else {
        const QJsonValue legacyValue = root.value(QStringLiteral("minecraftArguments"));
        if (!legacyValue.isString()) {
            return Result<VersionInfo>::failure(
                QStringLiteral("version.arguments or version.minecraftArguments is required"));
        }
        const QString legacy = legacyValue.toString().trimmed();
        if (legacy.isEmpty()) {
            return Result<VersionInfo>::failure(QStringLiteral("version.minecraftArguments must not be empty"));
        }
        ArgumentEntry entry;
        entry.values = legacy.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        game.append(entry);
    }

    version.id = id.value();
    version.type = type.value();
    version.mainClass = mainClass.value();
    version.assets = assets.value();
    version.assetIndex = assetIndex.value();
    version.client = client.value();
    version.javaVersion.component = component.value();
    version.javaVersion.majorVersion = majorValue.toInt();
    version.arguments.game = game;
    version.arguments.jvm = jvm;

    return Result<VersionInfo>::success(version);
}

} // namespace modtaker
