#include "history.h"
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

class HistoryTest : public QObject
{
    Q_OBJECT
    QTemporaryDir root;
    QString path;

private slots:
    void init()
    {
        QVERIFY(root.isValid());
        auto directory = root.filePath(QTest::currentTestFunction());
        QVERIFY(qputenv("HOME", root.path().toUtf8()));
        QVERIFY(qputenv("XDG_DATA_HOME", directory.toUtf8()));
        path = directory + "/ray/history.sqlite";
    }
    void unused()
    {
        History h;
        QVERIFY(h.items({}).isEmpty());
        QVERIFY(h.clear());
        QVERIFY(h.error().isEmpty());
        QVERIFY(!QFileInfo::exists(path));
    }
    void records()
    {
        {
            History h;
            QVERIFY(h.append("Café", "Opened", "my 10% discount", "coffee", 1));
            QVERIFY(h.append("Dolphin", "Launched", "Dolphin", "dolphin", 0));
            QVERIFY(h.append("Dolphin", "Launched", "Dolphin", "dolphin", 0));
        }
        QCOMPARE(QFileInfo(path).permissions() &
                     (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther),
                 QFileDevice::Permissions{});
        History h;
        const auto all = h.items({});
        QCOMPARE(all.size(), 3);
        QVERIFY(all[0].id.startsWith("history-entry:0:"));
        QVERIFY(all[0].id != all[1].id);
        QCOMPARE(all[0].title, "Dolphin");
        QVERIFY(!all[0].subtitle.contains("Dolphin"));
        QCOMPARE(all[2].payload, "my 10% discount");
        QCOMPARE(all[2].category, "History");
        QVERIFY(all[2].subtitle.contains("Opened  ·  my 10% discount"));
        QCOMPARE(h.items("CAFÉ").size(), 1);
        QCOMPARE(h.items("launched").size(), 2);
        QCOMPARE(h.items("%").size(), 1);
        QVERIFY(h.items("_").isEmpty());
        QVERIFY(h.items("' OR 1=1").isEmpty());
        const auto page = h.items({}, 2);
        QCOMPARE(page.size(), 3);
        QCOMPARE(page.last().id, "history-more");
        QCOMPARE(h.items({}, 1).size(), 2);
        QCOMPARE(h.items("opened", 1).size(), 1);
    }
    void patterns()
    {
        History h;
        QVERIFY(h.append("Test", "Opened", "aDef", {}, 1));
        QVERIFY(h.append("Crest", "Copied", "2*3", {}, 0));
        QVERIFY(h.append("Guest", "Launched", {}, {}, 0));
        QVERIFY(h.append("Dolphin", "Launched", "docs", {}, 1));
        QCOMPARE(h.items("*est").size(), 3);
        QCOMPARE(h.items("{t,cr}est").size(), 2);
        QCOMPARE(h.items("[a-c]def", 1).value(0).title, "Test");
        QCOMPARE(h.items("C?Pied").value(0).title, "Crest");
        QCOMPARE(h.items(R"(2\*3)").size(), 1);
        QVERIFY(h.items("t*ed").isEmpty()); // Never span fields.
        QVERIFY(h.items("est*").isEmpty());
        QVERIFY(h.items("{1..99999}").isEmpty());
        const auto page = h.items("{t,cr}est", 1);
        QCOMPARE(page.size(), 2);
        QCOMPARE(page.first().title, "Crest");
        QCOMPARE(page.last().id, "history-more");
        QCOMPARE(h.items("t*est", 1).size(), 1);
    }
    void removal()
    {
        History h;
        const QString text = QStringLiteral("private test token").repeated(1000);
        QVERIFY(h.append("Opened", "Viewed", text, {}, 3));
        QVERIFY(h.clear());
        QVERIFY(h.items({}).isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("private test token"));
        QVERIFY(h.append("Another", "Opened", {}, {}, 1));
        QCOMPARE(h.items({}).size(), 1);
    }
    void symlink()
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        const QString target = path + ".actual";
        QFile file(target);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("untouched");
        file.close();
        QVERIFY(QFile::link(target, path));
        History h;
        QVERIFY(!h.append("Example", "Opened", {}, {}, 1));
        QVERIFY(!h.clear());
        QVERIFY(!h.error().isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "untouched");
    }

    void externalReplacement()
    {
        History h;
        QVERIFY(h.append("Old", "Opened", {}, {}, 0));
        QVERIFY(QFile::rename(path, path + ".backup"));
        {
            History replacement;
            QVERIFY(replacement.append("New", "Opened", {}, {}, 0));
        }
        QCOMPARE(h.items({}).value(0).title, "New");
        QVERIFY(QFile::remove(path));
        QVERIFY(h.items({}).isEmpty());
        QVERIFY(h.clear());
        QVERIFY(!QFileInfo::exists(path));
        QVERIFY(h.append("Recovered", "Opened", {}, {}, 0));
        QCOMPARE(h.items({}).value(0).title, "Recovered");
    }

    void damagedDatabase()
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray original = "Invalid database content";
        QCOMPARE(file.write(original), original.size());
        file.close();
        History h;
        QVERIFY(h.items({}).isEmpty());
        QVERIFY(!h.error().isEmpty());
        QVERIFY(!h.append("Example", "Opened", {}, {}, 0));
        QVERIFY(!h.clear());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
        file.close();
        QVERIFY(file.remove());
        QVERIFY(h.append("Recovered", "Opened", {}, {}, 0));
        QVERIFY(h.error().isEmpty());
    }

    void temporarilyLocked()
    {
        History h;
        QVERIFY(h.append("Before", "Opened", {}, {}, 0));
        const QString name = "ray-test-lock";
        {
            auto lock = QSqlDatabase::addDatabase("QSQLITE", name);
            lock.setDatabaseName(path);
            QVERIFY(lock.open());
            QSqlQuery q(lock);
            QVERIFY(q.exec("BEGIN EXCLUSIVE"));
            QVERIFY(!h.append("During", "Opened", {}, {}, 0));
            QVERIFY(!h.error().isEmpty());
            QVERIFY(!h.clear());
            QVERIFY(q.exec("ROLLBACK"));
        }
        QSqlDatabase::removeDatabase(name);
        QVERIFY(h.append("After", "Opened", {}, {}, 0));
        QCOMPARE(h.items({}).size(), 2);
        QVERIFY(h.error().isEmpty());
    }
};
QTEST_GUILESS_MAIN(HistoryTest)
#include "history_test.moc"
