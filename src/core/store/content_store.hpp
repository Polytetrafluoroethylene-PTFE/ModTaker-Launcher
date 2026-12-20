// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/result.hpp"

#include <QByteArray>
#include <QString>

namespace modtaker {

class ContentStore
{
public:
    explicit ContentStore(QString root);

    QString root() const { return m_root; }
    QString objectPath(const QString &sha1) const;
    bool hasValidObject(const QString &sha1) const;

    Result<QString> storeBytes(const QByteArray &data, const QString &expectedSha1);
    Result<QString> storeFile(const QString &sourcePath, const QString &expectedSha1, bool moveSource = false);
    Result<QString> linkObject(const QString &sha1, const QString &linkPath, bool replaceExisting = false);

    static bool isValidSha1(const QString &sha1);

private:
    QString m_root;
};

} // namespace modtaker
