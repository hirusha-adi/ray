#pragma once

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

namespace TestDesktop
{
// Set this before constructing Qt or KDE providers. Keep the system MIME database,
// icons and the session's Wayland socket available for native launcher tests.
inline bool isolate(const QTemporaryDir &home)
{
    // KService needs a menu to discover even the test applications on build
    // hosts without plasma-workspace. Select our own menu on every platform.
    const QDir menus(home.filePath(".config/menus"));
    if (!home.isValid() || !menus.mkpath("."))
        return false;
    QFile menu(menus.filePath("ray-test-applications.menu"));
    const QByteArray data = "<Menu><Name>Applications</Name><DefaultAppDirs/><Include><All/></Include></Menu>";
    if (!menu.open(QIODevice::WriteOnly) || menu.write(data) != data.size())
        return false;
    return qputenv("XDG_MENU_PREFIX", "ray-test-") && qputenv("HOME", home.path().toUtf8()) &&
           qputenv("XDG_CONFIG_HOME", home.filePath(".config").toUtf8()) &&
           qputenv("XDG_DATA_HOME", home.filePath(".local/share").toUtf8()) &&
           qputenv("XDG_CACHE_HOME", home.filePath(".cache").toUtf8()) &&
           qputenv("XDG_STATE_HOME", home.filePath(".local/state").toUtf8()) &&
           qputenv("XDG_DATA_DIRS", "/usr/share") && qputenv("XDG_CONFIG_DIRS", "/etc/xdg");
}

inline bool installApps(const QTemporaryDir &home)
{
    const QDir apps(home.filePath(".local/share/applications"));
    const QDir bin(home.filePath(".local/bin"));
    if (!apps.mkpath(".") || !bin.mkpath("."))
        return false;

    // The integration catalog also checks for executables. Supply fallbacks on
    // minimal build hosts so the same action and D-Bus assertions always run.
    for (const auto *name :
         {"dolphin", "kate", "konsole", "spectacle", "yakuake", "gwenview", "filelight", "systemsettings"}) {
        if (!QFile::link("/usr/bin/true", bin.filePath(name)))
            return false;
    }
    if (!qputenv("PATH", "/usr/bin:/bin:" + bin.path().toUtf8()))
        return false;

    const auto entry = [&apps](const QString &id, const QByteArray &name, const QByteArray &extra = {}) {
        QFile file(apps.filePath(id + ".desktop"));
        const QByteArray data = "[Desktop Entry]\nType=Application\nExec=/usr/bin/true\nName=" + name + '\n' + extra;
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    return entry("org.kde.dolphin", "Dolphin", "Icon=org.kde.dolphin\n") &&
           entry("org.kde.konsole", "Konsole", "Icon=utilities-terminal\n") &&
           entry("org.kde.kate", "Kate", "Icon=kate\nMimeType=text/markdown;text/plain;\n") &&
           entry("systemsettings", "System Settings", "Icon=systemsettings\n") &&
           entry("org.kde.gwenview", "Gwenview", "Icon=gwenview\nMimeType=image/png;\n") &&
           entry("org.kde.spectacle", "Spectacle",
                 "Icon=spectacle\nActions=CaptureRegion;\n"
                 "[Desktop Action CaptureRegion]\nName=Capture Region\nExec=/usr/bin/true\n");
}
} // namespace TestDesktop
