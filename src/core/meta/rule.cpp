// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rule.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSysInfo>

namespace modtaker {

Environment Environment::current()
{
    Environment environment;
    const QString kernel = QSysInfo::kernelType();
    if (kernel == QStringLiteral("winnt")) {
        environment.osName = QStringLiteral("windows");
        environment.osVersion = QSysInfo::kernelVersion();
    } else if (kernel == QStringLiteral("darwin")) {
        environment.osName = QStringLiteral("osx");
        environment.osVersion = QSysInfo::productVersion();
    } else {
        environment.osName = kernel.toLower();
        environment.osVersion = QSysInfo::productVersion();
    }

    QString arch = QSysInfo::currentCpuArchitecture();
    if (arch == QStringLiteral("i386") || arch == QStringLiteral("i686")) {
        arch = QStringLiteral("x86");
    }
    environment.arch = arch;
    return environment;
}

bool Rule::matches(const Environment &environment) const
{
    if (os.has_value()) {
        if (!os->name.isEmpty() && os->name != environment.osName) {
            return false;
        }
        if (!os->arch.isEmpty() && os->arch != environment.arch) {
            return false;
        }
        if (!os->version.isEmpty() && !QRegularExpression(os->version).match(environment.osVersion).hasMatch()) {
            return false;
        }
    }

    for (auto it = features.cbegin(); it != features.cend(); ++it) {
        if (environment.features.value(it.key(), false) != it.value()) {
            return false;
        }
    }
    return true;
}

bool rulesAllow(const QList<Rule> &rules, const Environment &environment)
{
    if (rules.isEmpty()) {
        return true;
    }

    bool allowed = false;
    for (const Rule &rule : rules) {
        if (rule.matches(environment)) {
            allowed = rule.allow;
        }
    }
    return allowed;
}

Result<QList<Rule>> parseRules(const QJsonValue &value)
{
    QList<Rule> rules;
    if (value.isUndefined() || value.isNull()) {
        return Result<QList<Rule>>::success(rules);
    }
    if (!value.isArray()) {
        return Result<QList<Rule>>::failure(QStringLiteral("rules must be an array"));
    }

    const QJsonArray array = value.toArray();
    for (qsizetype i = 0; i < array.size(); ++i) {
        const QString context = QStringLiteral("rules[%1]").arg(i);
        if (!array.at(i).isObject()) {
            return Result<QList<Rule>>::failure(QStringLiteral("%1 must be an object").arg(context));
        }

        const QJsonObject object = array.at(i).toObject();
        Rule rule;

        const QJsonValue action = object.value(QStringLiteral("action"));
        if (action == QJsonValue(QStringLiteral("allow"))) {
            rule.allow = true;
        } else if (action == QJsonValue(QStringLiteral("disallow"))) {
            rule.allow = false;
        } else {
            return Result<QList<Rule>>::failure(
                QStringLiteral("%1.action must be \"allow\" or \"disallow\"").arg(context));
        }

        if (object.contains(QStringLiteral("os"))) {
            const QJsonValue osValue = object.value(QStringLiteral("os"));
            if (!osValue.isObject()) {
                return Result<QList<Rule>>::failure(QStringLiteral("%1.os must be an object").arg(context));
            }

            const QJsonObject osObject = osValue.toObject();
            OsRule osRule;
            for (auto it = osObject.begin(); it != osObject.end(); ++it) {
                if (!it.value().isString()) {
                    return Result<QList<Rule>>::failure(
                        QStringLiteral("%1.os.%2 must be a string").arg(context, it.key()));
                }
                const QString fieldValue = it.value().toString();
                if (it.key() == QStringLiteral("name")) {
                    osRule.name = fieldValue;
                } else if (it.key() == QStringLiteral("version")) {
                    osRule.version = fieldValue;
                } else if (it.key() == QStringLiteral("arch")) {
                    osRule.arch = fieldValue;
                } else {
                    return Result<QList<Rule>>::failure(
                        QStringLiteral("%1.os has unsupported field \"%2\"").arg(context, it.key()));
                }
            }

            if (!osRule.version.isEmpty() && !QRegularExpression(osRule.version).isValid()) {
                return Result<QList<Rule>>::failure(
                    QStringLiteral("%1.os.version is not a valid regular expression").arg(context));
            }
            rule.os = osRule;
        }

        if (object.contains(QStringLiteral("features"))) {
            const QJsonValue featuresValue = object.value(QStringLiteral("features"));
            if (!featuresValue.isObject()) {
                return Result<QList<Rule>>::failure(QStringLiteral("%1.features must be an object").arg(context));
            }

            const QJsonObject featuresObject = featuresValue.toObject();
            for (auto it = featuresObject.begin(); it != featuresObject.end(); ++it) {
                if (!it.value().isBool()) {
                    return Result<QList<Rule>>::failure(
                        QStringLiteral("%1.features.%2 must be a boolean").arg(context, it.key()));
                }
                rule.features.insert(it.key(), it.value().toBool());
            }
        }

        rules.append(rule);
    }

    return Result<QList<Rule>>::success(rules);
}

} // namespace modtaker
