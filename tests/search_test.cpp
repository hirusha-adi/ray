#include "actions.h"
#include "search.h"
#include "testdesktop.h"
#include <KFilePlacesModel>
#include <KLocalizedString>
#include <QApplication>
#include <QDBusConnection>
#include <QTemporaryDir>
#include <QtTest>

class TestClipboard : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.klipper.klipper")
public:
    int calls = 0;
public slots:
    QStringList getClipboardHistoryMenu()
    {
        ++calls;
        return {"alpha text", "", "other text", "αβγ"};
    }
};

class SearchTest : public QObject
{
    Q_OBJECT
    Search search;
    QList<Result> rows;
    TestClipboard klipper;
    QString first() const { return rows.value(0).id; }

private slots:
    void initTestCase()
    {
        QObject::connect(&search, &Search::changed, this, [this](const QList<Result> &items) { rows = items; });
        search.options.setValue("browser", false);
        search.reload();
    }
    void webSearchRanking()
    {
        const auto hasWebSearch = [this] {
            return std::any_of(rows.cbegin(), rows.cend(), [](const Result &row) { return row.id == "web:search"; });
        };
        QFile file(QDir::home().filePath("Ray Search Fixture"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        search.query("ray search fixture", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QTRY_COMPARE(first(), "file:" + file.fileName());

        const QString dolphin = "app:org.kde.dolphin.desktop";
        search.query("dolph", Search::All);
        QCOMPARE(first(), dolphin);
        QVERIFY(!hasWebSearch());
        QTRY_VERIFY(hasWebSearch());
        QCOMPARE(first(), "web:search");
        QCOMPARE(rows.value(1).id, dolphin);

        search.query("  DoLpHiN  ", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QCOMPARE(first(), dolphin);
        QVERIFY(search.setAlias(dolphin, "dpf"));
        search.query("dpf", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QCOMPARE(first(), dolphin);
        QVERIFY(search.setAlias(dolphin, ""));

        search.query("Screenshot", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QCOMPARE(first(), "builtin:screenshot");
        search.query("example.org", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QCOMPARE(first(), "web:url");
        search.query("weather Oslo", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QCOMPARE(rows.value(0).title, "Weather  ·  Oslo");
        search.query("2+5", Search::All);
        QTRY_VERIFY(hasWebSearch());
        QTRY_COMPARE(rows.value(0).title, "7");
    }
    void scoped()
    {
        search.query("/apps dolphin", Search::All);
        QVERIFY(first().startsWith("app:"));
        for (const auto &row : std::as_const(rows))
            QCOMPARE(row.category, "Applications");
        search.query("/actions note", Search::All);
        QCOMPARE(first(), "builtin:note");
        search.query("note A private test note", Search::All);
        QTest::qWait(250);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(first(), "builtin:note");
        QCOMPARE(rows.first().payload, "A private test note");
        search.remember(rows.first());

        search.query("2+5", Search::All);
        QVERIFY(rows.isEmpty());
        QTRY_COMPARE(rows.value(0).title, "7");
        search.query("~/some-unusual-location", Search::All);
        QTest::qWait(220);
        for (const auto &row : std::as_const(rows))
            QCOMPARE(row.category, "Files");
    }
    void wildcardRouting()
    {
        for (const QString name : {"test", "crest", "test.md", "2023"}) {
            QFile file(QDir::home().filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        search.query("{t,cr}est", Search::All);
        QTRY_COMPARE(rows.size(), 2);
        QTest::qWait(250);
        QCOMPARE(rows.size(), 2);
        for (const auto &row : std::as_const(rows))
            QVERIFY(row.title == "test" || row.title == "crest");
        search.query("2*3", Search::Files);
        QTRY_COMPARE(rows.value(0).title, "2023");
        search.query("2*3", Search::All);
        QTRY_COMPARE(rows.value(0).title, "6");
        search.query("2*sqrt(9)", Search::All);
        QTRY_COMPARE(rows.value(0).title, "6");
        search.query("https://example.org/?a=1", Search::All);
        QCOMPARE(first(), "web:url");
        search.query("search test?", Search::All);
        QVERIFY(first().startsWith("web:"));
        search.query("note *literal?", Search::All);
        QCOMPARE(rows.value(0).payload, "*literal?");
        search.query("Dolph?n", Search::Apps);
        QCOMPARE(rows.value(0).title, "Dolphin");
        search.query("/apps {dolph,kate}*", Search::All);
        QVERIFY(!rows.isEmpty());
        for (const auto &row : std::as_const(rows))
            QVERIFY(row.title.startsWith("Dolph") || row.title.startsWith("Kate"));
        search.query("create n[oa]te", Search::Commands);
        QCOMPARE(first(), "builtin:note");
        search.query("unmatched-*-query-xyz", Search::All);
        QTest::qWait(250);
        QVERIFY(rows.isEmpty());
        search.query("Dolphin", Search::All);
        QCOMPARE(rows.value(0).title, "Dolphin");
    }
    void scriptShortcuts()
    {
        QFile script(QDir::home().filePath("example.sh"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("printf ran > marker\n");
        script.close();
        const auto marker = QDir::home().filePath("marker");
        search.options.setValue("scripts", QVariantMap{{"@test", "~/example.sh"}, {"@test-next", "~/other.sh"}});
        search.query("@", Search::All);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.last().id, "configure-script");
        QCOMPARE(first(), "complete:@test");
        QVERIFY(!search.activateScript(rows.first()));
        search.query("@TEST", Search::All);
        QCOMPARE(first(), "script:@test");
        const Result exact = rows.first();
        search.query("@test anything", Search::All);
        QTest::qWait(225);
        QVERIFY(rows.isEmpty());
        QVERIFY(!search.activateScript(exact));
        search.query("@test", Search::Apps);
        QVERIFY(!first().startsWith("script:"));
        search.query("/actions @test", Search::All);
        QCOMPARE(first(), "script:@test");
        QVERIFY(!QFileInfo::exists(marker));
        QVERIFY(search.activateScript(rows.first()));
        QTRY_VERIFY(QFileInfo::exists(marker));
        search.options.remove("scripts");
        QVERIFY(!search.activateScript(exact));
        search.query("@test", Search::All);
        QCOMPARE(first(), "configure-script");
        QCOMPARE(rows.first().payload, "@test");
        QCOMPARE(rows.size(), 1);
    }

    void integrationSwitches()
    {
        search.query("Spectacle", Search::Apps);
        QCOMPARE(first(), "app:org.kde.spectacle.desktop");
        const auto enabled = search.context(rows.first());
        QVERIFY(std::any_of(enabled.cbegin(), enabled.cend(), [](const Result &row) {
            return row.id == "action:org.kde.spectacle.desktop:CaptureRegion";
        }));
        search.query("nowplaying", Search::Commands);
        QCOMPARE(first(), "builtin:nowplaying");
        search.options.setValue("media", false);
        search.options.setValue("dolphin", false);
        search.options.setValue("spectacle", false);
        search.reload();
        search.query("nowplaying", Search::Commands);
        QVERIFY(first() != "builtin:nowplaying");
        search.query("Spectacle", Search::Apps);
        QVERIFY(first().startsWith("app:"));
        const auto actions = search.context(rows.first());
        for (const auto &action : actions)
            QVERIFY(!action.id.startsWith("action:org.kde.spectacle.desktop:"));
        for (const auto &action : search.context({"file:test", "test", {}, {}, "Files", QDir::homePath()}))
            QVERIFY(action.id != "context:reveal");
        for (const auto &key : {"media", "dolphin", "spectacle"})
            search.options.remove(key);
        search.reload();
    }

    void kdeCommands()
    {
        const QMap<QString, QString> controls{{"overview", "kwin"},        {"dropdown", "yakuake"},
                                              {"screenshot", "spectacle"}, {"profiles", "konsole"},
                                              {"sessions", "kate"},        {"places", "dolphin"}};
        for (auto it = controls.cbegin(); it != controls.cend(); ++it) {
            QVERIFY2(search.integrated(it.value()), qPrintable(it.value()));
            search.query(it.key(), Search::Commands);
            QCOMPARE(first(), "builtin:" + it.key());
            search.options.setValue(it.value(), false);
            search.reload();
            search.query(it.key(), Search::Commands);
            for (const auto &row : std::as_const(rows))
                QVERIFY(row.id != "builtin:" + it.key());
            search.options.remove(it.value());
            search.reload();
        }
    }

    void kdeFileActions()
    {
        const auto actions = [this](const QString &path) {
            QStringList titles;
            for (const auto &row : search.context({"file:" + path, "demo", {}, {}, "Files", path}))
                titles << row.title;
            return titles;
        };
        const auto home = QDir::homePath();
        const auto text = home + "/notes #1.md";
        const auto image = home + "/image.png";
        const auto folderActions = actions(home);
        const auto textActions = actions(text);
        const auto imageActions = actions(image);
        QVERIFY(folderActions.contains("Open in Konsole"));
        QVERIFY(textActions.contains("Open in Konsole"));
        QVERIFY(textActions.contains("Edit in Kate"));
        QVERIFY(!textActions.contains("Open with Kate"));
        QVERIFY(!imageActions.contains("Edit in Kate"));
        QVERIFY(folderActions.contains("Analyze with Filelight"));
        QVERIFY(!textActions.contains("Analyze with Filelight"));
        QVERIFY(folderActions.contains("Browse in Gwenview"));
        QVERIFY(imageActions.contains("View in Gwenview"));
        QVERIFY(!imageActions.contains("Open with Gwenview"));
        const QStringList keys{"kate", "dolphin", "gwenview", "filelight", "konsole"};
        for (const auto &key : keys)
            search.options.setValue(key, false);
        search.reload();
        for (const auto &path : {home, text, image}) {
            const auto titles = actions(path);
            QVERIFY(titles.contains("Preview"));
            for (const auto &key : keys)
                QVERIFY(!titles.join(' ').contains(key, Qt::CaseInsensitive));
        }
        for (const auto &key : keys)
            search.options.remove(key);
        search.reload();
    }

    void disabledPersonalScopes()
    {
        for (const auto &name : {"ProbeContact.vcf", "ProbeEvent.ics"}) {
            QFile file(QDir::home().filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        search.query("/contacts ProbeContact", Search::All);
        QTRY_COMPARE(rows.value(0).title, "ProbeContact.vcf");
        search.options.setValue("contacts", false);
        search.reload();
        for (const auto &query : {"/contacts ProbeContact", "/events ProbeEvent"}) {
            search.query(query, Search::All);
            QTest::qWait(90);
            QVERIFY(rows.isEmpty());
            QVERIFY(!search.searchingFiles());
        }
        search.options.remove("contacts");
        search.reload();
    }

    void dolphinPlaces()
    {
        QVERIFY(search.integrated("dolphin"));
        const auto folder = QDir::home().filePath("A folder #1");
        QVERIFY(QDir().mkpath(folder));
        KFilePlacesModel places;
        places.addPlace("RayBookmark fixture", QUrl::fromLocalFile(folder));
        places.addPlace("RayBookmark remote", QUrl("sftp://example.invalid/Ray"));
        search.query("/places RayBookmark", Search::All);
        QCOMPARE(first(), "place:" + folder);
        QCOMPARE(rows.first().title, "RayBookmark fixture");
        QCOMPARE(rows.size(), 1);
        search.query("/dolphin *fixture", Search::All);
        QCOMPARE(first(), "place:" + folder);
        search.query("places", Search::Commands);
        QCOMPARE(first(), "builtin:places");
        search.options.setValue("exclude", QStringList{folder});
        search.reload();
        search.query("/places RayBookmark", Search::All);
        QVERIFY(rows.isEmpty());
        search.options.remove("exclude");
        search.options.setValue("dolphin", false);
        search.reload();
        search.query("/places", Search::All);
        QVERIFY(rows.isEmpty());
        search.query("places", Search::Commands);
        QVERIFY(first() != "builtin:places");
        search.options.remove("dolphin");
        search.reload();
    }

    void fileWorker()
    {
        const QString path = QDir::home().filePath("two words +.txt");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        search.query(path, Search::Files);
        QTRY_COMPARE(first(), "file:" + path);
        search.options.setValue("exclude", QStringList{path});
        search.reload();
        search.query(path, Search::Files);
        QTest::qWait(170);
        QVERIFY(rows.isEmpty());
        search.options.remove("exclude");
        search.reload();
        for (int i = 0; i < 500; ++i)
            search.query("file " + QString::number(i), Search::Files);
        search.query(path, Search::Files);
        QTRY_COMPARE(first(), "file:" + path);
        search.cancel(true);
    }
    void clipboard()
    {
        auto bus = QDBusConnection::sessionBus();
        // Do not request a single history item without an isolated fake service.
        QVERIFY(bus.registerService("org.kde.klipper"));
        QVERIFY(bus.registerObject("/klipper", &klipper, QDBusConnection::ExportAllSlots));
        search.query("alpha", Search::All);
        QTest::qWait(70);
        QCOMPARE(klipper.calls, 0);
        search.query("alpha", Search::Clipboard);
        QTRY_COMPARE(first(), "clip:0");
        QCOMPARE(rows.size(), 2);
        QCOMPARE(klipper.calls, 1);
        search.query("/clipboard β", Search::All);
        QTRY_COMPARE(first(), "clip:3");
        search.remember(rows.first());
        search.query("/clipboard [a-c]*t?xt", Search::All);
        QTRY_COMPARE(first(), "clip:0");
        QCOMPARE(rows.size(), 2);

        search.query("other", Search::Clipboard);
        search.query("upper abc", Search::All);
        QTest::qWait(60);
        QCOMPARE(rows.first().title, "ABC");
        search.options.setValue("clipboard", false);
        search.query("", Search::Clipboard);
        QVERIFY(rows.isEmpty());
    }
    void aliasesAndHistory()
    {
        QVERIFY(search.setAlias("builtin:note", "nn"));
        QVERIFY(!search.setAlias("builtin:upper", "nn"));
        QVERIFY(!search.setAlias("builtin:note", "a long phrase"));
        search.query("nn test", Search::All);
        QCOMPARE(first(), "builtin:note");
        QCOMPARE(rows.first().payload, "test");
        QVERIFY(search.setAlias("builtin:note", ""));
        search.query("Dolphin", Search::Apps);
        QVERIFY(first().startsWith("app:"));
        const auto item = rows.first();
        search.remember(item);

        search.query("", Search::All);
        QCOMPARE(first(), item.id);
        search.forget();

        QVERIFY(search.options.value("usage").toMap().isEmpty());
    }
    void activity()
    {
        QVERIFY(search.clearHistory());
        search.query("Dolphin", Search::Apps);
        search.record(rows.first());
        search.query("note Secret note", Search::All);
        search.record(rows.first());
        search.query("sensitive clip", Search::Clipboard);
        search.record({"clip:3", "sensitive clip", {}, "edit-paste", "Clipboard", "sensitive clip"});
        search.query("", Search::Activity);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.first().title, "Clipboard item");
        QCOMPARE(rows.last().payload, "Dolphin");
        search.query("sensitive", Search::Activity);
        QVERIFY(rows.isEmpty());
        search.query("/history Secret", Search::All);
        QVERIFY(rows.isEmpty());
        search.options.setValue("history", false);
        search.query("Kate", Search::Apps);
        search.record(rows.first());
        search.query("", Search::Activity);
        QCOMPARE(rows.size(), 3);
        QVERIFY(search.clearHistory());
        search.query("", Search::Activity);
        QVERIFY(rows.isEmpty());
        search.options.setValue("history", true);
    }
    void urlsAndNotes()
    {
        QVERIFY(Actions::directUrl("file:///home/me/document").isEmpty());
        QVERIFY(Actions::directUrl("javascript:test").isEmpty());
        QCOMPARE(Actions::directUrl("example.org").scheme(), "https");
        search.query("c++ & 100%", Search::All);
        QTRY_COMPARE(first(), "web:search");
        QCOMPARE(rows.first().payload, "https://duckduckgo.com/?q=c%2B%2B%20%26%20100%25");
        search.options.setValue("web", false);
        search.query("weather Oslo", Search::All);
        QTest::qWait(250);
        for (const auto &row : std::as_const(rows))
            QVERIFY(row.category != "Web");
        QString error;
        QFile note(Actions::makeNote("Testing a note", &error));
        QVERIFY2(note.open(QIODevice::ReadOnly), qPrintable(error));
        QCOMPARE(note.readAll(), "Testing a note\n");
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir temp;
    if (!TestDesktop::isolate(temp) || !TestDesktop::installApps(temp))
        return 1;
    QApplication app(argc, argv);
    app.setApplicationName("raytest");
    app.setOrganizationName("RayTest");
    KLocalizedString::setApplicationDomain("ray");
    SearchTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "search_test.moc"
