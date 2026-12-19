// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "asset_index.hpp"

#include <QJsonValue>
#include <QRegularExpression>

namespace modtaker {

Result<AssetIndex> AssetIndex::fromJson(const QJsonObject &root)
{
    const QJsonValue objectsValue = root.value(QStringLiteral("objects"));
    if (!objectsValue.isObject()) {
        return Result<AssetIndex>::failure(QStringLiteral("assets.objects must be an object"));
    }

    static const QRegularExpression sha1Pattern(QStringLiteral("^[0-9a-fA-F]{40}$"));
    AssetIndex index;
    const QJsonObject objects = objectsValue.toObject();
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QString context = QStringLiteral("assets.objects.%1").arg(it.key());
        if (!it.value().isObject()) {
            return Result<AssetIndex>::failure(QStringLiteral("%1 must be an object").arg(context));
        }

        const QJsonObject object = it.value().toObject();
        const QJsonValue hashValue = object.value(QStringLiteral("hash"));
        if (!hashValue.isString() || !sha1Pattern.match(hashValue.toString()).hasMatch()) {
            return Result<AssetIndex>::failure(
                QStringLiteral("%1.hash must be a 40-character hex string").arg(context));
        }

        const QJsonValue sizeValue = object.value(QStringLiteral("size"));
        const qint64 size = sizeValue.toInteger(-1);
        if (!sizeValue.isDouble() || size < 0) {
            return Result<AssetIndex>::failure(
                QStringLiteral("%1.size must be a non-negative integer").arg(context));
        }

        AssetObject asset;
        asset.hash = hashValue.toString().toLower();
        asset.size = size;
        index.objects.insert(it.key(), asset);
    }
    return Result<AssetIndex>::success(index);
}

} // namespace modtaker
