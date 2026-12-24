#include "desktopsearch.h"
#include "testdesktop.h"

#include <KRunner/RunnerManager>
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
        fixture("applications/org.kde.spectacle.desktop",
                "[Desktop Entry]\nType=Application\nName=Ray Fixture Spectacle\nExec=/usr/bin/true\n"
                "Actions=CaptureRegion;\n[Desktop Action CaptureRegion]\nName=Capture Fixture "
                "Region\nExec=/usr/bin/true\n");
        fixture("kate/sessions/Ray%20Demo.katesession", "[General]\n");
        fixture("konsole/Ray.profile", "[General]\nName=Ray Demo\n");
        fixture("contacts/fake.vcf",
                "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Anita Example\r\nEMAIL:anita@example.invalid\r\nEND:VCARD\r\n"
                "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Blair Example\r\nTEL:5550101\r\nEND:VCARD\r\n");
        fixture("contacts/malformed.vcf", "broken record");
        fixture("korganizer/std.ics", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nSUMMARY:Summer picnic\r\n"
                                      "DTSTART:20300420T143000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        fixture("korganizer/malformed.ics", "BEGIN:VCALENDAR\nINVALID\n");
        desktop = new DesktopSearch(this);
        desktop->setDisabledIntegrations({"browser"});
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

    void integrationSwitches()
    {
        const auto actions = desktop->actionsFor("org.kde.spectacle.desktop");
        QCOMPARE(actions.size(), 1);
        desktop->setDisabledIntegrations(
            {"browser", "kwin", "systemsettings", "kate", "konsole", "spectacle", "contacts"});
        QVERIFY(desktop->actionsFor("org.kde.spectacle.desktop").isEmpty());
        QSignalSpy errors(desktop, &DesktopSearch::error);
        desktop->activate(actions.first());
        QCOMPARE(errors.size(), 1);
        for (const auto &scope :
             {"settings:", "window:", "bookmark:", "tab:", "history:", "session:", "profile:", "contact:", "event:"}) {
            desktop->search("", 23, scope);
            QVERIFY(rows.isEmpty());
        }
        desktop->search("Ray Fixture Spectacle", 24, "app:");
        QCOMPARE(rows.value(0).id, "app:org.kde.spectacle.desktop");
        desktop->setDisabledIntegrations({"browser"});
        QCOMPARE(desktop->actionsFor("org.kde.spectacle.desktop").size(), 1);
    }

    void savedWorkspaces_data()
    {
        QTest::addColumn<QString>("plugin");
        QTest::addColumn<QString>("scope");
        QTest::newRow("Kate") << QString("krunner_katesessions") << QString("session:");
        QTest::newRow("Konsole") << QString("krunner_konsoleprofiles") << QString("profile:");
    }

    void savedWorkspaces()
    {
        QFETCH(QString, plugin);
        QFETCH(QString, scope);
        QSet<QString> plugins;
        for (const auto &meta : KRunner::RunnerManager::runnerMetaDataList())
            plugins.insert(meta.pluginId());
        if (!plugins.contains(plugin))
            QSKIP(qPrintable("Optional runner unavailable: " + plugin));
        desktop->search("Ray", 25, scope);
        QTRY_VERIFY(!rows.isEmpty());
        QVERIFY(rows.first().id.startsWith(scope));
        QVERIFY(rows.first().title.contains("Ray Demo"));
        const auto selected = rows.first();
        desktop->setDisabledIntegrations({"browser", "kate", "konsole"});
        QVERIFY(rows.isEmpty());
        QSignalSpy errors(desktop, &DesktopSearch::error);
        desktop->activate(selected);
        QCOMPARE(errors.size(), 1);
        desktop->setDisabledIntegrations({"browser"});
        desktop->search("", 26, scope);
        QTRY_VERIFY(
            std::any_of(rows.cbegin(), rows.cend(), [](const Result &row) { return row.title.contains("Ray Demo"); }));
    }

#ifdef RAY_HAVE_LIBICAL
    void localContactsAndEvents()
    {
        desktop->search("anita", 7, "contact:");
        QTRY_VERIFY(!rows.isEmpty());
        QCOMPARE(rows.first().title, "Anita Example");
        QCOMPARE(rows.first().subtitle, "anita@example.invalid");
        const auto firstId = rows.first().id;
        desktop->search("blair", 7, "contact:");
        QTRY_VERIFY(!rows.isEmpty() && rows.first().title == "Blair Example");
        QCOMPARE(rows.first().subtitle, "5550101");
        QVERIFY(rows.first().id != firstId);
        desktop->setDisabledIntegrations({"browser", "contacts"});
        QVERIFY(rows.isEmpty());
        desktop->setDisabledIntegrations({"browser"});
        desktop->search("", 8, "event:");
        QTRY_COMPARE(rows.size(), 1);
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
    if (!TestDesktop::isolate(temp))
        return 1;
    QApplication app(argc, argv);
    DesktopSearchTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "desktopsearch_test.moc"
