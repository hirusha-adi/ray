#include "glob.h"
#include <QtTest>

class GlobTest : public QObject
{
    Q_OBJECT
private slots:
    void patterns()
    {
        QVERIFY(Glob("*est").matches("test"));
        QVERIFY(Glob("*est").matches("est"));
        QVERIFY(!Glob("*est").matches("test.md"));
        QVERIFY(Glob("{t,cr}est").matches("crest"));
        QVERIFY(Glob("{t,cr}est").matches("test"));
        QVERIFY(!Glob("{t,cr}est").matches("guest"));
        QVERIFY(Glob("[a-c]def").matches("Bdef"));
        QVERIFY(!Glob("[a-c]def").matches("ddef"));
        QVERIFY(Glob("[!a-c]def").matches("ddef"));
        QVERIFY(Glob("[[:digit:]]?.png").matches("1猫.PNG"));
        QVERIFY(Glob("caf?.*").matches("Café.png"));
        QVERIFY(!Glob("?.png").matches("aa.png"));
        QVERIFY(Glob(R"(a\*b)").matches("a*b"));
        QVERIFY(!Glob(R"(a\*b)").matches("aXb"));
        QVERIFY(Glob(R"(\[x\]*.cpp)").matches("[x] icon.cpp"));
        QVERIFY(Glob("file+(?)").matches("file+(1)"));
    }
    void braces()
    {
        QVERIFY(Glob("{cat,{dog,fish}}.{png,jpg}").matches("fish.png"));
        QVERIFY(Glob("ab{,c}").matches("ab"));
        QVERIFY(Glob("v{01..05..2}").matches("v03"));
        QVERIFY(!Glob("v{01..05..2}").matches("v04"));
        QVERIFY(Glob("{c..a}").matches("b"));
        QVERIFY(!Glob("{1..999999999}").isValid());
        QVERIFY(!Glob(QString("{a,b}").repeated(9)).isValid());
        QVERIFY(Glob("half{a,b").matches("half{a,b"));
        QVERIFY(Glob("[abc").matches("[abc"));
    }
    void paths()
    {
        QVERIFY(Glob("src/**/*.cpp").matchesPath("src/main.cpp"));
        QVERIFY(Glob("src/**/*.cpp").matchesPath("src/a/b/main.cpp"));
        QVERIFY(!Glob("src/*.cpp").matchesPath("src/a/main.cpp"));
        QVERIFY(Glob("**/a/**/b.*").matchesPath("dir/a/folder/b.txt"));
        QVERIFY(!Glob("**/*.txt").matchesPath(".hidden/b.txt"));
        QVERIFY(Glob("**/.*").matchesPath("folder/.config"));
    }
};
QTEST_GUILESS_MAIN(GlobTest)
#include "glob_test.moc"
