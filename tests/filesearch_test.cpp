#include "fileclient.h"
#include "filesearch.h"
#include "testdesktop.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <sys/resource.h>
#include <sys/stat.h>

class FileSearchTest : public QObject
{
    Q_OBJECT

    static void writeFile(const QString &relative, const QByteArray &data = {})
    {
        const QString path = QDir::home().filePath(relative);
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    }

    static QStringList matches(const QString &text, const QStringList &skip = {}, const QString &desktopId = {})
    {
        FileSearch search;
        search.setExclusions(skip);
        QSignalSpy spy(&search, &FileSearch::ready);
        QSignalSpy finished(&search, &FileSearch::finished);
        search.search(text, 123, desktopId);
        if (!finished.wait(3000) || spy.isEmpty())
            return {"TIMEOUT"};
        QStringList paths;
        for (const auto &row : spy.last()[1].value<QList<Result>>())
            paths << QDir::home().relativeFilePath(row.payload);
        return paths;
    }

private Q_SLOTS:
    void initTestCase()
    {
        writeFile(".config/baloofilerc", "[Basic Settings]\nIndexing-Enabled=false\n");
        // Keep the OS's MIME definitions while indexing only the synthetic app fixtures.
        QVERIFY(QDir::home().mkpath(".local/share"));
        QVERIFY(QFile::link("/usr/share/mime", QDir::home().filePath(".local/share/mime")));
        writeFile(".local/share/applications/ray-pdf.desktop",
                  "[Desktop Entry]\nType=Application\nName=Ray PDF\nExec=/usr/bin/true %f\n"
                  "MimeType=application/pdf;application/octet-stream;\n");
        writeFile(".local/share/applications/ray-text.desktop",
                  "[Desktop Entry]\nType=Application\nName=Ray Text\nExec=/usr/bin/true %f\n"
                  "MimeType=text/plain;\n");
        writeFile(".local/share/applications/ray-none.desktop",
                  "[Desktop Entry]\nType=Application\nName=Ray None\nExec=/usr/bin/true\n");
        writeFile("report.pdf");
        writeFile("Documents/Quarterly report.pdf");
        writeFile("My folder/Café.png");
        writeFile("My folder/Invoice.txt");
        writeFile("My folder/January.eml", "From: Alex Doe\r\nTo: Ren\r\n\r\nFrom: Morgan\r\n");
        writeFile("My folder/January.ics");
        writeFile("My folder/January.vcf");
        writeFile("Private/Secret.txt");
        writeFile("Private/Accounts/HiddenLedger.txt");
        writeFile("Private2/Public.txt");
        writeFile(".hidden/Ghost.txt");
        QVERIFY(QFile::link(QDir::home().filePath("Private"), QDir::home().filePath("Link")));
    }

    void relevance()
    {
        QCOMPARE(matches("report"), QStringList({"report.pdf", "Documents/Quarterly report.pdf"}));
        QCOMPARE(matches("invce"), QStringList({"My folder/Invoice.txt"}));
        QCOMPARE(matches("cAfÉ"), QStringList({"My folder/Café.png"}));
        QCOMPARE(matches("cafe"), QStringList({"My folder/Café.png"}));
        QCOMPARE(matches("kind:folder My"), QStringList({"My folder"}));
        QCOMPARE(matches("kind:pdf -quarterly"), QStringList({"report.pdf"}));
        QCOMPARE(matches("name:report NOT quarterly"), QStringList({"report.pdf"}));
        QCOMPARE(matches("name:report OR January").size(), 5);
    }

    void metadata()
    {
        QCOMPARE(matches("kind:contacts"), QStringList({"My folder/January.vcf"}));
        QCOMPARE(matches("kind:event"), QStringList({"My folder/January.ics"}));
        QCOMPARE(matches("from:\"Alex Doe\" to:ren"), QStringList({"My folder/January.eml"}));
        QVERIFY(matches("from:morgan").isEmpty());
        QCOMPARE(matches("pdfs from today").size(), 2);
        QCOMPARE(matches("kind:images date:" + QDate::currentDate().toString(Qt::ISODate)).size(), 1);
        QVERIFY(matches("modified:yesterday").isEmpty());
        QVERIFY(matches("modified:<today").isEmpty());
        QCOMPARE(matches("modified:>=today ext:pdf").size(), 2);
        QVERIFY(matches("modified:invalid").isEmpty());
        QCOMPARE(matches("/PDF").size(), 2);
        QCOMPARE(matches("ext:png in:\"" + QDir::homePath() + "/My folder\""), QStringList({"My folder/Café.png"}));
    }

