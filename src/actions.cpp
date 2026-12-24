#include "actions.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QMimeData>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrlQuery>

#include <KApplicationTrader>
#include <KService>
#include <QMimeDatabase>

namespace
{
struct Action {
    QString command, title, hint, icon;
    bool argument = false;
};
const QList<Action> commands{
    {"note", "Create note", "Save a new note in Documents/Ray", "document-new", true},
    {"email", "Compose email", "Enter a recipient and optional subject", "mail-message-new", true},
    {"message", "Compose message", "Enter a phone number and optional message", "mail-message", true},
    {"call", "Call a number", "Open your calling app", "call-start", true},
    {"upper", "Uppercase", "Convert text or the clipboard to uppercase", "format-text-uppercase", true},
    {"lower", "Lowercase", "Convert text or the clipboard to lowercase", "format-text-lowercase", true},
    {"titlecase", "Title case", "Capitalise words in text or the clipboard", "format-text-capitalize", true},
    {"trim", "Trim whitespace", "Clean up spacing in text or the clipboard", "edit-clear", true},
    {"random", "Random number", "Two whole numbers, e.g. random 1 100", "roll", true},
    {"nowplaying", "Now playing", "Show the current track from a media player", "audio-x-generic"},
    {"playpause", "Play or pause", "Control the current media player", "media-playback-start"},
    {"next", "Next track", "Skip to the next track", "media-skip-forward"},
    {"previous", "Previous track", "Go to the previous track", "media-skip-backward"},
    {"clipboard", "Search clipboard", "Browse Klipper history", "edit-paste"},
    {"places", "Dolphin Places", "Browse local folders and bookmarks", "folder-favorites"},
    {"sessions", "Kate sessions", "Reopen a saved editing session", "kate"},
    {"profiles", "Konsole profiles", "Start a terminal with a saved profile", "utilities-terminal"},
    {"overview", "Show Overview", "KWin  ·  See windows and virtual desktops", "preferences-system-windows"},
    {"dropdown", "Toggle Yakuake", "Show or hide the drop-down terminal", "yakuake"},
    {"screenshot", "Copy region to clipboard", "Spectacle  ·  Select a screenshot area", "spectacle"},
    {"settings", "Ray settings", "Appearance, search and privacy", "configure"},
    {"flat", "Use flat appearance", "Solid background without blur", "fill-color"},
    {"glass", "Use glass appearance", "Translucent background with KWin blur", "preferences-desktop-effects"},
};
} // namespace

QList<Result> Actions::match(const QString &text, const QString &aliasId)
{
    const QString prefix = text.section(' ', 0, 0).toLower();
    const QString arg = text.section(' ', 1).trimmed();
    QList<Result> results;
    for (const Action &cmd : commands) {
        const QString id = "builtin:" + cmd.command;
        const bool alias = id == aliasId;
        const bool typed = cmd.argument && (prefix == cmd.command || alias);
        const bool exact =
            cmd.title.compare(text, Qt::CaseInsensitive) == 0 || cmd.command.compare(text, Qt::CaseInsensitive) == 0;
        if (!typed && !alias && !cmd.title.contains(text, Qt::CaseInsensitive) &&
            !cmd.command.contains(text, Qt::CaseInsensitive))
            continue;
        Result row{id, cmd.title, cmd.hint, cmd.icon, "Actions", {}, alias ? 110. : exact ? 95. : 72.};
        row.directMatch = exact || typed;
        if (typed && !arg.isEmpty()) {
            row.payload = arg;
            row.score = alias ? 110 : 101;
            if (cmd.command == "random") {
                static const QRegularExpression range(R"(^(-?\d{1,9})\s+(?:to\s+)?(-?\d{1,9})$)");
                const auto m = range.match(arg);
                if (m.hasMatch()) {
                    const int a = m.captured(1).toInt(), b = m.captured(2).toInt();
                    row.title = QString::number(QRandomGenerator::global()->bounded(qMin(a, b), qMax(a, b) + 1));
                    row.subtitle =
                        "Random number between " + QString::number(qMin(a, b)) + " and " + QString::number(qMax(a, b));
                    row.category = "Answers";
                    row.payload = row.title;
                } else {
                    row.payload.clear();
                    row.subtitle = "Use two integers between −999999999 and 999999999";
                }
            } else if (cmd.command == "upper" || cmd.command == "lower" || cmd.command == "titlecase" ||
                       cmd.command == "trim") {
                if (cmd.command == "upper")
                    row.payload = arg.toUpper();
                else if (cmd.command == "lower")
                    row.payload = arg.toLower();
                else if (cmd.command == "trim")
                    row.payload = arg.simplified();
                else {
                    row.payload = arg.toLower();
                    for (qsizetype i = 0; i < arg.size(); ++i)
                        if (i == 0 || arg[i - 1].isSpace())
                            row.payload[i] = arg[i].toUpper();
                }
                row.category = "Answers";
                row.title = row.payload;
                row.subtitle = cmd.title + "  ·  Copy text";
            } else {
                row.subtitle = arg;
            }
        }
        results.append(row);
    }
    return results;
}

