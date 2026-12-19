// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QJsonDocument>
#include "meta/rule.hpp"

using namespace modtaker;

namespace {

Environment makeEnvironment(const QString &osName,
                            const QString &arch = QStringLiteral("x86_64"),
                            const QMap<QString, bool> &features = {})
{
    Environment environment;
    environment.osName = osName;
    environment.osVersion = QStringLiteral("10.0.19045");
    environment.arch = arch;
    environment.features = features;
    return environment;
}

QList<Rule> validRules(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    auto rules = parseRules(document.array());
    if (!rules) {
        qWarning() << rules.error();
        return {};
    }
    return rules.value();
}

Result<QList<Rule>> parseRawRules(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (document.isObject()) {
        return parseRules(document.object());
    }
    return parseRules(document.array());
}

} // namespace

class RulesTest : public QObject
{
    Q_OBJECT

private slots:
    void noRulesAllowsEverything();
    void allowOnlyMatchingOs();
    void lastMatchingRuleWins();
    void evaluateOsArchAndVersion();
    void evaluateFeatures();
    void rejectsInvalidRules();
};

void RulesTest::noRulesAllowsEverything()
{
    QVERIFY(rulesAllow({}, makeEnvironment(QStringLiteral("linux"))));
    QVERIFY(rulesAllow({}, makeEnvironment(QStringLiteral("windows"))));
}

void RulesTest::allowOnlyMatchingOs()
{
    const auto rules = validRules(R"([{"action": "allow", "os": {"name": "linux"}}])");
    QCOMPARE(rules.size(), 1);
    QVERIFY(rulesAllow(rules, makeEnvironment(QStringLiteral("linux"))));
    QVERIFY(!rulesAllow(rules, makeEnvironment(QStringLiteral("windows"))));
    QVERIFY(!rulesAllow(rules, makeEnvironment(QStringLiteral("osx"))));
}

void RulesTest::lastMatchingRuleWins()
{
    const auto allowAllDisallowOsx = validRules(
        R"([{"action": "allow"}, {"action": "disallow", "os": {"name": "osx"}}])");
    QVERIFY(rulesAllow(allowAllDisallowOsx, makeEnvironment(QStringLiteral("linux"))));
    QVERIFY(rulesAllow(allowAllDisallowOsx, makeEnvironment(QStringLiteral("windows"))));
    QVERIFY(!rulesAllow(allowAllDisallowOsx, makeEnvironment(QStringLiteral("osx"))));

    const auto disallowAllAllowLinux = validRules(
        R"([{"action": "disallow"}, {"action": "allow", "os": {"name": "linux"}}])");
    QVERIFY(rulesAllow(disallowAllAllowLinux, makeEnvironment(QStringLiteral("linux"))));
    QVERIFY(!rulesAllow(disallowAllAllowLinux, makeEnvironment(QStringLiteral("windows"))));

    const auto nonMatchingAllow = validRules(R"([{"action": "disallow"}, {"action": "allow", "os": {"name": "osx"}}])");
    QVERIFY(!rulesAllow(nonMatchingAllow, makeEnvironment(QStringLiteral("linux"))));
}

void RulesTest::evaluateOsArchAndVersion()
{
    const auto rules = validRules(
        R"([{"action": "allow", "os": {"name": "windows", "arch": "x86", "version": "^10\."}}])");
    QVERIFY(rulesAllow(rules, makeEnvironment(QStringLiteral("windows"), QStringLiteral("x86"))));
    QVERIFY(!rulesAllow(rules, makeEnvironment(QStringLiteral("windows"), QStringLiteral("x86_64"))));
    QVERIFY(!rulesAllow(rules, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86"))));

    Environment newerWindows = makeEnvironment(QStringLiteral("windows"), QStringLiteral("x86"));
    newerWindows.osVersion = QStringLiteral("11.0.22000");
    QVERIFY(!rulesAllow(rules, newerWindows));
}

void RulesTest::evaluateFeatures()
{
    const auto demoOnly = validRules(R"([{"action": "allow", "features": {"is_demo_user": true}}])");
    QVERIFY(!rulesAllow(demoOnly, makeEnvironment(QStringLiteral("linux"))));
    QVERIFY(rulesAllow(demoOnly, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86_64"),
                                                 {{QStringLiteral("is_demo_user"), true}})));

    const auto demoDisabled = validRules(R"([{"action": "allow", "features": {"is_demo_user": false}}])");
    QVERIFY(rulesAllow(demoDisabled, makeEnvironment(QStringLiteral("linux"))));
    QVERIFY(!rulesAllow(demoDisabled, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86_64"),
                                                      {{QStringLiteral("is_demo_user"), true}})));

    const auto twoFeatures = validRules(
        R"([{"action": "allow", "features": {"has_custom_resolution": true, "is_demo_user": true}}])");
    QVERIFY(!rulesAllow(twoFeatures, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86_64"),
                                                     {{QStringLiteral("has_custom_resolution"), true}})));
    QVERIFY(rulesAllow(twoFeatures, makeEnvironment(QStringLiteral("linux"), QStringLiteral("x86_64"),
                                                    {{QStringLiteral("has_custom_resolution"), true},
                                                     {QStringLiteral("is_demo_user"), true}})));
}

void RulesTest::rejectsInvalidRules()
{
    QVERIFY(!parseRawRules(R"({"action": "allow"})").isOk());
    QVERIFY(!parseRawRules(R"([{"action": "maybe"}])").isOk());
    QVERIFY(!parseRawRules(R"([{"action": "allow", "os": "linux"}])").isOk());
    QVERIFY(!parseRawRules(R"([{"action": "allow", "os": {"versionRange": {"min": "1"}}}])").isOk());
    QVERIFY(!parseRawRules(QByteArrayLiteral("[{\"action\": \"allow\", \"os\": {\"version\": \"(\"}}]")).isOk());
    QVERIFY(!parseRawRules(R"([{"action": "allow", "features": {"is_demo_user": "yes"}}])").isOk());

    const auto empty = parseRawRules(R"([])");
    QVERIFY(empty.isOk());
    QVERIFY(empty.value().isEmpty());
}

QTEST_GUILESS_MAIN(RulesTest)

#include "tst_rules.moc"
