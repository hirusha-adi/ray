#include "launcher.h"
#include "preview.h"
#include <KIconTheme>
#include <KLocalizedString>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QToolButton>
#include <QtTest>

class LauncherTest : public QObject
{
    Q_OBJECT
    Launcher panel;
    QLineEdit *field = panel.findChild<QLineEdit *>("search");
    QListView *list = panel.findChild<QListView *>("results");

    void snapshot(QString name)
    {
        if (const auto dir = qEnvironmentVariable("RAY_TEST_SNAPSHOTS"); !dir.isEmpty())
            QVERIFY(panel.grab().save(dir + "/" + name + ".png"));
    }
private slots:
    void init()
    {
        panel.summon();
        QTest::qWait(30);
        QVERIFY(panel.isVisible());
        QVERIFY(list->isVisible());
        QVERIFY(field->text().isEmpty());
    }
    void cleanup() { panel.hide(); }

    void firstLaunch()
    {
        QCOMPARE(list->model()->rowCount(), 5);
        QCOMPARE(list->currentIndex().row(), 0);
        snapshot("glass");
        QTest::keyClick(field, Qt::Key_Down);
        QCOMPARE(list->currentIndex().row(), 1);
        QTest::keyClick(field, Qt::Key_Tab);
        QVERIFY(field->placeholderText().contains("actions"));
        snapshot("context");
        QTest::keyClick(field, Qt::Key_Escape);
        QCOMPARE(list->model()->rowCount(), 5);
        QTest::keyClick(field, Qt::Key_Escape);
        QVERIFY(!panel.isVisible());
    }

    void settings()
    {
        QTest::keyClick(field, Qt::Key_Comma, Qt::ControlModifier);
        auto *box = panel.findChild<QCheckBox *>("flat");
        QVERIFY(box->isVisible());
        snapshot("settings");
        box->setChecked(true);
        for (auto *button : panel.findChildren<QPushButton *>())
            if (button->text() == "Save")
                button->click();
        QVERIFY(panel.flat());
        QVERIFY(field->isVisible());
        field->setText("Dolphin");
        QTest::qWait(50);
        QCOMPARE(list->currentIndex().data().toString(), "Dolphin");
        snapshot("flat");
        panel.setFlat(false);
    }

