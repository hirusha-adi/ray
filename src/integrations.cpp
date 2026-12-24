#include "integrations.h"
#include <QSettings>
#include <QStandardPaths>

namespace
{
bool installed(const QString &app)
{
    return !QStandardPaths::findExecutable(app).isEmpty();
}
} // namespace

const QList<Integrations::Entry> &Integrations::catalog()
{
    static const QList<Entry> entries{
        {"dolphin", "Dolphin", "org.kde.dolphin", "Places and file location", installed("dolphin")},
        {"kate", "Kate", "kate", "Edit text and reopen sessions", installed("kate")},
        {"konsole", "Konsole", "utilities-terminal", "Terminal here and profiles", installed("konsole")},
        {"yakuake", "Yakuake", "yakuake", "Toggle the drop-down terminal", installed("yakuake")},
        {"gwenview", "Gwenview", "gwenview", "Browse a folder of images", installed("gwenview")},
        {"filelight", "Filelight", "filelight", "Analyze folder disk usage", installed("filelight")},
        {"spectacle", "Spectacle", "spectacle", "Screenshot and recording actions", installed("spectacle")},
        {"kwin", "KWin", "kwin", "Windows, activities and Overview"},
        {"systemsettings", "System Settings", "systemsettings", "Find individual settings panels",
         installed("systemsettings")},
        {"clipboard", "Klipper", "klipper", "Search clipboard history"},
        {"browser", "Plasma Browser Integration", "internet-web-browser", "Tabs, bookmarks and history"},
        {"media", "Media players", "multimedia-player", "Now playing and playback controls"},
#ifdef RAY_HAVE_LIBICAL
        {"contacts", "Contacts and calendars", "office-calendar", "Local KDE contacts and events"},
#else
        {"contacts", "Contacts and calendars", "office-calendar", "Contact and calendar file searches"},
#endif
    };
    return entries;
}

QSet<QString> Integrations::disabled(const QSettings &settings)
{
    QSet<QString> keys;
    for (const auto &entry : catalog())
        if (!entry.installed || !settings.value(entry.key, true).toBool())
            keys.insert(entry.key);
    return keys;
}

QString Integrations::owner(const QString &id)
{
    if (id == "builtin:clipboard" || id == "builtin:klipper")
        return "clipboard";
    if (id == "builtin:nowplaying" || id == "builtin:playpause" || id == "builtin:next" || id == "builtin:previous")
        return "media";
    if (id == "context:reveal" || id == "builtin:places" || id.startsWith("place:"))
        return "dolphin";
    if (id == "context:konsole" || id == "builtin:profiles")
        return "konsole";
    if (id == "builtin:sessions")
        return "kate";
    if (id == "builtin:overview")
        return "kwin";
    if (id == "builtin:dropdown")
        return "yakuake";
    if (id == "builtin:screenshot")
        return "spectacle";
    if (id.startsWith("context:with:org.kde.") && id.endsWith(".desktop"))
        return id.section('.', -2, -2);
    return {};
}
