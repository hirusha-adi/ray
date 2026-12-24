#include "desktopsearch.h"

#include <QApplication>
#include <QTemporaryDir>
#include <QtTest>

class DesktopSearchTest : public QObject
{
    Q_OBJECT
    DesktopSearch *desktop = nullptr;
    QList<Result> rows;
    quint64 generation = 0;
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);

    void fixture(const QString &name, const QByteArray &bytes)
    {
        QFile f(data + '/' + name);
        QVERIFY(QDir().mkpath(QFileInfo(f).absolutePath()));
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(bytes), bytes.size());
    }

private slots:
    void initTestCase()
    {
        fixture("applications/ray-test.desktop",
                "[Desktop Entry]\nType=Application\nName=Éclair Canvas\n"
                "Exec=/usr/bin/true\nGenericName=Vector Editor\nKeywords=illustration;\n"
                "Actions=NewSketch;Quit;\n"
                "[Desktop Action NewSketch]\nName=New Sketch\nExec=/usr/bin/true\n"
                "[Desktop Action Quit]\nName=Quit\nExec=/usr/bin/true\n");
        fixture("applications/ray-hidden.desktop",
                "[Desktop Entry]\nType=Application\nName=Hidden Ray\nExec=/usr/bin/true\nNoDisplay=true\n");
        fixture("contacts/fake.vcf",
                "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Anita Example\r\nEMAIL:anita@example.invalid\r\nEND:VCARD\r\n");
        fixture("contacts/malformed.vcf", "broken record");
        fixture("korganizer/std.ics", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nSUMMARY:Summer picnic\r\n"
                                      "DTSTART:20300420T143000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        fixture("korganizer/malformed.ics", "BEGIN:VCALENDAR\nINVALID\n");
        desktop = new DesktopSearch(this);
        desktop->setBrowserEnabled(false);
        connect(desktop, &DesktopSearch::ready, this, [this](quint64 id, const QList<Result> &results) {
            generation = id;
            rows = results;
        });
    }

    void appRanking()
    {
        for (QString term : {"Eclair Canvas", "ECLAIR", "ec", "ecvas", "eclair canvsa", "vector editor", "illustration",
                             "canvas eclair"}) {
            desktop->search(term, 1, "app:");
            QCOMPARE(generation, 1u);
            QVERIFY2(!rows.isEmpty(), qPrintable(term));
            QCOMPARE(rows.first().id, "app:ray-test.desktop");
        }
        desktop->search("Hidden Ray", 2, "app:");
        QVERIFY(rows.isEmpty());
        desktop->search(QString(10000, 'x'), 3);
        QVERIFY(rows.isEmpty());
    }

    void desktopActions()
    {
        const auto actions = desktop->actionsFor("ray-test.desktop");
        QCOMPARE(actions.size(), 1);
        QCOMPARE(actions.first().id, "action:ray-test.desktop:NewSketch");
        desktop->search("eclair sketch", 4, "action:");
        QCOMPARE(rows.first().id, actions.first().id);
        QSignalSpy errors(desktop, &DesktopSearch::error);
        desktop->activate({"app:missing.desktop", {}, {}, {}, "Applications", "/usr/bin/true"});
        QCOMPARE(errors.size(), 1);
    }

    void supersededQueries()
    {
        desktop->search("window", 5, "window:");
        QTest::qWait(45);
        desktop->search("Eclair Canvas", 6, "app:");
        QTest::qWait(300);
        QCOMPARE(generation, 6u);
        QCOMPARE(rows.first().id, "app:ray-test.desktop");
    }

    void privacyAndDismissal()
    {
        // Browser integration is disabled for this test process.
        desktop->search("fixture", 20, "history:");
        QVERIFY(rows.isEmpty());
        desktop->search("Bluetooth", 21, "settings:");
        QSignalSpy late(desktop, &DesktopSearch::ready);
        desktop->dismiss();
        QTest::qWait(100);
        QVERIFY(late.isEmpty());
        desktop->search("", 22, "bookmark:");
        QVERIFY(rows.isEmpty());
    }

#ifdef RAY_HAVE_LIBICAL
    void localContactsAndEvents()
    {
        desktop->search("anita", 7, "contact:");
        QTRY_VERIFY(!rows.isEmpty());
        QCOMPARE(rows.first().title, "Anita Example");
        QCOMPARE(rows.first().subtitle, "anita@example.invalid");
        desktop->search("", 8, "event:");
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().title, "Summer picnic");
        QVERIFY(rows.first().subtitle.contains("2030-04-20 14:30 UTC"));
        desktop->setExclusions({data + "/contacts"});
        desktop->search("", 9, "event:");
        QTRY_COMPARE(rows.size(), 1);
        desktop->search("anita", 10, "contact:");
        QVERIFY(rows.isEmpty());
    }
#endif
};

int main(int argc, char *argv[])
{
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    qputenv("XDG_CONFIG_HOME", temp.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", temp.filePath("data").toUtf8());
    qputenv("XDG_CACHE_HOME", temp.filePath("cache").toUtf8());
    QApplication app(argc, argv);
    DesktopSearchTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "desktopsearch_test.moc"
