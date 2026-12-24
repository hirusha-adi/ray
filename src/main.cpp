#include "fileclient.h"
#include "launcher.h"
#include "photoaction.h"
#include "preview.h"
#include <KGlobalAccel>
#include <KIconTheme>
#include <KLocalizedString>
#include <KStatusNotifierItem>
#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QMenu>
#include <QTextStream>
#include <QTimer>
#include <QWindow>

namespace
{
constexpr auto service = "io.github.hirusha_adi.ray";
constexpr auto path = "/Ray";
constexpr auto interface = "io.github.hirusha_adi.Ray";
} // namespace

class Control final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.hirusha_adi.Ray")
public:
    Launcher window;
    QAction shortcut;
    KStatusNotifierItem tray;

    Control() : tray("ray")
    {
        shortcut.setObjectName("toggle");
        shortcut.setText("Show or hide Ray");
        shortcut.setAutoRepeat(false);
        connect(&shortcut, &QAction::triggered, &window, &Launcher::toggle);
        KGlobalAccel::setGlobalShortcut(&shortcut, QKeySequence(Qt::META | Qt::Key_Space));

        tray.setTitle("Ray");
        tray.setStatus(KStatusNotifierItem::Active);
        tray.setCategory(KStatusNotifierItem::ApplicationStatus);
        tray.setIconByPixmap(QApplication::windowIcon());
        tray.setToolTip(QApplication::windowIcon(), "Ray", "Desktop search  ·  Meta+Space");
        tray.setStandardActionsEnabled(false);
        auto *menu = new QMenu;
        menu->addAction(QIcon::fromTheme("edit-find"), "Show Ray", &window, &Launcher::summon);
        auto *flat = menu->addAction("Flat appearance");
        flat->setCheckable(true);
        flat->setChecked(window.flat());
        connect(flat, &QAction::triggered, &window, &Launcher::setFlat);
        connect(&window, &Launcher::appearanceChanged, flat, &QAction::setChecked);
        menu->addAction(QIcon::fromTheme("configure"), "Settings…", &window, &Launcher::preferences);
        menu->addSeparator();
        menu->addAction(QIcon::fromTheme("application-exit"), "Quit Ray", qApp, &QCoreApplication::quit);
        tray.setContextMenu(menu);
        connect(&tray, &KStatusNotifierItem::activateRequested, &window, &Launcher::toggle);
        connect(&window, &Launcher::notification, this,
                [this](QString message) { tray.showMessage("Ray", message.toHtmlEscaped(), "system-search", 3500); });
        QTimer::singleShot(500, this, [this] {
            if (KGlobalAccel::self()->shortcut(&shortcut).isEmpty()) {
                window.notify("Ray has no global shortcut. Set one under System Settings → Shortcuts → Ray.");
            }
        });
    }
public Q_SLOTS:
    void Show() { window.summon(); }
    void Toggle() { window.toggle(); }
    void Hide() { window.hide(); }
    void Settings() { window.preferences(); }
    void Quit() { QTimer::singleShot(0, qApp, &QCoreApplication::quit); }
    QString Status()
    {
        return QString("Ray • %1 • %2 • %3 • %4 • %5")
            .arg(QGuiApplication::platformName(), window.isVisible() ? "visible" : "hidden",
                 window.isActiveWindow() ? "focused" : "inactive", window.flat() ? "flat" : "glass",
                 KGlobalAccel::self()->shortcut(&shortcut).value(0).toString());
    }
};

int main(int argc, char *argv[])
{
    if (argc == 2 && QByteArrayView(argv[1]) == "--file-worker") {
        QCoreApplication worker(argc, argv);
        return fileWorker();
    }
    if (argc == 3 && QByteArrayView(argv[1]) == "--remove-background") {
        QCoreApplication worker(argc, argv);
        QString error;
        const QString saved = removeBackground(QString::fromLocal8Bit(argv[2]), &error);
        QTextStream(stdout) << (saved.isEmpty() ? error : saved);
        return saved.isEmpty() ? 1 : 0;
    }
    if (argc == 3 && QByteArrayView(argv[1]) == "--render-preview") {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QGuiApplication app(argc, argv);
        return renderPreview(QString::fromLocal8Bit(argv[2]));
    }
    KIconTheme::initTheme();
    QApplication app(argc, argv);
    app.setApplicationName("ray");
    app.setOrganizationName("Ray");
    app.setDesktopFileName(service);
    app.setApplicationDisplayName("Ray");
    app.setApplicationVersion(RAY_VERSION);
    app.setWindowIcon(QIcon(":/resources/ray.svg"));
    app.setQuitOnLastWindowClosed(false);
    KLocalizedString::setApplicationDomain("ray");

    QCommandLineParser cli;
    cli.setApplicationDescription("Ray desktop search for Plasma Wayland");
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addOptions({{"background", "Start in the system tray without opening the launcher."},
                    {"show", "Show the launcher (default)."},
                    {"toggle", "Show or hide the launcher."},
                    {"settings", "Show settings."},
                    {"hide", "Dismiss the launcher."},
                    {"status", "Print the state of the running instance."},
                    {"quit", "Exit the running instance."}});
    cli.process(app);
    QString method = "Show";
    for (const QString &option : {"Background", "Show", "Toggle", "Settings", "Hide", "Status", "Quit"})
        if (cli.isSet(option.toLower()))
            method = option;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        QTextStream(stderr) << "Ray requires the KDE session bus.\n";
        return 1;
    }
    bool probe = method == "Quit" || method == "Status" || method == "Hide";
    if (probe || !bus.registerService(service)) {
        if (method == "Background")
            return 0;
        auto response = bus.call(QDBusMessage::createMethodCall(service, path, interface, method), QDBus::Block, 2500);
        if (response.type() == QDBusMessage::ErrorMessage) {
            QTextStream(stderr) << response.errorMessage() << Qt::endl;
            return 1;
        }
        if (method == "Status")
            QTextStream(stdout) << response.arguments().first().toString() << Qt::endl;
        return 0;
    }
    Control controller;
    if (!bus.registerObject(path, &controller, QDBusConnection::ExportAllSlots))
        return 1;
    if (method == "Settings")
        controller.Settings();
    else if (method != "Background")
        controller.Show();
    return app.exec();
}

#include "main.moc"
