// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include "accounts/account.hpp"
#include "fixture_utils.hpp"
#include "launch/command_builder.hpp"

using namespace modtaker;

namespace {

Environment makeEnvironment(const QString &osName, const QString &arch = QStringLiteral("x86_64"))
{
    Environment environment;
    environment.osName = osName;
    environment.osVersion = QStringLiteral("10.0.19045");
    environment.arch = arch;
    return environment;
}

LaunchPaths defaultPaths()
{
    LaunchPaths paths;
    paths.javaExecutable = QStringLiteral("/jdk/bin/java");
    paths.gameDirectory = QStringLiteral("/instances/demo/game");
    paths.assetsDirectory = QStringLiteral("/game/assets");
    paths.librariesDirectory = QStringLiteral("/game/libraries");
    paths.nativesDirectory = QStringLiteral("/instances/demo/natives");
    paths.versionJar = QStringLiteral("/game/versions/demo/demo.jar");
    return paths;
}

Result<LaunchCommand> buildFor(const QString &fixtureName,
                               const Environment &environment,
                               const LaunchPaths &paths,
                               const LaunchOptions &options = LaunchOptions{},
                               const Account &account = makeOfflineAccount(QStringLiteral("Notch")))
{
    auto root = testutil::loadFixture(QStringLiteral("mojang/") + fixtureName);
    if (!root) {
        return Result<LaunchCommand>::failure(root.error());
    }
    auto version = VersionInfo::fromJson(root.value());
    if (!version) {
        return Result<LaunchCommand>::failure(version.error());
    }
    auto libraries = resolveLibraries(version.value().libraries, environment);
    if (!libraries) {
        return Result<LaunchCommand>::failure(libraries.error());
    }
    return buildLaunchCommand(version.value(), environment, account, libraries.value(), paths, options);
}

} // namespace

class CommandBuilderTest : public QObject
{
    Q_OBJECT

private slots:
    void buildsLinuxCommand();
    void builds2641LinuxCommand();
    void builds1710LinuxCommand();
    void builds1122LinuxCommand();
    void addsCustomResolution();
    void buildsWindowsCommand();
    void buildsMacosCommand();
    void rejectsUnsupportedFeaturePlaceholder();
    void rejectsIncompleteResolution();
    void substitutesAccountValuesOnce();
};

