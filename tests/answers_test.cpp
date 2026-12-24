#include "answers.h"
#include <QtTest>

class AnswersTest : public QObject
{
    Q_OBJECT

    Answers provider;
    quint64 serial = 0;

    QList<Result> query(const QString &text)
    {
        QSignalSpy spy(&provider, &Answers::ready);
        provider.search(text, ++serial);
        if (spy.isEmpty() && !spy.wait(1500))
            return {};
        return spy.constLast().at(1).value<QList<Result>>();
    }

private Q_SLOTS:
    void calculation_data()
    {
        QTest::addColumn<QString>("query");
        QTest::addColumn<QString>("expected");
        QTest::newRow("product") << "956*23.94" << "22886.64";
        QTest::newRow("fraction") << "2020/15" << "134.666666667";
        QTest::newRow("percent") << "15% of 85" << "12.75";
        QTest::newRow("sqrt") << "√144" << "12";
        QTest::newRow("formula") << "=sqrt(81) × 5 + sin(π/2)" << "46";
        QTest::newRow("negative") << "-5-7" << "-12";
        QTest::newRow("constant") << "pi" << "3.14159265359";
        QTest::newRow("signed constant") << "=-e" << "-2.71828182846";
        QTest::newRow("negative power") << "2^-3" << "0.125";
        QTest::newRow("percent addition") << "40 + 15%" << "46";
        QTest::newRow("degrees") << "sin(90°)" << "1";
        QTest::newRow("temperature") << "32°F in Celsius" << "0 °C";
        QTest::newRow("kelvin") << "340K in F" << "152.33 °F";
        QTest::newRow("fahrenheit") << "32C" << "89.6 °F";
        QTest::newRow("pounds") << "25 lbs" << "11.33980925 kg";
        QTest::newRow("feet") << "32 ft to meters" << "9.7536 m";
        QTest::newRow("miles") << "5 miles in km" << "8.04672 km";
        QTest::newRow("storage") << "1024 B to KiB" << "1 KiB";
        QTest::newRow("speed") << "60 mph to km/h" << "96.56064 km/h";
    }

    void calculation()
    {
        QFETCH(QString, query);
        QFETCH(QString, expected);
        const auto rows = this->query(query);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().category, "Answers");
        QCOMPARE(rows.first().title, expected);
        QCOMPARE(rows.first().payload, expected);
    }

    void currencies()
    {
        for (const auto &text : {"300 krone in euros", "€200 in USD", "100 USD to AUD", "100 yen", "$100"}) {
            auto result = query(text);
            QVERIFY2(!result.isEmpty(), text);
            QVERIFY2(result.first().subtitle.contains("Offline"), text);
            QVERIFY(result.first().title.contains(QRegularExpression("[0-9]")));
        }
    }

    void invalid()
    {
        for (const auto &text :
             {"edit",         "123",     "1+",         "1/0",     "sin(",  "1 kg to m",   "10 apples to pears",
              "1+command(1)", "plot(2)", "1+save(2)",  "-file 2", "2:3",   "1+2\nplot()", "1+3;echo hello",
              "1++",          "1$(pwd)", "=export(1)", "1 == 2",  "3.2.5", "1+()",        "pine",
              "pie",          "3 +* 2",  "1+!2",       "5 6"}) {
            for (const auto &row : query(text))
                QVERIFY2(row.subtitle != "Calculator" && !row.subtitle.contains("→"), text);
        }
    }

    void dictionary()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull())
                qunsetenv("XDG_DATA_HOME");
            else
                qputenv("XDG_DATA_HOME", previous);
        });
        qputenv("XDG_DATA_HOME", temp.path().toUtf8());
        auto links = query("define rayfixture");
        QVERIFY(!links.isEmpty());
        QCOMPARE(links.last().category, "Web");

        QVERIFY(QDir(temp.path()).mkpath("ray/wordnet"));
        QFile index(temp.filePath("ray/wordnet/index.noun"));
        QVERIFY(index.open(QIODevice::WriteOnly));
        index.write("  1 Test data\nalpha n 1 0 1 0 00000000\nrayfixture n 1 2 @ ~ 1 0 00000006\n");
        index.close();
        QFile data(temp.filePath("ray/wordnet/data.noun"));
        QVERIFY(data.open(QIODevice::WriteOnly));
        data.write("alpha\n00000006 00 n 01 rayfixture 0 00 | a mock definition; \"example\"  \n");
        data.close();
        const auto rows = query("define rayfixture");
        QVERIFY(!rows.isEmpty());
        QCOMPARE(rows.first().title, "a mock definition");
        QVERIFY(rows.first().subtitle.contains("WordNet"));
    }

    void clock()
    {
        for (const auto &text : {"time in Paris", "Japan local time", "now", "tomorrow", "in 5 days",
                                 "10am UTC to London", "3 days ago", "days until 2031-12-24"}) {
            const auto rows = query(text);
            QVERIFY2(!rows.isEmpty(), text);
            QCOMPARE(rows.first().category, "Answers");
        }
        QVERIFY(query("time in Madeup City").isEmpty());
        QVERIFY(query("27:00 UTC to London").isEmpty());
    }

    void links()
    {
        for (const auto &input : {"define ray", "weather dublin", "flight QF19", "QF19", "stock AAPL", "$AAPL",
                                  "translate hello to Italian", "sports NBA", "maps London", "news Australia",
                                  "weather", "Melbourne forecast", "Australia scores", "AAPL stock"}) {
            auto rows = query(input);
            QVERIFY2(!rows.isEmpty(), input);
            QCOMPARE(rows.last().category, "Web");
            QCOMPARE(QUrl(rows.last().payload).scheme(), "https");
        }
        QCOMPARE(query("wiki C++ & Qt").last().payload,
                 "https://en.wikipedia.org/w/index.php?search=C%2B%2B%20%26%20Qt");
        QCOMPARE(query("translate A & B to French").last().payload,
                 "https://translate.google.com/?sl=auto&tl=fr&op=translate&text=A%20%26%20B");
    }

    void supersededQueries()
    {
        QSignalSpy spy(&provider, &Answers::ready);
        provider.search("9^9^9", ++serial);
        QTest::qWait(10);
        spy.clear();
        for (int i = 0; i < 100; ++i)
            provider.search(QString("%1+1").arg(i), ++serial);
        QVERIFY(spy.wait(1500));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.first().first().toULongLong(), serial);
        auto rows = spy.first().at(1).value<QList<Result>>();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().title, "100");
    }
};

QTEST_GUILESS_MAIN(AnswersTest)
#include "answers_test.moc"
