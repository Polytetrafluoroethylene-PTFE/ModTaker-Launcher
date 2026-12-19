// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QJsonDocument>

#include "common/result.hpp"
#include "meta/asset_index.hpp"

using namespace modtaker;

namespace {

Result<AssetIndex> parseIndex(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return Result<AssetIndex>::failure(QStringLiteral("JSON root is not an object"));
    }
    return AssetIndex::fromJson(document.object());
}

} // namespace

class AssetIndexTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesObjects();
    void rejectsInvalidIndexes();
};

void AssetIndexTest::parsesObjects()
{
    const auto index = parseIndex(R"({
        "objects": {
            "sounds/a.ogg": {"hash": "0123456789ABCDEF0123456789abcdef01234567", "size": 42},
            "textures/x.png": {"hash": "89abcdef0123456789abcdef0123456789abcdef", "size": 0}
        }
    })");
    QVERIFY2(index.isOk(), qPrintable(index.error()));
    QCOMPARE(index.value().objects.size(), 2);

    const AssetObject a = index.value().objects.value(QStringLiteral("sounds/a.ogg"));
    QCOMPARE(a.hash, QStringLiteral("0123456789abcdef0123456789abcdef01234567"));
    QCOMPARE(a.size, qint64(42));

    const AssetObject b = index.value().objects.value(QStringLiteral("textures/x.png"));
    QCOMPARE(b.hash, QStringLiteral("89abcdef0123456789abcdef0123456789abcdef"));
    QCOMPARE(b.size, qint64(0));

    const auto empty = parseIndex(R"({"objects": {}})");
    QVERIFY(empty.isOk());
    QVERIFY(empty.value().objects.isEmpty());
}

void AssetIndexTest::rejectsInvalidIndexes()
{
    QVERIFY(!parseIndex(R"({})").isOk());
    QVERIFY(!parseIndex(R"({"objects": []})").isOk());
    QVERIFY(!parseIndex(R"({"objects": {"a": "hash"}})").isOk());
    QVERIFY(!parseIndex(R"({"objects": {"a": {"hash": "../../evil", "size": 1}}})").isOk());
    QVERIFY(!parseIndex(R"({"objects": {"a": {"hash": "0123456789abcdef", "size": 1}}})").isOk());
    QVERIFY(!parseIndex(R"({"objects": {"a": {"hash": "0123456789abcdef0123456789abcdef01234567"}}})").isOk());
    QVERIFY(!parseIndex(R"({"objects": {"a": {"hash": "0123456789abcdef0123456789abcdef01234567", "size": -1}}})").isOk());
    QVERIFY(!parseIndex(R"({"objects": {"a": {"hash": "0123456789abcdef0123456789abcdef01234567", "size": "12"}}})").isOk());
}

QTEST_GUILESS_MAIN(AssetIndexTest)

#include "tst_asset_index.moc"
