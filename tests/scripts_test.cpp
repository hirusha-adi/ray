#include "scripts.h"
#include <QtTest>

class ScriptsTest : public QObject
{
    Q_OBJECT
    QTemporaryDir home;

    void write(const QString &name, const QByteArray &data)
    {
        QFile file(home.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        QVERIFY(qputenv("HOME", home.path().toUtf8()));
        write("startup", "echo unexpected > startup-ran\n");
        QVERIFY(qputenv("BASH_ENV", home.filePath("startup").toUtf8()));
        QVERIFY(qputenv("ENV", home.filePath("startup").toUtf8()));
    }
    void names()
    {
        QCOMPARE(Scripts::key("@TeST.1-2_a"), "@test.1-2_a");
        QCOMPARE(Scripts::key("@" + QString(64, 'a')).size(), 65);
        QVERIFY(Scripts::key("@" + QString(65, 'a')).isEmpty());
        for (const auto &bad : {"", "@", "test", "@@test", "@.test", "@test 1", "@test\n", "@test*", "@x/y", "@ő"})
            QVERIFY(Scripts::key(bad).isEmpty());
    }
    void paths()
    {
        QCOMPARE(Scripts::path("~/script.sh"), home.filePath("script.sh"));
        QCOMPARE(Scripts::path("/test/$HOME"), "/test/$HOME");
        for (const auto &bad : {"", "relative", "file:///test", ":/test", "$HOME/script", "/path\nother"})
            QVERIFY(Scripts::path(bad).isEmpty());
        QVERIFY(Scripts::path("/test" + QString(QChar::Null) + ".sh").isEmpty());
        QVERIFY(!Scripts::validateFile(home.path()).isEmpty());
        QVERIFY(!Scripts::run("~/missing", this, {}).isEmpty());
    }
    void literalPath()
    {
        const QString name = "a b;$(touch unexpected).sh";
        write(name, "[[ $# == 0 && -z $BASH_ENV && -z $ENV ]] || exit 9\nprintf '%s' \"$0\" > result\n");
        QVERIFY(Scripts::validateFile(home.filePath(name)).isEmpty());
        QString error;
        QObject owner;
        QVERIFY(Scripts::run("~/" + name, &owner, [&](const QString &message) { error = message; }).isEmpty());
        QTRY_VERIFY(owner.children().isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QFile file(home.filePath("result"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), home.filePath(name).toUtf8());
        QVERIFY(!QFileInfo::exists(home.filePath("unexpected")));
        QVERIFY(!QFileInfo::exists(home.filePath("startup-ran")));
    }
    void failure()
    {
        write("fail", "exit 23\n");
        QStringList errors;
        QObject owner;
        QVERIFY(Scripts::run("~/fail", &owner, [&](const QString &message) { errors << message; }).isEmpty());
        QTRY_VERIFY(owner.children().isEmpty());
        QCOMPARE(errors.size(), 1);
        QVERIFY(errors.first().contains("23"));
    }
};

QTEST_GUILESS_MAIN(ScriptsTest)
#include "scripts_test.moc"