QList<Result> Actions::context(const Result &item)
{
    QList<Result> rows;
    auto add = [&](QString command, QString title, QString icon, QString hint = {}) {
        rows.append({"context:" + command, title, hint.isEmpty() ? item.title : hint, icon, "Actions", {}, 95});
    };
    add("open", verb(item), item.icon);
    if (item.category == "Files") {
        const QFileInfo file(item.payload);
        const auto mime = QMimeDatabase().mimeTypeForFile(item.payload, QMimeDatabase::MatchExtension);
        const bool text =
            mime.inherits("text/plain") || mime.inherits("application/json") || mime.inherits("application/xml");
        const bool image = mime.name().startsWith("image/");
        add("reveal", "Show in Dolphin", "folder-open", "Ctrl+R");
        if (!file.isDir() && text)
            add("with:org.kde.kate.desktop", "Edit in Kate", "kate");
        if (file.isDir() || image)
            add("with:org.kde.gwenview.desktop", file.isDir() ? "Browse in Gwenview" : "View in Gwenview", "gwenview");
        add("konsole", "Open in Konsole", "utilities-terminal", file.isDir() ? item.title : file.absolutePath());
        if (file.isDir())
            add("with:org.kde.filelight.desktop", "Analyze with Filelight", "filelight", "Show disk usage");
        add("preview", "Preview", "view-preview", "Ctrl+Space");
        add("path", "Copy path", "edit-copy", "Ctrl+Shift+C");
        add("copy", "Copy file", "edit-copy", "Ctrl+C");
        add("note", "Add file to a new note", "document-new");
        if (file.isDir()) {
            add("folder", "Search in this folder", "folder-saved-search");
        } else {
            static const QStringList imageTypes{"image/jpeg", "image/png", "image/webp", "image/bmp"};
            if (imageTypes.contains(mime.name()))
                add("cutout", "Remove solid background", "image-x-generic", "Save a new PNG beside the original");
            const auto apps = KApplicationTrader::queryByMimeType(mime.name());
            for (const auto &app : apps.mid(0, 8)) {
                if (!app->noDisplay() && app->storageId() != "io.github.hirusha_adi.ray.desktop" &&
                    !(text && app->storageId() == "org.kde.kate.desktop") &&
                    !(image && app->storageId() == "org.kde.gwenview.desktop"))
                    add("with:" + app->storageId(), "Open with " + app->name(), app->icon());
            }
        }
    } else if (item.id.startsWith("script:")) {
        add("script-settings", "Edit shortcut", "configure");
        add("copy", "Copy shortcut", "edit-copy");
    } else {
        add("copy", item.category == "Web" ? "Copy URL" : "Copy as text", "edit-copy");
        if (item.category == "Web" || item.category == "Clipboard" || item.category == "Answers")
            add("note", "Save as a new note", "document-new");
        if (item.id.startsWith("app:") || item.id.startsWith("action:") || item.id.startsWith("builtin:"))
            add("alias", "Assign quick key", "input-keyboard", "Ctrl+K");
    }
    return rows;
}

QString Actions::verb(const Result &result)
{
    if (result.id.startsWith("complete:"))
        return "Complete";
    if (result.category == "Scripts")
        return "Run";
    if (result.category == "Answers" || result.category == "Clipboard")
        return "Copy";
    if (result.category == "Applications")
        return "Launch";
    if (result.category == "Web")
        return "Open in browser";
    if (result.category == "Actions")
        return "Run";
    return "Open";
}