    void pathCompletionAndPrivacy()
    {
        QCOMPARE(matches("~/My folder/Inv"), QStringList({"My folder/Invoice.txt"}));
        QCOMPARE(matches(QDir::home().filePath("report.pdf")), QStringList({"report.pdf"}));
        const QStringList skip{QDir::home().filePath("Private/")};
        QVERIFY(matches("Secret", skip).isEmpty());
        QVERIFY(matches("~/Private/Secret.txt", skip).isEmpty());
        QVERIFY(matches("~/Link/Secret.txt", skip).isEmpty());
        QVERIFY(matches("in:Link", skip).isEmpty());
        QVERIFY(matches("HiddenLedger", skip).isEmpty());
        QVERIFY(matches("in:Link/Accounts", skip).isEmpty());
        QVERIFY(matches("~/Link/Accounts/HiddenLedger.txt", skip).isEmpty());
        QVERIFY(matches("Secret", {QDir::home().filePath("Link")}).isEmpty());
        QVERIFY(matches("~/Private/Secret.txt", {QDir::home().filePath("Link")}).isEmpty());
        QVERIFY(matches("~/Private2/../Private/Secret.txt", skip).isEmpty());
        QCOMPARE(matches("Public", skip), QStringList({"Private2/Public.txt"}));
        QVERIFY(matches("Ghost").isEmpty());
    }

