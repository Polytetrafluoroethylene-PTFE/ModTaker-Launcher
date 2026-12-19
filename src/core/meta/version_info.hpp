// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"
#include "meta/rule.hpp"

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <optional>

namespace modtaker {

struct ArtifactInfo {
    QString path;
    QString url;
    QString sha1;
    qint64 size = 0;
};

struct AssetIndexInfo {
    QString id;
    QString url;
    QString sha1;
    qint64 size = 0;
    qint64 totalSize = 0;
};

struct LibraryInfo {
    QString name;
    std::optional<ArtifactInfo> artifact;
    QMap<QString, ArtifactInfo> classifiers;
    QMap<QString, QString> natives;
    QList<Rule> rules;
};

struct ArgumentEntry {
    QList<Rule> rules;
    QStringList values;
};

struct ArgumentsInfo {
    QList<ArgumentEntry> game;
    QList<ArgumentEntry> jvm;
};

struct JavaVersionInfo {
    QString component;
    int majorVersion = 0;
};

struct VersionInfo {
    QString id;
    QString type;
    QString mainClass;
    QString assets;
    AssetIndexInfo assetIndex;
    ArtifactInfo client;
    JavaVersionInfo javaVersion;
    QList<LibraryInfo> libraries;
    ArgumentsInfo arguments;

    static Result<VersionInfo> fromJson(const QJsonObject &root);
};

} // namespace modtaker
