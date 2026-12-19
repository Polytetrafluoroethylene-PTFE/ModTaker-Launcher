// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

namespace modtaker {

struct Account {
    QString username;
    QString uuid;
    QString accessToken;
    QString userType;
};

Account makeOfflineAccount(const QString &username);

} // namespace modtaker