    void navigation()
    {
        QTest::keyClick(field, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClicks(field, "dolp");
        QCOMPARE(list->currentIndex().data().toString(), "Dolphin");
        QTest::keyClick(field, Qt::Key_K, Qt::ControlModifier);
        QTest::keyClicks(field, "dox");
        QTest::keyClick(field, Qt::Key_Return);
        field->setText("dox");
        QCOMPARE(list->currentIndex().data().toString(), "Dolphin");
        QTest::keyClick(field, Qt::Key_0, Qt::ControlModifier);
        field->setText("2+3*4");
        QTRY_COMPARE(list->currentIndex().data().toString(), "14");
        snapshot("math");
        QTest::keyClick(field, Qt::Key_Space, Qt::ControlModifier);
        QVERIFY(panel.findChild<Preview *>()->isVisible());
        QTest::keyClick(field, Qt::Key_Escape);
        QVERIFY(list->isVisible());
    }

    void wildcardSearch()
    {
        QFile file(QDir::home().filePath("crest"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QTest::keyClick(field, Qt::Key_2, Qt::ControlModifier);
        QTest::keyClicks(field, "{t,cr}est");
        QTRY_COMPARE(list->currentIndex().data().toString(), "crest");
        QTest::keyClick(field, Qt::Key_Tab);
        QTest::keyClicks(field, "copy p?th");
        QCOMPARE(list->model()->rowCount(), 1);
        QCOMPARE(list->currentIndex().data().toString(), "Copy path");
        QTest::keyClick(field, Qt::Key_Escape);
        QCOMPARE(field->text(), "{t,cr}est");
        QTRY_COMPARE(list->currentIndex().data().toString(), "crest");
    }

    void immediateEnter()
    {
        field->setText("10*52");
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_VERIFY(!panel.isVisible());
        QCOMPARE(QApplication::clipboard()->text(), "520");
    }

    void hiddenQueries()
    {
        field->setText("17+34");
        QTest::keyClick(field, Qt::Key_Return);
        field->setText("Dolphin");
        QTest::qWait(320);
        QVERIFY(panel.isVisible());
        QCOMPARE(list->currentIndex().data().toString(), "Dolphin");
        panel.hide();
        panel.summon();
        QTest::qWait(80);
        QVERIFY(panel.isVisible());
    }

    void wrapAndHistory()
    {
        field->setText("42*5");
        QTRY_COMPARE(list->currentIndex().data().toString(), "210");
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(!panel.isVisible());
        panel.summon();
        QTest::keyClick(field, Qt::Key_Up);
        QCOMPARE(list->currentIndex().row(), list->model()->rowCount() - 1);
        QVERIFY(field->text().isEmpty());
        QTest::keyClick(field, Qt::Key_Down);
        QCOMPARE(list->currentIndex().row(), 0);
        QTest::keyClick(field, Qt::Key_Left);
        QVERIFY(field->placeholderText().contains("history"));
        QCOMPARE(list->currentIndex().data().toString(), "210");
        auto *clear = panel.findChild<QToolButton *>("clearHistory");
        QVERIFY(clear->isVisible());
        snapshot("history");
        QTest::keyClick(field, Qt::Key_Right);
        QCOMPARE(list->model()->rowCount(), 5);
        QTest::keyClick(field, Qt::Key_Right);
        QVERIFY(field->placeholderText().contains("application"));
        QTest::keyClick(field, Qt::Key_Left);
        QCOMPARE(list->model()->rowCount(), 5);
        QTest::keyClick(field, Qt::Key_5, Qt::ControlModifier);
        QTest::keyClicks(field, "42");
        QCOMPARE(list->model()->rowCount(), 1);
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(field->text(), "42*5");
        QTRY_COMPARE(list->currentIndex().data().toString(), "210");
        QTest::keyClick(field, Qt::Key_Left);
        QCOMPARE(field->cursorPosition(), 3);
        QTest::keyClick(field, Qt::Key_Left, Qt::AltModifier);
        QVERIFY(clear->isVisible());
        clear->click();
        QCOMPARE(list->model()->rowCount(), 0);
        QVERIFY(!clear->isVisible());
        QTest::keyClick(field, Qt::Key_Comma, Qt::ControlModifier);
        auto *record = panel.findChild<QCheckBox *>("history");
        QVERIFY(record->isVisible());
        record->setChecked(false);
        for (auto *button : panel.findChildren<QPushButton *>())
            if (button->text() == "Save")
                button->click();
        field->setText("1+2");
        QTRY_COMPARE(list->currentIndex().data().toString(), "3");
        QTest::keyClick(field, Qt::Key_Return);
        panel.summon();
        QTest::keyClick(field, Qt::Key_Left);
        QCOMPARE(list->model()->rowCount(), 0);
        QVERIFY(!clear->isVisible());
    }
    void repeat()
    {
        for (int i = 0; i < 80; ++i) {
            field->setText("5 miles in km");
            field->setText("kind:pdf");
            field->setText("kate");
            panel.toggle();
            QVERIFY(!panel.isVisible());
            QVERIFY(field->text().isEmpty());
            panel.toggle();
            QVERIFY(panel.isVisible());
        }
        QTest::qWait(250);
        QCOMPARE(list->model()->rowCount(), 5);
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!home.isValid())
        return 1;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath(".config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath(".local/share").toUtf8());
    qputenv("XDG_CACHE_HOME", home.filePath(".cache").toUtf8());
    KIconTheme::initTheme();
    QApplication app(argc, argv);
    KLocalizedString::setApplicationDomain("ray");
    app.setWindowIcon(QIcon(RAY_ICON_PATH));
    app.setOrganizationName("RayTest");
    app.setApplicationName("raytest");
    QSettings settings;
    settings.setValue("browser", false);
    LauncherTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "launcher_test.moc"