    void cancellationAndScopeChanges()
    {
        FileSearch search;
        QSignalSpy spy(&search, &FileSearch::ready);
        search.search("Secret", 8);
        search.cancel();
        QTest::qWait(75);
        QVERIFY(spy.isEmpty());
        search.search("Secret", 9);
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.first()[1].value<QList<Result>>().size(), 1);
        search.setExclusions({QDir::home().filePath("Private")});
        search.search("Secret", 10);
        QVERIFY(spy.wait(3000));
        QVERIFY(spy.last()[1].value<QList<Result>>().isEmpty());
    }

    void applicationScope()
    {
        const QString pdf = "ray-pdf.desktop";
        const QString editor = "ray-text.desktop";
        QCOMPARE(matches("report", {}, pdf), QStringList({"report.pdf", "Documents/Quarterly report.pdf"}));
        QVERIFY(matches("report", {}, editor).isEmpty());
        QVERIFY(matches("kind:image", {}, pdf).isEmpty());
        QVERIFY(matches("report", {}, "ray-none.desktop").isEmpty());
        QVERIFY(matches("report", {}, "ray-missing.desktop").isEmpty());
        QVERIFY(matches("report", {}, "../ray-pdf.desktop").isEmpty());
        writeFile("Checklist.md");
        QCOMPARE(matches("Checklist", {}, editor), QStringList({"Checklist.md"}));
        QCOMPARE(matches("~/report.pdf", {}, pdf), QStringList({"report.pdf"}));
        QVERIFY(matches("~/report.pdf", {}, editor).isEmpty());
        QVERIFY(matches("Secret", {QDir::home().filePath("Private")}, editor).isEmpty());
        QCOMPARE(matches("~/My folder/", {}, pdf).size(), 0);
        QVERIFY(QFile::link(QDir::home().filePath("report.pdf"), QDir::home().filePath("Alias.txt")));
        QVERIFY(matches("~/Alias.txt", {}, editor).isEmpty());

        const auto base = QUrl::fromLocalFile(QDir::homePath() + '/').toEncoded();
        writeFile(".local/share/recently-used.xbel",
                  "<xbel version=\"1.0\"><bookmark href=\"" + base +
                      "report.pdf\" modified=\"2025-01-01T12:00:00Z\"/>"
                      "<bookmark href=\"" +
                      base + "My%20folder/Invoice.txt\" modified=\"2025-01-02T12:00:00Z\"/></xbel>");
        QCOMPARE(matches("", {}, pdf), QStringList({"report.pdf"}));
        QCOMPARE(matches("", {}, editor), QStringList({"My folder/Invoice.txt"}));
        QVERIFY(matches("", {}, "ray-missing.desktop").isEmpty());
        QVERIFY(matches("", {QDir::home().filePath("My folder")}, editor).isEmpty());

        FileSearch search;
        QSignalSpy spy(&search, &FileSearch::ready);
        search.search("report", 41, pdf);
        search.search("report", 42, editor);
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.first().first().toULongLong(), 42);
        QVERIFY(spy.first()[1].value<QList<Result>>().isEmpty());
        search.search("report", 43);
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.last()[1].value<QList<Result>>().size(), 2);
        QVERIFY(QFile::remove(QDir::home().filePath(".local/share/recently-used.xbel")));
    }

    void workerStartupFailure()
    {
        FileClient client;
        QSignalSpy rows(&client, &FileClient::ready);
        QSignalSpy errors(&client, &FileClient::error);
        // Exhaust this test process's file descriptors only while Qt starts
        // the child. Creating the worker's pipes should fail synchronously.
        struct rlimit previous;
        QVERIFY(::getrlimit(RLIMIT_NOFILE, &previous) == 0);
        auto limit = previous;
        limit.rlim_cur = 3;
        QVERIFY(::setrlimit(RLIMIT_NOFILE, &limit) == 0);
        client.search("report", 1);
        QVERIFY(::setrlimit(RLIMIT_NOFILE, &previous) == 0);
        QTRY_COMPARE(errors.size(), 1);
        QVERIFY(!client.isSearching());
        QVERIFY(rows.isEmpty());
        client.search("report", 2);
        QVERIFY(rows.wait(3500));
        QCOMPARE(rows.last()[0].toULongLong(), 2);
        QCOMPARE(rows.last()[1].value<QList<Result>>().size(), 2);
        QCOMPARE(errors.size(), 1);
    }

    void unusableRecentDocuments()
    {
        const auto path = QDir::home().filePath(".local/share/recently-used.xbel");
        QVERIFY(::mkfifo(QFile::encodeName(path).constData(), 0600) == 0);
        const auto cleanup = qScopeGuard([&] { QFile::remove(path); });
        // Exercise the real helper process. Its watchdog also bounds this test
        // if a regression causes a blocking read on the pipe.
        FileClient client;
        QSignalSpy rows(&client, &FileClient::ready);
        QSignalSpy errors(&client, &FileClient::error);
        client.search("report", 1);
        QVERIFY(rows.wait(3500));
        QCOMPARE(rows.last()[1].value<QList<Result>>().size(), 2);
        QVERIFY(QFile::remove(path));
        const auto url = QUrl::fromLocalFile(QDir::home().filePath("report.pdf")).toEncoded();
        writeFile(".local/share/recently-used.xbel",
                  "<xbel version=\"1.0\"><bookmark href=\"" + url + "\" modified=\"2025-01-01T12:00:00Z\"/></xbel>");
        client.search("", 2);
        QVERIFY(rows.wait(3500));
        QCOMPARE(rows.last()[1].value<QList<Result>>().size(), 1);
        QVERIFY(errors.isEmpty());
    }

    void globFilters()
    {
        for (auto name : {"test", "crest", "nested/guest", "testing", "test.md", "adef", "bdef", "nested/cdef", "ddef",
                          "one draft.pdf", "nested/final.pdf", ".hidden.pdf"})
            writeFile("Patterns/" + QString::fromLatin1(name));
        auto within = [](const QString &pattern) { return matches("in:Patterns " + pattern); };
        QCOMPARE(within("*est"), QStringList({"Patterns/test", "Patterns/crest", "Patterns/nested/guest"}));
        QCOMPARE(within("{t,cr}est"), QStringList({"Patterns/test", "Patterns/crest"}));
        QCOMPARE(within("[a-c]def"), QStringList({"Patterns/adef", "Patterns/bdef", "Patterns/nested/cdef"}));
        QCOMPARE(within("[!a-c]def"), QStringList({"Patterns/ddef"}));
        QCOMPARE(within("name:?est"), QStringList({"Patterns/test"}));
        QCOMPARE(within("ext:{md,pdf} -*draft*"), QStringList({"Patterns/test.md", "Patterns/nested/final.pdf"}));
        QCOMPARE(within("kind:pdf NOT *draft*"), QStringList({"Patterns/nested/final.pdf"}));
        QCOMPARE(within("name:\"* draft.pdf\""), QStringList({"Patterns/one draft.pdf"}));
        QCOMPARE(within(R"(*\ draft.pdf)"), QStringList({"Patterns/one draft.pdf"}));
        QCOMPARE(matches("~/Patterns/*.pdf"), QStringList({"Patterns/one draft.pdf"}));
        QCOMPARE(matches("~/Patterns/**/*.pdf").size(), 2);
        QCOMPARE(matches("~/Patterns/**/*.pdf -*draft*"), QStringList({"Patterns/nested/final.pdf"}));
        QCOMPARE(matches("~/Patterns/*.pdf NOT *draft*").size(), 0);
        QCOMPARE(matches("~/Patterns/.*.pdf"), QStringList({"Patterns/.hidden.pdf"}));
        QCOMPARE(matches("~/My folder/*.{png,txt}").size(), 2);
        QCOMPARE(matches(R"(~/My\ folder/*.{png,txt} -Inv*)"), QStringList({"My folder/Café.png"}));
        writeFile("Patterns/nested/.dot.pdf");
        writeFile("Patterns/.private/.inside.pdf");
        QCOMPARE(matches("~/Patterns/**/.*.pdf").size(), 2);
        QCOMPARE(within(".*.pdf").size(), 2);
        QCOMPARE(matches("~/Patterns/**/*.pdf").size(), 2);
        writeFile("2026/cat.png");
        QCOMPARE(matches("2026/*"), QStringList({"2026/cat.png"}));
        QCOMPARE(matches("in:Patterns [a-c]def OR in:Patterns ?est").size(), 4);
        QCOMPARE(matches("in:Patterns *", {}, "ray-pdf.desktop").size(), 2);
        const QStringList skip{QDir::home().filePath("Patterns/nested")};
        QCOMPARE(matches("in:Patterns *.pdf", skip), QStringList({"Patterns/one draft.pdf"}));
        QVERIFY(matches("~/Patterns/nested/*", skip).isEmpty());
        QVERIFY(within("{1..999999999}*").isEmpty());
    }

    void boundedResults()
    {
        for (int i = 0; i < 2000; ++i)
            writeFile("Large/Note-" + QString::number(i) + ".txt");
        const auto rows = matches("in:Large Note");
        QCOMPARE(rows.size(), 32);
        QCOMPARE(matches("in:Large Note-1983.txt").first(), QString("Large/Note-1983.txt"));
        QVERIFY(matches(QString(20000, 'x')).isEmpty());
    }

    void latestGenerationWins()
    {
        FileSearch search;
        QSignalSpy spy(&search, &FileSearch::ready);
        for (int i = 0; i < 200; ++i)
            search.search("old", i);
        search.search("Café", 200);
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.first().first().toULongLong(), 200);
        QCOMPARE(spy.first()[1].value<QList<Result>>().size(), 1);
        QFile::remove(QDir::home().filePath("My folder/Café.png"));
        search.search("Café", 201);
        QVERIFY(spy.wait(3000));
        QCOMPARE(spy.last()[1].value<QList<Result>>().size(), 0);
    }
};

// A private, unindexed home keeps tests deterministic and never touches the user's index.
int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!TestDesktop::isolate(home))
        return 1;
    qputenv("XDG_DATA_DIRS", home.filePath(".local/share").toUtf8());
    QCoreApplication app(argc, argv);
    FileSearchTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "filesearch_test.moc"
