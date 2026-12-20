// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "command_builder.hpp"

#include <QDir>
#include <QHash>
#include <QRegularExpression>

namespace modtaker {

namespace {

Result<QString> substituteVariables(const QString &text, const QHash<QString, QString> &variables)
{
    static const QRegularExpression placeholder(QStringLiteral("\\$\\{([^}]+)\\}"));

    QString output;
    qsizetype last = 0;
    QRegularExpressionMatchIterator matches = placeholder.globalMatch(text);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        const QString name = match.captured(1);
        const auto variable = variables.constFind(name);
        if (variable == variables.constEnd()) {
            return Result<QString>::failure(
                QStringLiteral("Unknown placeholder ${%1} in argument \"%2\"").arg(name, text));
        }

        output += text.mid(last, match.capturedStart() - last);
        output += variable.value();
        last = match.capturedEnd();
    }
    output += text.mid(last);
    return Result<QString>::success(output);
}

Result<QStringList> evaluateArguments(const QList<ArgumentEntry> &entries,
                                      const Environment &environment,
                                      const QHash<QString, QString> &variables,
                                      const QString &kind)
{
    QStringList arguments;
    for (const ArgumentEntry &entry : entries) {
        if (!rulesAllow(entry.rules, environment)) {
            continue;
        }

        for (const QString &value : entry.values) {
            auto substituted = substituteVariables(value, variables);
            if (!substituted) {
                return Result<QStringList>::failure(QStringLiteral("%1: %2").arg(kind, substituted.error()));
            }
            arguments.append(substituted.value());
        }
    }
    return Result<QStringList>::success(arguments);
}

} // namespace

Result<LaunchCommand> buildLaunchCommand(const VersionInfo &version,
                                         const Environment &environment,
                                         const Account &account,
                                         const ResolvedLibraries &libraries,
                                         const LaunchPaths &paths,
                                         const LaunchOptions &options)
{
    if (paths.javaExecutable.isEmpty()) {
        return Result<LaunchCommand>::failure(QStringLiteral("Java executable path is empty"));
    }
    if (paths.gameDirectory.isEmpty() || paths.assetsDirectory.isEmpty() || paths.librariesDirectory.isEmpty()
        || paths.nativesDirectory.isEmpty() || paths.versionJar.isEmpty()) {
        return Result<LaunchCommand>::failure(QStringLiteral("Launch paths must not be empty"));
    }
    if (options.width < 0 || options.height < 0 || (options.width > 0) != (options.height > 0)) {
        return Result<LaunchCommand>::failure(QStringLiteral("Width and height must both be positive or both be zero"));
    }

    Environment launchEnvironment = environment;
    const bool customResolution = options.width > 0 && options.height > 0;
    launchEnvironment.features.insert(QStringLiteral("has_custom_resolution"), customResolution);

    const QString separator = environment.osName == QStringLiteral("windows") ? QStringLiteral(";") : QStringLiteral(":");

    QStringList classpathEntries;
    const QDir librariesDirectory(paths.librariesDirectory);
    for (const ResolvedArtifact &artifact : libraries.classpath) {
        classpathEntries.append(librariesDirectory.filePath(artifact.relativePath));
    }
    classpathEntries.append(paths.versionJar);

    QHash<QString, QString> variables;
    variables.insert(QStringLiteral("auth_player_name"), account.username);
    variables.insert(QStringLiteral("auth_uuid"), account.uuid);
    variables.insert(QStringLiteral("auth_access_token"), account.accessToken);
    variables.insert(QStringLiteral("auth_session"), account.accessToken + QLatin1Char(':') + account.uuid);
    variables.insert(QStringLiteral("user_type"), account.userType);
    variables.insert(QStringLiteral("user_properties"), QStringLiteral("{}"));
    variables.insert(QStringLiteral("version_name"), version.id);
    variables.insert(QStringLiteral("version_type"), version.type);
    variables.insert(QStringLiteral("game_directory"), paths.gameDirectory);
    variables.insert(QStringLiteral("assets_root"), paths.assetsDirectory);
    variables.insert(QStringLiteral("assets_index_name"), version.assetIndex.id);
    variables.insert(QStringLiteral("natives_directory"), paths.nativesDirectory);
    variables.insert(QStringLiteral("library_directory"), paths.librariesDirectory);
    variables.insert(QStringLiteral("launcher_name"), options.launcherName);
    variables.insert(QStringLiteral("launcher_version"), options.launcherVersion);
    variables.insert(QStringLiteral("classpath"), classpathEntries.join(separator));
    variables.insert(QStringLiteral("classpath_separator"), separator);
    variables.insert(QStringLiteral("clientid"), options.clientId);
    variables.insert(QStringLiteral("auth_xuid"), options.xuid);
    variables.insert(QStringLiteral("resolution_width"), QString::number(options.width));
    variables.insert(QStringLiteral("resolution_height"), QString::number(options.height));

    auto jvmArgs = evaluateArguments(version.arguments.jvm, launchEnvironment, variables, QStringLiteral("jvm argument"));
    if (!jvmArgs) {
        return Result<LaunchCommand>::failure(jvmArgs.error());
    }
    QStringList effectiveJvmArgs = jvmArgs.value();
    if (effectiveJvmArgs.isEmpty()) {
        static const QList<ArgumentEntry> legacyJvmArgs{
            ArgumentEntry{{}, QStringList{QStringLiteral("-Djava.library.path=${natives_directory}")}},
            ArgumentEntry{{}, QStringList{QStringLiteral("-Dminecraft.launcher.brand=${launcher_name}")}},
            ArgumentEntry{{}, QStringList{QStringLiteral("-Dminecraft.launcher.version=${launcher_version}")}},
            ArgumentEntry{{}, QStringList{QStringLiteral("-cp"), QStringLiteral("${classpath}")}},
        };
        auto fallback = evaluateArguments(legacyJvmArgs, launchEnvironment, variables, QStringLiteral("jvm argument"));
        if (!fallback) {
            return Result<LaunchCommand>::failure(fallback.error());
        }
        effectiveJvmArgs = fallback.value();
    }
    auto gameArgs = evaluateArguments(version.arguments.game, launchEnvironment, variables, QStringLiteral("game argument"));
    if (!gameArgs) {
        return Result<LaunchCommand>::failure(gameArgs.error());
    }

    LaunchCommand command;
    command.program = paths.javaExecutable;
    command.workingDirectory = paths.gameDirectory;

    command.arguments.append(options.extraJvmArgs);
    command.arguments.append(effectiveJvmArgs);
    command.arguments.append(version.mainClass);
    command.arguments.append(gameArgs.value());
    command.arguments.append(options.extraGameArgs);
    return Result<LaunchCommand>::success(command);
}

} // namespace modtaker