QString Actions::copyText(const Result &result)
{
    if (result.category == "Answers" || result.category == "Files" || result.category == "Web" ||
        result.category == "Clipboard")
        return result.payload;
    return result.title;
}

void Actions::copy(const Result &item, bool fileAsUrl)
{
    if (fileAsUrl && item.category == "Files") {
        auto *data = new QMimeData;
        data->setUrls({QUrl::fromLocalFile(item.payload)});
        QGuiApplication::clipboard()->setMimeData(data);
    } else {
        QGuiApplication::clipboard()->setText(copyText(item));
    }
}

QUrl Actions::directUrl(const QString &text)
{
    static const QRegularExpression domain(R"(^(?:[\w-]+\.)+[a-zA-Z]{2,63}(?::\d+)?(?:[/?#]\S*)?$)");
    if (text.contains(' '))
        return {};
    QUrl url(domain.match(text).hasMatch() ? "https://" + text : text, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() ||
        (url.scheme() != "https" && url.scheme() != "http"))
        return {};
    return url;
}

QString Actions::makeNote(const QString &text, QString *error)
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty() || !QDir().mkpath(docs + "/Ray")) {
        *error = "Could not create the Ray notes directory";
        return {};
    }
    QFile f(docs + "/Ray/" + QDateTime::currentDateTime().toString("yyyy-MM-dd hh-mm-ss-zzz") + ".md");
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        *error = f.errorString();
        return {};
    }
    const auto data = text.toUtf8() + '\n';
    if (f.write(data) != data.size() || !f.flush()) {
        *error = f.errorString();
        f.remove();
        return {};
    }
    return f.fileName();
}

void Actions::media(const QString &command, QObject *receiver, std::function<void(QString)> feedback)
{
    const auto bus = QDBusConnection::sessionBus();
    auto list = bus.asyncCall(QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                             "org.freedesktop.DBus", "ListNames"),
                              1000);
    auto *players = new QDBusPendingCallWatcher(list, receiver);
    QObject::connect(players, &QDBusPendingCallWatcher::finished, receiver, [=] {
        players->deleteLater();
        const auto names = QDBusPendingReply<QStringList>(*players).value().filter(
            QRegularExpression("^org\\.mpris\\.MediaPlayer2\\."));
        if (names.isEmpty())
            return feedback("No media player found");
        struct State {
            int pending;
            QString first, playing, firstTitle, playingTitle;
        };
        auto state = std::make_shared<State>();
        state->pending = names.size();
        for (const QString &name : names) {
            const QString path = "/org/mpris/MediaPlayer2", iface = "org.mpris.MediaPlayer2.Player";
            auto get = QDBusMessage::createMethodCall(name, path, "org.freedesktop.DBus.Properties", "GetAll");
            get << iface;
            auto *info = new QDBusPendingCallWatcher(bus.asyncCall(get, 700), receiver);
            QObject::connect(info, &QDBusPendingCallWatcher::finished, receiver, [=] {
                info->deleteLater();
                const auto properties = QDBusPendingReply<QVariantMap>(*info).value();
                const auto metadata = qdbus_cast<QVariantMap>(properties.value("Metadata"));
                const QString track = metadata.value("xesam:title").toString();
                const QString artist = metadata.value("xesam:artist").toStringList().join(", ");
                const QString title = artist.isEmpty() ? track : track + " — " + artist;
                if (properties.value("PlaybackStatus") == "Playing") {
                    state->playing = name;
                    state->playingTitle = title;
                } else if (state->first.isEmpty() && !properties.isEmpty()) {
                    state->first = name;
                    state->firstTitle = title;
                }
                if (--state->pending)
                    return;
                const QString chosen = state->playing.isEmpty() ? state->first : state->playing;
                if (chosen.isEmpty())
                    return feedback("No responsive media player");
                if (command == "nowplaying") {
                    const auto current = state->playing.isEmpty() ? state->firstTitle : state->playingTitle;
                    return feedback(current.isEmpty() ? "No track information" : current);
                }
                const auto method = command == "playpause" ? "PlayPause" : command == "next" ? "Next" : "Previous";
                bus.asyncCall(QDBusMessage::createMethodCall(chosen, path, iface, method), 1000);
            });
        }
    });
}