void CommandBuilderTest::buildsLinuxCommand()
{
    const auto command = buildFor(QStringLiteral("1.20.1.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths());
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const LaunchCommand &built = command.value();

    QCOMPARE(built.program, QStringLiteral("/jdk/bin/java"));
    QCOMPARE(built.workingDirectory, QStringLiteral("/instances/demo/game"));
    QCOMPARE(built.arguments.first(), QStringLiteral("-Djava.library.path=/instances/demo/natives"));

    const qsizetype cpIndex = built.arguments.indexOf(QStringLiteral("-cp"));
    QVERIFY(cpIndex >= 0);
    const QString classpath = built.arguments.at(cpIndex + 1);
    const QStringList entries = classpath.split(QLatin1Char(':'));
    QCOMPARE(entries.size(), 53);
    QCOMPARE(entries.last(), QStringLiteral("/game/versions/demo/demo.jar"));
    QVERIFY(entries.contains(QStringLiteral("/game/libraries/org/lwjgl/lwjgl/3.3.1/lwjgl-3.3.1-natives-linux.jar")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-windows")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-macos")));

    QCOMPARE(built.arguments.at(cpIndex + 2), QStringLiteral("net.minecraft.client.main.Main"));

    const QStringList expectedGameArgs = {
        QStringLiteral("--username"), QStringLiteral("Notch"),
        QStringLiteral("--version"), QStringLiteral("1.20.1"),
        QStringLiteral("--gameDir"), QStringLiteral("/instances/demo/game"),
        QStringLiteral("--assetsDir"), QStringLiteral("/game/assets"),
        QStringLiteral("--assetIndex"), QStringLiteral("5"),
        QStringLiteral("--uuid"), QStringLiteral("b50ad385-829d-3141-a216-7e7d7539ba7f"),
        QStringLiteral("--accessToken"), QStringLiteral("0"),
        QStringLiteral("--clientId"), QString(),
        QStringLiteral("--xuid"), QString(),
        QStringLiteral("--userType"), QStringLiteral("legacy"),
        QStringLiteral("--versionType"), QStringLiteral("release"),
    };
    QCOMPARE(built.arguments.mid(cpIndex + 3), expectedGameArgs);
    QVERIFY(!built.arguments.contains(QStringLiteral("--width")));
    QVERIFY(!built.arguments.contains(QStringLiteral("--demo")));
}

void CommandBuilderTest::builds2641LinuxCommand()
{
    const auto command = buildFor(QStringLiteral("26.4.1.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths());
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const LaunchCommand &built = command.value();

    QCOMPARE(built.arguments.first(), QStringLiteral("-XX:StackShadowPages=32"));
    QVERIFY(built.arguments.contains(QStringLiteral("--enable-native-access=ALL-UNNAMED")));
    QVERIFY(built.arguments.contains(QStringLiteral("-Djava.library.path=/instances/demo/natives/java")));
    QVERIFY(built.arguments.contains(QStringLiteral("-Dorg.lwjgl.system.SharedLibraryExtractPath=/instances/demo/natives/lwjgl")));
    QVERIFY(!built.arguments.contains(QStringLiteral("-XstartOnFirstThread")));
    QVERIFY(!built.arguments.contains(QStringLiteral("-Xss1M")));
    QVERIFY(!built.arguments.contains(QStringLiteral("--demo")));

    const qsizetype cpIndex = built.arguments.indexOf(QStringLiteral("-cp"));
    QVERIFY(cpIndex >= 0);
    const QString classpath = built.arguments.at(cpIndex + 1);
    QVERIFY(classpath.contains(QStringLiteral("org/lwjgl/lwjgl/3.4.3-mojang/lwjgl-3.4.3-mojang-natives-linux.jar")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-windows")));
    QCOMPARE(classpath.split(QLatin1Char(':')).size(), 68);
    QCOMPARE(built.arguments.at(cpIndex + 2), QStringLiteral("net.minecraft.client.main.Main"));

    const QStringList expectedGameArgs = {
        QStringLiteral("--username"), QStringLiteral("Notch"),
        QStringLiteral("--version"), QStringLiteral("26.4.1"),
        QStringLiteral("--gameDir"), QStringLiteral("/instances/demo/game"),
        QStringLiteral("--assetsDir"), QStringLiteral("/game/assets"),
        QStringLiteral("--assetIndex"), QStringLiteral("36"),
        QStringLiteral("--uuid"), QStringLiteral("b50ad385-829d-3141-a216-7e7d7539ba7f"),
        QStringLiteral("--accessToken"), QStringLiteral("0"),
        QStringLiteral("--clientId"), QString(),
        QStringLiteral("--xuid"), QString(),
        QStringLiteral("--versionType"), QStringLiteral("release"),
    };
    QCOMPARE(built.arguments.mid(cpIndex + 3), expectedGameArgs);
}

void CommandBuilderTest::builds1710LinuxCommand()
{
    const auto command = buildFor(QStringLiteral("1.7.10.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths());
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const LaunchCommand &built = command.value();

    QCOMPARE(built.program, QStringLiteral("/jdk/bin/java"));
    QCOMPARE(built.workingDirectory, QStringLiteral("/instances/demo/game"));
    QCOMPARE(built.arguments.first(), QStringLiteral("-Djava.library.path=/instances/demo/natives"));
    QVERIFY(built.arguments.contains(QStringLiteral("-Dminecraft.launcher.brand=ModTaker")));
    QVERIFY(built.arguments.contains(QStringLiteral("-Dminecraft.launcher.version=0.1.0")));

    const qsizetype cpIndex = built.arguments.indexOf(QStringLiteral("-cp"));
    QVERIFY(cpIndex >= 0);
    const QString classpath = built.arguments.at(cpIndex + 1);
    QCOMPARE(classpath.split(QLatin1Char(':')).size(), 30);
    QVERIFY(classpath.endsWith(QStringLiteral("/game/versions/demo/demo.jar")));
    QVERIFY(!classpath.contains(QStringLiteral("twitch-platform")));
    QVERIFY(!classpath.contains(QStringLiteral("lwjgl-platform")));
    QCOMPARE(built.arguments.at(cpIndex + 2), QStringLiteral("net.minecraft.client.main.Main"));

    const QStringList expectedGameArgs = {
        QStringLiteral("--username"), QStringLiteral("Notch"),
        QStringLiteral("--version"), QStringLiteral("1.7.10"),
        QStringLiteral("--gameDir"), QStringLiteral("/instances/demo/game"),
        QStringLiteral("--assetsDir"), QStringLiteral("/game/assets"),
        QStringLiteral("--assetIndex"), QStringLiteral("1.7.10"),
        QStringLiteral("--uuid"), QStringLiteral("b50ad385-829d-3141-a216-7e7d7539ba7f"),
        QStringLiteral("--accessToken"), QStringLiteral("0"),
        QStringLiteral("--userProperties"), QStringLiteral("{}"),
        QStringLiteral("--userType"), QStringLiteral("legacy"),
    };
    QCOMPARE(built.arguments.mid(cpIndex + 3), expectedGameArgs);
}

void CommandBuilderTest::builds1122LinuxCommand()
{
    const auto command = buildFor(QStringLiteral("1.12.2.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths());
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const LaunchCommand &built = command.value();

    const qsizetype cpIndex = built.arguments.indexOf(QStringLiteral("-cp"));
    QVERIFY(cpIndex >= 0);
    const QString classpath = built.arguments.at(cpIndex + 1);
    QCOMPARE(classpath.split(QLatin1Char(':')).size(), 34);
    QVERIFY(classpath.contains(QStringLiteral("lwjgl-platform-2.9.4-nightly-20150209.jar")));
    QCOMPARE(built.arguments.at(cpIndex + 2), QStringLiteral("net.minecraft.client.main.Main"));
    QVERIFY(built.arguments.contains(QStringLiteral("--assetIndex")));
    QCOMPARE(built.arguments.at(built.arguments.indexOf(QStringLiteral("--assetIndex")) + 1), QStringLiteral("1.12"));
    QCOMPARE(built.arguments.at(built.arguments.indexOf(QStringLiteral("--versionType")) + 1), QStringLiteral("release"));
}

void CommandBuilderTest::addsCustomResolution()
{
    LaunchOptions options;
    options.width = 1280;
    options.height = 720;

    const auto command = buildFor(QStringLiteral("1.20.1.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths(), options);
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const QStringList &arguments = command.value().arguments;

    const qsizetype mainIndex = arguments.indexOf(QStringLiteral("net.minecraft.client.main.Main"));
    QVERIFY(mainIndex >= 0);
    const qsizetype widthIndex = arguments.indexOf(QStringLiteral("--width"), mainIndex);
    QVERIFY(widthIndex > mainIndex);
    QCOMPARE(arguments.at(widthIndex + 1), QStringLiteral("1280"));
    const qsizetype heightIndex = arguments.indexOf(QStringLiteral("--height"), mainIndex);
    QVERIFY(heightIndex > widthIndex);
    QCOMPARE(arguments.at(heightIndex + 1), QStringLiteral("720"));
}

void CommandBuilderTest::buildsWindowsCommand()
{
    LaunchOptions options;
    options.clientId = QStringLiteral("client-id");
    options.xuid = QStringLiteral("xuid-1");

    const auto command = buildFor(QStringLiteral("1.21.11.json"), makeEnvironment(QStringLiteral("windows")), defaultPaths(), options);
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const QStringList &arguments = command.value().arguments;

    const qsizetype cpIndex = arguments.indexOf(QStringLiteral("-cp"));
    QVERIFY(cpIndex >= 0);
    const QString classpath = arguments.at(cpIndex + 1);
    QCOMPARE(classpath.split(QLatin1Char(';')).size(), 76);
    QVERIFY(arguments.contains(QStringLiteral("-XX:HeapDumpPath=MojangTricksIntelDriversForPerformance_javaw.exe_minecraft.exe.heapdump")));
    QVERIFY(!arguments.contains(QStringLiteral("-XstartOnFirstThread")));
    QVERIFY(classpath.contains(QStringLiteral("/game/libraries/com/mojang/jtracy/1.0.37/jtracy-1.0.37-natives-windows.jar")));
    QVERIFY(classpath.contains(QStringLiteral("lwjgl-glfw-3.3.3-natives-windows-arm64.jar")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-linux")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-macos")));

    QCOMPARE(arguments.at(arguments.indexOf(QStringLiteral("--clientId")) + 1), QStringLiteral("client-id"));
    QCOMPARE(arguments.at(arguments.indexOf(QStringLiteral("--xuid")) + 1), QStringLiteral("xuid-1"));
    QVERIFY(!arguments.contains(QStringLiteral("--userType")));
}

void CommandBuilderTest::buildsMacosCommand()
{
    const auto command = buildFor(QStringLiteral("1.20.1.json"), makeEnvironment(QStringLiteral("osx"), QStringLiteral("arm64")), defaultPaths());
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const QStringList &arguments = command.value().arguments;

    QCOMPARE(arguments.first(), QStringLiteral("-XstartOnFirstThread"));
    const QString classpath = arguments.at(arguments.indexOf(QStringLiteral("-cp")) + 1);
    QCOMPARE(classpath.split(QLatin1Char(':')).size(), 59);
    QVERIFY(classpath.contains(QStringLiteral("lwjgl-3.3.1-natives-macos.jar")));
    QVERIFY(classpath.contains(QStringLiteral("lwjgl-3.3.1-natives-macos-arm64.jar")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-windows")));
    QVERIFY(!classpath.contains(QStringLiteral("natives-linux")));
}

void CommandBuilderTest::rejectsUnsupportedFeaturePlaceholder()
{
    Environment environment = makeEnvironment(QStringLiteral("linux"));
    environment.features.insert(QStringLiteral("is_quick_play_singleplayer"), true);

    const auto command = buildFor(QStringLiteral("1.21.11.json"), environment, defaultPaths());
    QVERIFY(!command.isOk());
    QVERIFY(command.error().contains(QStringLiteral("quickPlaySingleplayer")));
}

void CommandBuilderTest::rejectsIncompleteResolution()
{
    LaunchOptions options;
    options.width = 1280;

    const auto command = buildFor(QStringLiteral("1.20.1.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths(), options);
    QVERIFY(!command.isOk());
    QVERIFY(command.error().contains(QStringLiteral("Width and height")));

    LaunchPaths paths = defaultPaths();
    paths.javaExecutable.clear();
    const auto noJava = buildFor(QStringLiteral("1.20.1.json"), makeEnvironment(QStringLiteral("linux")), paths);
    QVERIFY(!noJava.isOk());
    QVERIFY(noJava.error().contains(QStringLiteral("Java executable")));
}

void CommandBuilderTest::substitutesAccountValuesOnce()
{
    Account account = makeOfflineAccount(QStringLiteral("Notch"));
    account.accessToken = QStringLiteral("${auth_player_name}");

    const auto command = buildFor(QStringLiteral("1.20.1.json"), makeEnvironment(QStringLiteral("linux")), defaultPaths(), LaunchOptions{}, account);
    QVERIFY2(command.isOk(), qPrintable(command.error()));
    const QStringList &arguments = command.value().arguments;
    QCOMPARE(arguments.at(arguments.indexOf(QStringLiteral("--accessToken")) + 1), QStringLiteral("${auth_player_name}"));
    QCOMPARE(arguments.at(arguments.indexOf(QStringLiteral("--username")) + 1), QStringLiteral("Notch"));
}

QTEST_GUILESS_MAIN(CommandBuilderTest)

#include "tst_command_builder.moc"
