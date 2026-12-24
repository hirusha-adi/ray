#include "launcher.h"
#include "preview.h"
#include "testdesktop.h"
#include <KIconTheme>
#include <KLocalizedString>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QFileSystemModel>
#include <QLineEdit>
#include <QListView>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryFile>
#include <QToolButton>
#include <QtTest>

class DesktopCalls : public QDBusVirtualObject
{
public:
    QList<QDBusMessage> calls;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        calls.append(message);
        connection.send(message.createReply());
        return true;
    }
};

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

    void appImageAutostart()
    {
        QTemporaryFile image(QDir::home().filePath("Ray Portable-XXXXXX.AppImage"));
        QVERIFY(image.open());
        QVERIFY(image.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        qputenv("APPIMAGE", image.fileName().toUtf8());
        qputenv("APPDIR", QCoreApplication::applicationDirPath().toUtf8());
        const auto reset = qScopeGuard([] {
            qunsetenv("APPIMAGE");
            qunsetenv("APPDIR");
        });
        auto saveLogin = [this](bool enabled) {
            panel.preferences();
            panel.findChild<QCheckBox *>("autostart")->setChecked(enabled);
            for (auto *button : panel.findChildren<QPushButton *>())
                if (button->text() == "Save")
                    button->click();
        };
        QFile entry(QDir::home().filePath(".config/autostart/io.github.hirusha_adi.ray.desktop"));
        saveLogin(true);
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QVERIFY(entry.readAll().contains("Exec=\"" + image.fileName().toUtf8() + "\" --background\n"));
        entry.close();
        saveLogin(false);
        QVERIFY(!entry.exists());
    }

    void integrationPreferences()
    {
        auto *browser = panel.findChild<QCheckBox *>("browser");
        auto *media = panel.findChild<QCheckBox *>("media");
        auto *tab = panel.findChild<QPushButton *>("integrationsTab");
        QVERIFY(tab && media && browser);
        const auto button = [this](const QString &label) -> QPushButton * {
            for (auto *item : panel.findChildren<QPushButton *>())
                if (item->text() == label && item->isVisible())
                    return item;
            return nullptr;
        };
        panel.preferences();
        tab->click();
        QVERIFY(!browser->isChecked());
        QVERIFY(media->isVisible() && media->isChecked());
        snapshot("integrations");
        media->click();
        QVERIFY(button("Cancel"));
        button("Cancel")->click();
        panel.preferences();
        tab->click();
        QVERIFY(media->isChecked());
        media->click();
        QVERIFY(button("Save"));
        button("Save")->click();
        QVERIFY(!QSettings().value("media", true).toBool());
        panel.preferences();
        tab->click();
        QVERIFY(!media->isChecked());
        media->click();
        button("Save")->click();
        QVERIFY(QSettings().value("media").toBool());
    }

    void desktopControls()
    {
        DesktopCalls desktop;
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerService("org.kde.kglobalaccel"));
        QVERIFY(bus.registerVirtualObject("/component/kwin", &desktop));
        field->setText("overview");
        QCOMPARE(list->currentIndex().data().toString(), "Show Overview");
        QVERIFY(desktop.calls.isEmpty());
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(!panel.isVisible());
        QTRY_COMPARE(desktop.calls.size(), 1);
        QCOMPARE(desktop.calls.first().interface(), "org.kde.kglobalaccel.Component");
        QCOMPARE(desktop.calls.first().member(), "invokeShortcut");
        QCOMPARE(desktop.calls.first().arguments().value(0).toString(), "Overview");
        bus.unregisterObject("/component/kwin");
        bus.unregisterService("org.kde.kglobalaccel");
        QVERIFY(bus.registerService("org.kde.yakuake"));
        QVERIFY(bus.registerVirtualObject("/yakuake/window", &desktop));
        panel.summon();
        field->setText("dropdown");
        QCOMPARE(list->currentIndex().data().toString(), "Toggle Yakuake");
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_COMPARE(desktop.calls.size(), 2);
        QCOMPARE(desktop.calls.last().interface(), "org.kde.yakuake");
        QCOMPARE(desktop.calls.last().member(), "toggleWindowState");
        bus.unregisterObject("/yakuake/window");
        bus.unregisterService("org.kde.yakuake");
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

    void shutdownDuringPreview()
    {
        QTemporaryFile file;
        QVERIFY(file.open());
        QVERIFY(file.write("unfinished preview") > 0);
        file.close();
        QPointer<QProcess> decoder;
        {
            Preview preview(nullptr);
            preview.display({"file", "Example", {}, {}, "Files", file.fileName()});
            decoder = preview.findChild<QProcess *>();
            QVERIFY(decoder);
            QVERIFY(decoder->waitForStarted(2000));
            // Quit without hiding the widget or dispatching the finished signal.
        }
        QVERIFY(decoder.isNull());
    }

    void scriptShortcuts()
    {
        QVERIFY(QDir::home().mkpath("Scripts"));
        QFile script(QDir::home().filePath("Scripts/test task.sh"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        QVERIFY(script.write("printf x >> \"${BASH_SOURCE%/*}/runs\"\n") > 0);
        script.close();
        const auto marker = QDir::home().filePath("Scripts/runs");
        auto click = [this](const QString &name) {
            for (auto *button : panel.findChildren<QPushButton *>()) {
                if (button->isVisible() && (button->objectName() == name || button->text() == name)) {
                    button->click();
                    return true;
                }
            }
            return false;
        };
        auto inputs = [this](const QString &name) {
            auto fields = panel.findChildren<QLineEdit *>(name);
            fields.removeIf([](QLineEdit *edit) { return !edit->isVisible(); });
            return fields;
        };
        auto mappings = [] { return QSettings().value("scripts").toMap(); };
        field->setText("@test");
        QCOMPARE(list->currentIndex().data().toString(), "Set up @test");
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(inputs("scriptKey").size(), 1);
        QCOMPARE(inputs("scriptPath").size(), 1);
        auto *name = inputs("scriptKey").first();
        auto *path = inputs("scriptPath").first();
        QCOMPARE(name->text(), "@test");
        name->setText("test");
        path->setText("~/Scripts/test task.sh");
        QVERIFY(click("Save"));
        QVERIFY(name->isVisible());
        QVERIFY(mappings().isEmpty());
        name->setText("@test");
        path->setText("~/Scripts/missing.sh");
        QVERIFY(click("Save"));
        QVERIFY(path->isVisible());
        QVERIFY(mappings().isEmpty());
        QVERIFY(click("browseScript"));
        auto *files = panel.findChild<QListView *>("scriptFiles");
        QVERIFY(files && files->isVisible());
        auto *fileModel = qobject_cast<QFileSystemModel *>(files->model());
        QVERIFY(fileModel);
        QTRY_VERIFY(fileModel->rowCount(files->rootIndex()) > 0);
        files->setCurrentIndex(fileModel->index(script.fileName()));
        QVERIFY(click("Choose"));
        QCOMPARE(path->text(), script.fileName());
        QVERIFY(!QFileInfo::exists(marker));
        path->setText("~/Scripts/test task.sh");
        snapshot("scripts");
        QVERIFY(click("addScript"));
        QCOMPARE(inputs("scriptKey").size(), 2);
        QCOMPARE(inputs("scriptPath").size(), 2);
        inputs("scriptKey").last()->setText("@TEST");
        inputs("scriptPath").last()->setText(path->text());
        QVERIFY(click("Save"));
        QVERIFY(name->isVisible());
        QVERIFY(mappings().isEmpty());
        QVERIFY(click("Cancel"));
        panel.preferences();
        QVERIFY(click("scriptsTab"));
        QCOMPARE(inputs("scriptKey").size(), 1);
        QCOMPARE(inputs("scriptPath").size(), 1);
        inputs("scriptKey").first()->setText("@test");
        inputs("scriptPath").first()->setText(script.fileName());
        QVERIFY(click("Save"));
        QCOMPARE(mappings().value("@test").toString(), script.fileName());

        QTest::keyClicks(field, "@te");
        QCOMPARE(list->currentIndex().data().toString(), "@test");
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(field->text(), "@test");
        QVERIFY(panel.isVisible());
        QVERIFY(!QFileInfo::exists(marker));
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(!panel.isVisible());
        QTRY_COMPARE(QFileInfo(marker).size(), 1);

        panel.summon();
        QTest::keyClick(field, Qt::Key_5, Qt::ControlModifier);
        field->setText("@test");
        QCOMPARE(list->model()->rowCount(), 1);
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(field->text(), "@test");
        QVERIFY(panel.isVisible());
        QCOMPARE(QFileInfo(marker).size(), 1);

        panel.preferences();
        auto *record = panel.findChild<QCheckBox *>("history");
        record->setChecked(false);
        QVERIFY(click("Save"));
        field->setText("@TEST");
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_COMPARE(QFileInfo(marker).size(), 2);
        panel.summon();
        field->setText("@test");
        auto *preview = panel.findChild<Preview *>();
        for (int i = 0; i < 3; ++i) {
            QTest::keyClick(field, Qt::Key_Space, Qt::ControlModifier);
            QTest::keyClick(field, Qt::Key_Escape);
        }
        QTest::keyClick(field, Qt::Key_Space, Qt::ControlModifier);
        QVERIFY(preview->isVisible());
        QTRY_VERIFY(preview->findChild<QPlainTextEdit *>()->toPlainText().contains("printf x"));
        QTRY_VERIFY(preview->findChildren<QProcess *>().isEmpty());
        QTest::keyClick(field, Qt::Key_Escape);
        QTest::keyClick(field, Qt::Key_Tab);
        field->setText("Edit shortcut");
        QCOMPARE(list->currentIndex().data().toString(), "Edit shortcut");
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(inputs("scriptPath").size(), 1);
        QCOMPARE(inputs("scriptPath").first()->text(), script.fileName());
        QVERIFY(click("Cancel"));
        QTest::keyClick(field, Qt::Key_Escape);
        QCOMPARE(QFileInfo(marker).size(), 2);
        QTest::keyClick(field, Qt::Key_5, Qt::ControlModifier);
        field->setText("@test");
        QCOMPARE(list->model()->rowCount(), 1);
        panel.findChild<QToolButton *>("clearHistory")->click();
        panel.preferences();
        record->setChecked(true);
        QVERIFY(click("scriptsTab"));
        QVERIFY(click("removeScript"));
        QVERIFY(click("Save"));
        QVERIFY(mappings().isEmpty());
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
    if (!TestDesktop::isolate(home) || !TestDesktop::installApps(home))
        return 1;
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
