#include "reminders.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QtTest>
#include <limits>
#include <sys/stat.h>

class RemindersTest : public QObject
{
    Q_OBJECT
    QTemporaryDir home;
    QString path;
private Q_SLOTS:
    void init()
    {
        QVERIFY(home.isValid());
        const auto dir = home.filePath(QTest::currentTestFunction());
        QVERIFY(qputenv("HOME", home.path().toUtf8()));
        QVERIFY(qputenv("XDG_DATA_HOME", dir.toUtf8()));
        path = dir + "/ray/reminders.json";
    }

    void persistence()
    {
        {
            Reminders r;
            QVERIFY(!r.activate({}));
            QVERIFY(r.activate(r.match("remind 10m check oven").value(0)));
            QVERIFY(r.activate(r.match("timer 5m").value(0)));
            QCOMPARE(r.match("/reminders").size(), 2);
            QCOMPARE(r.match("kind:reminder oven").size(), 1);
            QCOMPARE(r.match("/reminders *ov?n").size(), 1);
            QCOMPARE(r.match("check {oven,stove}").size(), 1);
            QVERIFY(r.match("cancel reminder *").isEmpty());
            QCOMPARE(r.match("ckovn").size(), 1);
            QVERIFY(r.activate(r.match("ckovn").first()));
            QCOMPARE(r.match("/reminders").size(), 2);
            QVERIFY(!QFileInfo(path).permissions().testAnyFlags(QFile::ReadGroup | QFile::ReadOther));
        }
        Reminders r;
        auto cancel = r.match("cancel timer");
        QCOMPARE(cancel.size(), 1);
        QVERIFY(r.activate(cancel.first()));
        QCOMPARE(r.match("/reminders").size(), 1);
        QCOMPARE(r.match("cancel reminder cnv").size(), 0);
        QVERIFY(r.activate(r.match("cancel reminder oven").value(0)));
        QVERIFY(r.match("/reminders").isEmpty());
        Reminders reloaded;
        QVERIFY(reloaded.match("/reminders").isEmpty());
    }

    void invalid()
    {
        Reminders r;
        QSignalSpy messages(&r, &Reminders::notify);
        for (const auto &text : {"timer 0s", "timer 366d", "timer -1s", "remind 1s", "timer 99999999999d"}) {
            auto rows = r.match(text);
            QCOMPARE(rows.value(0).id, "reminder:invalid");
            QVERIFY(r.activate(rows.first()));
        }
        QCOMPARE(messages.size(), 5);
        QVERIFY(r.match("/reminders").isEmpty());
        QCOMPARE(r.match("remind me in 3 minutes do laundry").value(0).id, "reminder:add");
    }

    void overdue()
    {
        {
            Reminders r;
            QVERIFY(r.activate(r.match("timer 1s coffee").value(0)));
        }
        QTest::qWait(1050);
        Reminders r;
        QSignalSpy messages(&r, &Reminders::notify);
        QTRY_COMPARE_WITH_TIMEOUT(messages.size(), 1, 1000);
        QVERIFY(messages.first().first().toString().contains("coffee"));
        QVERIFY(r.match("/reminders").isEmpty());
        Reminders reloaded;
        QVERIFY(reloaded.match("/reminders").isEmpty());
    }

    void damagedData()
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("broken");
        file.close();
        Reminders r;
        QSignalSpy messages(&r, &Reminders::notify);
        QVERIFY(r.activate(r.match("timer 60s").value(0)));
        QVERIFY(!messages.isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "broken");
    }

    void invalidRecords()
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        const QJsonObject item{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                               {"text", "fixture"},
                               {"timer", false},
                               {"due", QDateTime::currentMSecsSinceEpoch() + 60000}};
        auto overflow = item;
        overflow["due"] = std::numeric_limits<qint64>::max();
        for (const auto &list : {QJsonArray{item, item}, QJsonArray{overflow}}) {
            const auto bytes = QJsonDocument(list).toJson();
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(bytes), bytes.size());
            file.close();
            Reminders r;
            QVERIFY(r.match("/reminders").isEmpty());
            QSignalSpy messages(&r, &Reminders::notify);
            QTRY_COMPARE(messages.size(), 1);
            QVERIFY(messages.first().first().toString().contains("Could not read"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), bytes);
        }
    }

    void specialFile()
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QVERIFY(::mkfifo(QFile::encodeName(path).constData(), 0600) == 0);
        Reminders r;
        QSignalSpy messages(&r, &Reminders::notify);
        QTRY_COMPARE(messages.size(), 1);
        QVERIFY(messages.first().first().toString().contains("Could not read"));
        QVERIFY(r.match("/reminders").isEmpty());
    }

    void saveLocationChanges()
    {
        Reminders r;
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile other(path + ".other");
        QVERIFY(other.open(QIODevice::WriteOnly));
        QCOMPARE(other.write("untouched"), 9);
        other.close();
        QVERIFY(other.link(path));
        QSignalSpy messages(&r, &Reminders::notify);
        r.activate(r.match("timer 1h").value(0));
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages.first().first().toString().contains("Could not save"));
        QVERIFY(r.match("/reminders").isEmpty());
        QVERIFY(other.open(QIODevice::ReadOnly));
        QCOMPARE(other.readAll(), "untouched");
        QVERIFY(QFile::remove(path));
        QVERIFY(r.activate(r.match("timer 1h").value(0)));
        QCOMPARE(r.match("/reminders").size(), 1);
    }
};

QTEST_GUILESS_MAIN(RemindersTest)
#include "reminders_test.moc"
