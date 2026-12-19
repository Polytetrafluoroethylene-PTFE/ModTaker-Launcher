// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "account.hpp"

#include <QCryptographicHash>
#include <QUuid>

namespace modtaker {

Account makeOfflineAccount(const QString &username)
{
    QByteArray digest = QCryptographicHash::hash(
        QByteArray("OfflinePlayer:") + username.toUtf8(), QCryptographicHash::Md5);
    digest[6] = static_cast<char>((digest[6] & 0x0f) | 0x30);
    digest[8] = static_cast<char>((digest[8] & 0x3f) | 0x80);

    return {
        username,
        QUuid::fromRfc4122(digest).toString(QUuid::WithoutBraces),
        QStringLiteral("0"),
        QStringLiteral("legacy"),
    };
}

} // namespace modtaker
