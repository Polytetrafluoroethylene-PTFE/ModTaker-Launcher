// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "common/json.hpp"
#include "instances/instances.hpp"

using namespace modtaker;

namespace {

bool writeAll(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(data) == data.size();
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

bool registerVersion(const QDir &root, const QString &id)
{
    return writeAll(root.filePath(QStringLiteral("versions/") + id + QLatin1Char('/') + id + QStringLiteral(".json")),
                    QByteArrayLiteral("{}"));
}

QString versionJsonOf(const Instance &instance)
{
    return QDir(instance.directory).filePath(QStringLiteral("instance.json"));
}

} // namespace

class InstancesTest : public QObject
{
    Q_OBJECT

private slots:
    void createsAndListsInstances();
    void rejectsInvalidNamesDuplicatesAndMissingVersions();
    void updatesVersionAndPreservesExtraJsonFields();
    void removesOnlyInstanceDirectoryAndPreservesSharedData();
    void refusesToFollowSymlinkedInstanceDirectory();
    void buildsInstanceLaunchPaths();
};

void InstancesTest::createsAndListsInstances()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    QVERIFY(registerVersion(root, QStringLiteral("1.20.1")));
    QVERIFY(registerVersion(root, QStringLiteral("1.21.11")));

    auto first = createInstance(temp.path(), QStringLiteral("Mi instancia"), QStringLiteral("1.20.1"));
    QVERIFY2(first.isOk(), qPrintable(first.error()));
    QCOMPARE(first.value().id, QStringLiteral("Mi instancia"));
    QCOMPARE(first.value().name, QStringLiteral("Mi instancia"));
    QCOMPARE(first.value().versionId, QStringLiteral("1.20.1"));
    QCOMPARE(first.value().directory, root.filePath(QStringLiteral("instances/Mi instancia")));
    QVERIFY(QDir(first.value().gameDirectory).exists());
    QVERIFY(QDir(first.value().nativesDirectory).exists());
    QVERIFY(QFileInfo::exists(versionJsonOf(first.value())));

    auto second = createInstance(temp.path(), QStringLiteral("otra"), QStringLiteral("1.21.11"));
    QVERIFY2(second.isOk(), qPrintable(second.error()));

    const QList<Instance> instances = discoverInstances(temp.path());
    QCOMPARE(instances.size(), 2);
    QCOMPARE(instances.at(0).id, QStringLiteral("Mi instancia"));
    QCOMPARE(instances.at(0).versionId, QStringLiteral("1.20.1"));
    QCOMPARE(instances.at(1).id, QStringLiteral("otra"));
    QCOMPARE(instances.at(1).versionId, QStringLiteral("1.21.11"));
    QVERIFY(discoverInstances(root.filePath(QStringLiteral("missing"))).isEmpty());
    QVERIFY(discoverInstances(QString()).isEmpty());
}

void InstancesTest::rejectsInvalidNamesDuplicatesAndMissingVersions()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    QVERIFY(registerVersion(root, QStringLiteral("1.20.1")));

    for (const QString &invalid : {QString(), QStringLiteral("."), QStringLiteral(".."),
                                   QStringLiteral("../evil"), QStringLiteral("a/b"),
                                   QStringLiteral("a\\b"), QStringLiteral("a:b")}) {
        auto result = createInstance(temp.path(), invalid, QStringLiteral("1.20.1"));
        QVERIFY2(!result.isOk(), qPrintable(invalid));
    }
    QVERIFY(!createInstance(temp.path(), QStringLiteral("ok"), QStringLiteral("9.9.9")).isOk());
    QVERIFY(!createInstance(temp.path(), QStringLiteral("ok"), QStringLiteral("../1.20.1")).isOk());
    QVERIFY(!createInstance(QString(), QStringLiteral("ok"), QStringLiteral("1.20.1")).isOk());

    auto created = createInstance(temp.path(), QStringLiteral("duplicada"), QStringLiteral("1.20.1"));
    QVERIFY(created.isOk());
    auto duplicate = createInstance(temp.path(), QStringLiteral("duplicada"), QStringLiteral("1.20.1"));
    QVERIFY(!duplicate.isOk());
    QVERIFY(duplicate.error().contains(QStringLiteral("already exists")));
}

void InstancesTest::updatesVersionAndPreservesExtraJsonFields()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    QVERIFY(registerVersion(root, QStringLiteral("1.20.1")));
    QVERIFY(registerVersion(root, QStringLiteral("1.21.11")));

    auto created = createInstance(temp.path(), QStringLiteral("demo"), QStringLiteral("1.20.1"));
    QVERIFY(created.isOk());
    const QString configPath = versionJsonOf(created.value());
    auto parsed = parseJsonObject(readAll(configPath));
    QVERIFY(parsed.isOk());
    QJsonObject object = parsed.value();
    object.insert(QStringLiteral("extra"), QStringLiteral("keep"));
    QVERIFY(writeAll(configPath, QJsonDocument(object).toJson(QJsonDocument::Compact)));

    auto updated = updateInstanceVersion(temp.path(), QStringLiteral("demo"), QStringLiteral("1.21.11"));
    QVERIFY2(updated.isOk(), qPrintable(updated.error()));
    QCOMPARE(updated.value().versionId, QStringLiteral("1.21.11"));
    QCOMPARE(updated.value().name, QStringLiteral("demo"));

    auto updatedJson = parseJsonObject(readAll(configPath));
    QVERIFY(updatedJson.isOk());
    QCOMPARE(updatedJson.value().value(QStringLiteral("versionId")).toString(), QStringLiteral("1.21.11"));
    QCOMPARE(updatedJson.value().value(QStringLiteral("name")).toString(), QStringLiteral("demo"));
    QCOMPARE(updatedJson.value().value(QStringLiteral("extra")).toString(), QStringLiteral("keep"));

    auto invalidVersion = updateInstanceVersion(temp.path(), QStringLiteral("demo"), QStringLiteral("9.9.9"));
    QVERIFY(!invalidVersion.isOk());
    QCOMPARE(discoverInstances(temp.path()).at(0).versionId, QStringLiteral("1.21.11"));
    QVERIFY(!updateInstanceVersion(temp.path(), QStringLiteral("../demo"), QStringLiteral("1.20.1")).isOk());
    QVERIFY(!updateInstanceVersion(temp.path(), QStringLiteral("missing"), QStringLiteral("1.20.1")).isOk());
}

