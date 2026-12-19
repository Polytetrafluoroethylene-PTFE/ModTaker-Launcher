// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include "accounts/account.hpp"

class OfflineAccountTest : public QObject
{
    Q_OBJECT

private slots:
    void generatesUuidLikeMinecraft();
};

void OfflineAccountTest::generatesUuidLikeMinecraft()
{
    const modtaker::Account account = modtaker::makeOfflineAccount(QStringLiteral("Notch"));

    QCOMPARE(account.username, QStringLiteral("Notch"));
    QCOMPARE(account.uuid, QStringLiteral("b50ad385-829d-3141-a216-7e7d7539ba7f"));
    QCOMPARE(account.accessToken, QStringLiteral("0"));
    QCOMPARE(account.userType, QStringLiteral("legacy"));
}

QTEST_GUILESS_MAIN(OfflineAccountTest)

#include "tst_offline_account.moc"
