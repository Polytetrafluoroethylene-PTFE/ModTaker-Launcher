// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "java_locator.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include <optional>

namespace modtaker {

namespace {

QString javaExecutableName()
{
#ifdef Q_OS_WIN
    return QStringLiteral("java.exe");
#else
    return QStringLiteral("java");
#endif
}

void appendUnique(QStringList &homes, const QString &home)
{
    if (home.isEmpty()) {
        return;
    }
    const QString cleaned = QDir::cleanPath(home);
    if (!homes.contains(cleaned)) {
        homes.append(cleaned);
    }
}

void appendSubdirectories(QStringList &homes, const QString &root, const QString &suffix = QString())
{
    const QDir directory(root);
    if (!directory.exists()) {
        return;
    }
    const QStringList entries = directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &entry : entries) {
        QString home = directory.filePath(entry);
        if (!suffix.isEmpty()) {
            home = directory.filePath(entry + QLatin1Char('/') + suffix);
        }
        appendUnique(homes, home);
    }
}

} // namespace

Result<int> parseJavaMajorVersion(const QString &version)
{
    const QRegularExpression pattern(QStringLiteral("^(\\d+)(?:\\.(\\d+))?"));
    const QRegularExpressionMatch match = pattern.match(version.trimmed());
    if (!match.hasMatch()) {
        return Result<int>::failure(QStringLiteral("Invalid Java version \"%1\"").arg(version));
    }

    const int first = match.captured(1).toInt();
    int major = first;
    if (first == 1) {
        if (match.captured(2).isEmpty()) {
            return Result<int>::failure(QStringLiteral("Invalid Java version \"%1\"").arg(version));
        }
        major = match.captured(2).toInt();
    }
    if (major <= 0) {
        return Result<int>::failure(QStringLiteral("Invalid Java version \"%1\"").arg(version));
    }
    return Result<int>::success(major);
}

Result<JavaRuntime> readJavaRuntime(const QString &homePath)
{
    const QDir home(homePath);
    const QString executable = home.filePath(QStringLiteral("bin/") + javaExecutableName());
    if (!QFileInfo(executable).isFile()) {
        return Result<JavaRuntime>::failure(QStringLiteral("Java executable not found at %1").arg(executable));
    }

    QFile release(home.filePath(QStringLiteral("release")));
    if (!release.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return Result<JavaRuntime>::failure(QStringLiteral("release file not found in %1").arg(homePath));
    }

    const QString contents = QString::fromUtf8(release.readAll());
    const QStringList lines = contents.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (!line.startsWith(QStringLiteral("JAVA_VERSION="))) {
            continue;
        }

        QString version = line.mid(QStringLiteral("JAVA_VERSION=").size()).trimmed();
        if (version.size() >= 2 && version.startsWith(QLatin1Char('"')) && version.endsWith(QLatin1Char('"'))) {
            version = version.mid(1, version.size() - 2);
        }

        auto major = parseJavaMajorVersion(version);
        if (!major) {
            return Result<JavaRuntime>::failure(QStringLiteral("%1 in %2").arg(major.error(), homePath));
        }

        JavaRuntime runtime;
        runtime.homePath = home.absolutePath();
        runtime.executablePath = QFileInfo(executable).absoluteFilePath();
        runtime.majorVersion = major.value();
        return Result<JavaRuntime>::success(runtime);
    }

    return Result<JavaRuntime>::failure(QStringLiteral("JAVA_VERSION not found in release file of %1").arg(homePath));
}

Result<JavaRuntime> locateJava(int requiredMajor, const QStringList &candidateHomes)
{
    if (requiredMajor <= 0) {
        return Result<JavaRuntime>::failure(QStringLiteral("Required Java major version must be positive"));
    }

    std::optional<JavaRuntime> newerRuntime;
    QStringList foundMajors;

    for (const QString &home : candidateHomes) {
        auto runtime = readJavaRuntime(home);
        if (!runtime) {
            continue;
        }

        const int major = runtime.value().majorVersion;
        if (major == requiredMajor) {
            return runtime;
        }
        if (major > requiredMajor && !newerRuntime.has_value()) {
            newerRuntime = runtime.value();
        }
        const QString majorText = QString::number(major);
        if (!foundMajors.contains(majorText)) {
            foundMajors.append(majorText);
        }
    }

    if (newerRuntime.has_value()) {
        return Result<JavaRuntime>::success(*newerRuntime);
    }

    QString message = QStringLiteral("Java %1 is required but was not found").arg(requiredMajor);
    if (!foundMajors.isEmpty()) {
        message += QStringLiteral(" (found: %1)").arg(foundMajors.join(QStringLiteral(", ")));
    }
    return Result<JavaRuntime>::failure(message);
}

QStringList defaultJavaCandidateHomes()
{
    QStringList homes;

    const QString javaHome = qEnvironmentVariable("JAVA_HOME");
    appendUnique(homes, javaHome);

    const QString javaOnPath = QStandardPaths::findExecutable(javaExecutableName());
    if (!javaOnPath.isEmpty()) {
        QString resolved = QFileInfo(javaOnPath).canonicalFilePath();
        if (resolved.isEmpty()) {
            resolved = javaOnPath;
        }
        const QDir binDir = QFileInfo(resolved).absoluteDir();
        if (binDir.dirName() == QStringLiteral("bin")) {
            QDir homeDir = binDir;
            if (homeDir.cdUp()) {
                appendUnique(homes, homeDir.absolutePath());
            }
        }
    }

#ifdef Q_OS_WIN
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    if (!programFiles.isEmpty()) {
        for (const QString &vendor : {QStringLiteral("Java"), QStringLiteral("Eclipse Adoptium"),
                                      QStringLiteral("Microsoft"), QStringLiteral("Amazon Corretto"),
                                      QStringLiteral("Zulu")}) {
            appendSubdirectories(homes, QDir(programFiles).filePath(vendor));
        }
    }
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        appendSubdirectories(homes, QDir(localAppData).filePath(QStringLiteral("Programs/Eclipse Adoptium")));
    }
#elif defined(Q_OS_MACOS)
    appendSubdirectories(homes, QStringLiteral("/Library/Java/JavaVirtualMachines"), QStringLiteral("Contents/Home"));
#else
    appendSubdirectories(homes, QStringLiteral("/usr/lib/jvm"));
    const QDir home = QDir::home();
    appendSubdirectories(homes, home.filePath(QStringLiteral(".jdks")));
    appendSubdirectories(homes, home.filePath(QStringLiteral(".gradle/jdks")));
    appendSubdirectories(homes, home.filePath(QStringLiteral(".sdkman/candidates/java")));
    appendSubdirectories(homes, QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                                   + QStringLiteral("/PrismLauncher/java"));
#endif

    return homes;
}

Result<JavaRuntime> findJava(int requiredMajor)
{
    return locateJava(requiredMajor, defaultJavaCandidateHomes());
}

} // namespace modtaker