void InstancesTest::removesOnlyInstanceDirectoryAndPreservesSharedData()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    QVERIFY(registerVersion(root, QStringLiteral("1.20.1")));
    const QByteArray sharedData = QByteArrayLiteral("shared-store-object");
    const QString sharedObject = root.filePath(QStringLiteral("store/ab/shared-object"));
    QVERIFY(writeAll(sharedObject, sharedData));
    const QString sharedVersion = root.filePath(QStringLiteral("versions/1.20.1/1.20.1.json"));
    const QString sharedLibrary = root.filePath(QStringLiteral("libraries/lib.jar"));
    QVERIFY(writeAll(sharedLibrary, QByteArrayLiteral("library")));

    auto created = createInstance(temp.path(), QStringLiteral("demo"), QStringLiteral("1.20.1"));
    QVERIFY(created.isOk());
    const Instance instance = created.value();
    QVERIFY(writeAll(QDir(instance.gameDirectory).filePath(QStringLiteral("saves/world/level.dat")),
                     QByteArrayLiteral("world")));
    const QString modLink = QDir(instance.gameDirectory).filePath(QStringLiteral("mods/demo.jar"));
    QVERIFY(QDir().mkpath(QFileInfo(modLink).absolutePath()));
    QVERIFY(QFile::link(sharedObject, modLink));
    QVERIFY(QFileInfo(modLink).isSymLink());

    auto removed = removeInstance(temp.path(), QStringLiteral("demo"));
    QVERIFY2(removed.isOk(), qPrintable(removed.error()));
    QVERIFY(!QFileInfo::exists(instance.directory));
    QVERIFY(QFileInfo::exists(sharedVersion));
    QVERIFY(QFileInfo::exists(sharedLibrary));
    QCOMPARE(readAll(sharedObject), sharedData);
    QVERIFY(discoverInstances(temp.path()).isEmpty());

    QVERIFY(!removeInstance(temp.path(), QStringLiteral("../evil")).isOk());
    QVERIFY(!removeInstance(temp.path(), QStringLiteral("missing")).isOk());
}

void InstancesTest::refusesToFollowSymlinkedInstanceDirectory()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    const QDir outside(root.filePath(QStringLiteral("outside")));
    QVERIFY(QDir().mkpath(outside.path()));
    QVERIFY(writeAll(outside.filePath(QStringLiteral("instance.json")),
                     QByteArrayLiteral("{\"format\":1,\"name\":\"evil\",\"versionId\":\"1.20.1\"}")));
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("instances"))));
    const QString linkPath = root.filePath(QStringLiteral("instances/evil"));
    QVERIFY(QFile::link(outside.path(), linkPath));

    QVERIFY(discoverInstances(temp.path()).isEmpty());
    auto removed = removeInstance(temp.path(), QStringLiteral("evil"));
    QVERIFY(!removed.isOk());
    QVERIFY(QDir(outside.path()).exists());
    QVERIFY(QFileInfo::exists(outside.filePath(QStringLiteral("instance.json"))));
}

void InstancesTest::buildsInstanceLaunchPaths()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir root(temp.path());
    QVERIFY(registerVersion(root, QStringLiteral("1.20.1")));
    auto created = createInstance(temp.path(), QStringLiteral("demo"), QStringLiteral("1.20.1"));
    QVERIFY(created.isOk());

    const LaunchPaths paths = makeInstanceLaunchPaths(temp.path(), created.value(), QStringLiteral("/jdk/bin/java"));
    QCOMPARE(paths.javaExecutable, QStringLiteral("/jdk/bin/java"));
    QCOMPARE(paths.gameDirectory, root.filePath(QStringLiteral("instances/demo/.minecraft")));
    QCOMPARE(paths.nativesDirectory, root.filePath(QStringLiteral("instances/demo/natives")));
    QCOMPARE(paths.assetsDirectory, root.filePath(QStringLiteral("assets")));
    QCOMPARE(paths.librariesDirectory, root.filePath(QStringLiteral("libraries")));
    QCOMPARE(paths.versionJar, root.filePath(QStringLiteral("versions/1.20.1/1.20.1.jar")));
    QCOMPARE(paths.storeDirectory, root.filePath(QStringLiteral("store")));
}

QTEST_GUILESS_MAIN(InstancesTest)

#include "tst_instances.moc"
