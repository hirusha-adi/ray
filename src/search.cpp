#include "search.h"

#include "actions.h"
#include "answers.h"
#include "desktopsearch.h"
#include "fileclient.h"
#include "integrations.h"
#include "reminders.h"
#include "scripts.h"

#include <KFilePlacesModel>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace
{
QString usageKey(const QString &id)
{
    return QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex();
}

bool canLearn(const Result &row)
{
    return row.category == "Applications" || row.category == "Files" || row.id.startsWith("action:") ||
           row.id.startsWith("settings:") || row.id.startsWith("builtin:");
}
} // namespace

Search::Search(QObject *parent)
    : QObject(parent), desktop(new DesktopSearch(this)), files(new FileClient(this)), answers(new Answers(this)),
      reminders(new Reminders(this))
{
    // Show broad web fallbacks only after the local providers get a chance.
    // Pressing Return immediately after typing a sum must never launch a browser.
    fallbackTimer.setSingleShot(true);
    connect(&fallbackTimer, &QTimer::timeout, this, [this] {
        showFallback = true;
        publish();
    });
    connect(desktop, &DesktopSearch::error, this, &Search::error);
    connect(files, &FileClient::error, this, &Search::error);
    connect(reminders, &Reminders::notify, this, &Search::notification);
    connect(reminders, &Reminders::changed, this, &Search::remindersChanged, Qt::QueuedConnection);
    auto update = [this](QList<Result> &target) {
        return [this, &target](quint64 id, const QList<Result> &snapshot) {
            if (id != serial)
                return;
            target = snapshot;
            if (!batching)
                publish();
        };
    };
    connect(desktop, &DesktopSearch::ready, this, update(applications));
    connect(files, &FileClient::ready, this, update(documents));
    connect(answers, &Answers::ready, this, update(calculated));
    reload();
}

void Search::reload()
{
    disabled = Integrations::disabled(options);
    if (!option("files") || !integrated("dolphin")) {
        delete places;
        places = nullptr;
    }
    desktop->setDisabledIntegrations(disabled);
    const QStringList excluded = options.value("exclude").toStringList();
    desktop->setExclusions(option("files") ? excluded : QStringList{"/"});
    files->setExclusions(excluded);
    aliases = options.value("aliases").toMap();
    usage = options.value("usage").toMap();
    if (!option("learn"))
        forget();
}

void Search::forget()
{
    usage.clear();
    options.remove("usage");
}

void Search::remember(const Result &row)
{
    if (!option("learn") || mode == Clipboard || !canLearn(row))
        return;
    const auto key = usageKey(row.id);
    if (usage.size() >= 512 && !usage.contains(key)) {
        auto lowest = usage.begin();
        for (auto i = usage.begin(); i != usage.end(); ++i)
            if (i.value().toInt() < lowest.value().toInt())
                lowest = i;
        usage.erase(lowest);
    }
    usage.insert(key, qMin(1000, usage.value(key).toInt() + 1));
    options.setValue("usage", usage);
}

bool Search::clearHistory()
{
    if (history.clear())
        return true;
    Q_EMIT error(history.error());
    return false;
}

void Search::moreHistory()
{
    historyLimit += 250;
    local = history.items(filter, historyLimit);
    publish();
}

void Search::record(const Result &item, QString verb)
{
    if (mode == Activity || !option("history") || item.id.isEmpty() || item.category == "History")
        return;
    QString query = text.isEmpty() ? item.title : text;
    QString title = item.title;
    int restoreMode = mode;
    if (verb.isEmpty()) {
        if (item.category == "Applications")
            verb = "Launched";
        else if (item.category == "Actions" || item.category == "Scripts")
            verb = "Ran";
        else if (item.category == "Clipboard" || item.category == "Answers")
            verb = "Copied";
        else
            verb = "Opened";
    }
    // Record the action, never the contents of a clip, draft or reminder.
    if (mode == Clipboard || item.category == "Clipboard") {
        title = "Clipboard item";
        query.clear();
        restoreMode = Clipboard;
    } else if (item.category == "Scripts") {
        query = item.title;
    } else if (item.id.startsWith("builtin:")) {
        query = item.id.mid(8);
        const auto command = Actions::match(query);
        if (!command.isEmpty())
            title = command.first().title;
        if (query == "klipper")
            query.clear();
    } else if (item.id.startsWith("reminder:")) {
        title = item.id == "reminder:add"                ? "Set reminder or timer"
                : item.id.startsWith("reminder:cancel:") ? "Cancelled reminder or timer"
                                                         : "Viewed reminder";
        query = "/reminders";
        restoreMode = All;
    } else if (item.id.startsWith("history:")) {
        title = "Browser history result";
        query.clear();
        restoreMode = All;
    }
    if (!history.append(title, verb, query, item.icon, restoreMode))
        Q_EMIT error(history.error());
}

QString Search::aliasFor(const QString &id) const
{
    return aliases.key(id);
}

bool Search::setAlias(const QString &id, const QString &key)
{
    static const QRegularExpression valid("^[a-z0-9]{1,12}$");
    if (!key.isEmpty() &&
        (!valid.match(key).hasMatch() || (aliases.contains(key) && aliases.value(key).toString() != id)))
        return false;
    aliases.remove(aliasFor(id));
    if (!key.isEmpty())
        aliases[key] = id;
    options.setValue("aliases", aliases);
    return true;
}

bool Search::searchingFiles() const
{
    return files->isSearching();
}

void Search::cancel(bool dismiss)
{
    ++serial;
    files->cancel();
    fallbackTimer.stop();
    showFallback = false;
    if (dismiss)
        desktop->dismiss();
    local.clear();
    applications.clear();
    documents.clear();
    calculated.clear();
    text.clear();
    filter.clear();
    alias.clear();
    pattern.reset();
}

void Search::query(QString input, Mode selected, const QString &desktopId)
{
    cancel();
    batching = true;
    mode = selected;
    text = input.trimmed();
    if (mode == All) {
        static const QRegularExpression scope(
            R"(^(?:/|kind:)(apps?|applications?|files?|actions?|clipboard|settings|history|browserhistory|bookmarks?|windows?|tabs?|contacts?|events?|kate|sessions?|konsole|profiles?|dolphin|places?)(?:\s+|$))",
            QRegularExpression::CaseInsensitiveOption);
        auto m = scope.match(text);
        if (m.hasMatch()) {
            const auto kind = m.captured(1).toLower();
            if (kind.startsWith("app"))
                mode = Apps;
            else if (kind.startsWith("file"))
                mode = Files;
            else if (kind.startsWith("action"))
                mode = Commands;
            else if (kind == "clipboard")
                mode = Clipboard;
            else if (kind == "history")
                mode = Activity;
            else if (kind == "browserhistory")
                filter = "history:";
            else if (kind == "kate" || kind.startsWith("session"))
                filter = "session:";
            else if (kind == "konsole" || kind.startsWith("profile"))
                filter = "profile:";
            else if (kind == "dolphin" || kind.startsWith("place"))
                filter = "place:";
            else
                filter = (kind.endsWith('s') && kind != "settings" ? kind.chopped(1) : kind) + ":";
            input = text.mid(m.capturedLength());
        }
    }
    input = input.trimmed();
    if (filter == "place:") {
        if (option("files") && integrated("dolphin"))
            searchPlaces(input);
        batching = false;
        publish();
        return;
    }
    static const QRegularExpression fileFilter(
        R"(^(?:[~/]|(?:kind|type|ext|extension|date|created|modified|tag|tags|from|to|name|filename|folder|in|author|by|artist|title|contains|keyword|content|album|genre):))",
        QRegularExpression::CaseInsensitiveOption);
    if (mode == Activity) {
        filter = input;
        historyLimit = 250;
        local = history.items(filter, historyLimit);
        batching = false;
        publish();
        if (!history.error().isEmpty())
            Q_EMIT error(history.error());
        return;
    }
    if (filter.isEmpty() && (mode == All || mode == Commands)) {
        if (input.startsWith('@')) {
            // Reserve the whole query. Never send shortcut text to a web
            // search, the desktop runners or a file search.
            const auto mappings = options.value("scripts").toMap();
            const auto key = Scripts::key(input);
            for (auto it = mappings.cbegin(); it != mappings.cend(); ++it) {
                if (Scripts::key(it.key()) != it.key() || !it.key().startsWith(input, Qt::CaseInsensitive))
                    continue;
                const bool exact = it.key() == key;
                const auto path = it.value().toString();
                local.append({(exact ? "script:" : "complete:") + it.key(), it.key(),
                              (exact ? "Run with Bash  ·  " : "Complete shortcut  ·  ") + path, "utilities-terminal",
                              "Scripts", path, exact ? 110. : 80.});
            }
            if (input == "@" || (!key.isEmpty() && !mappings.contains(key)))
                local.append({"configure-script", key.isEmpty() ? "Manage script shortcuts" : "Set up " + key,
                              "Choose a Bash script in Ray settings", "configure", "Actions", key, 10});
            batching = false;
            publish();
            return;
        }
        static const QRegularExpression scope(R"(^(?:/|kind:)(?:reminders?|timers?)(?:\s|$))",
                                              QRegularExpression::CaseInsensitiveOption);
        local = reminders->match(input);
        if (scope.match(input).hasMatch() || std::any_of(local.cbegin(), local.cend(), [](const Result &row) {
                return row.id.startsWith("reminder:") && !row.id.startsWith("reminder:item:");
            })) {
            batching = false;
            publish();
            return;
        }
    }
    if (mode == All && filter.isEmpty() && fileFilter.match(input).hasMatch())
        mode = Files;
    if (mode == Clipboard) {
        if (option("clipboard"))
            clipboard();
    } else {
        bool answerOnly = false;
        if (mode == All || mode == Commands || mode == Apps) {
            if (filter.isEmpty())
                alias = aliases.value(input.section(' ', 0, 0).toLower()).toString();
            if (mode != Apps && filter.isEmpty())
                local.append(Actions::match(input, alias));
            if (std::any_of(local.cbegin(), local.cend(), [](const Result &r) { return !r.payload.isEmpty(); })) {
                batching = false;
                publish();
                return;
            }
            // Keep operators in calculations, URL query strings and explicit
            // answer commands. In a specific tab, always honour its filter.
            if (Glob::hasPattern(input)) {
                answerOnly = mode == All && filter.isEmpty() &&
                             (Answers::isExplicitQuery(input) || !Actions::directUrl(input).isEmpty());
                if (!answerOnly) {
                    pattern.emplace(input);
                    if (mode != Apps && filter.isEmpty())
                        local.append(Actions::match({}));
                } else
                    local.clear();
            }
            if (!answerOnly) {
                const QString scope = mode == Apps ? "app:" : mode == Commands ? "action:" : filter;
                const bool browse = pattern || (!alias.isEmpty() && !alias.startsWith("builtin:"));
                desktop->search(browse ? QString() : input, serial, scope);
            }
        }
        const bool personal = integrated("contacts") && (filter == "contact:" || filter == "event:");
        if (!answerOnly && (mode == Files || (mode == All && (filter.isEmpty() || personal))) && option("files") &&
            (!input.isEmpty() || mode == Files || !filter.isEmpty())) {
            files->search(filter.isEmpty() ? input : text, serial, desktopId);
        }
        if (!pattern && mode == All && filter.isEmpty() && !input.isEmpty()) {
            if (option("answers"))
                answers->search(input, serial);
            if (option("web")) {
                const QUrl direct = Actions::directUrl(input);
                if (!direct.isEmpty())
                    local.append({"web:url", "Open " + direct.host(), direct.toDisplayString(), "internet-web-browser",
                                  "Web", direct.toString(), 84, true});
                fallbackTimer.start(175);
            }
        }
    }
    batching = false;
    publish();
}

void Search::publish()
{
    QList<Result> rows;
    QSet<QString> ids;
    const bool suggest = text.isEmpty() && mode == All;
    auto add = [&](Result row) {
        if (row.category == "Web" && (!option("web") || (row.score <= 10 && !showFallback)))
            return;
        if (!integrated(Integrations::owner(row.id)) || (row.id == "builtin:places" && !option("files")))
            return;
        if (row.id.isEmpty() || ids.contains(row.id))
            return;
        // The file worker handles individual tokens, paths and metadata.
        if (pattern && row.category != "Files" && !pattern->matches(row.title) &&
            !(row.id.startsWith("builtin:") && pattern->matches(row.id.mid(8))))
            return;
        if (row.id == alias)
            row.score = 115;
        else if (suggest) {
            static const QStringList defaults{"org.kde.dolphin.desktop",   "org.kde.konsole.desktop",
                                              "org.kde.kate.desktop",      "systemsettings.desktop",
                                              "org.kde.spectacle.desktop", "firefox.desktop",
                                              "org.kde.kcalc.desktop"};
            int pos = defaults.indexOf(row.payload);
            row.score = pos >= 0 && row.category == "Applications" ? 10 - pos : 0;
        }
        if (!usage.isEmpty() && canLearn(row)) {
            const int count = usage.value(usageKey(row.id)).toInt();
            if (count > 0)
                row.score += (suggest ? 12 : 0) + qMin(7., 2.5 * std::log2(1. + count));
        }
        if (suggest && row.category != "Applications" && row.score == 0)
            return;
        ids.insert(row.id);
        rows.append(row);
    };
    for (const auto &row : std::as_const(local))
        add(row);
    for (const auto &row : std::as_const(applications)) {
        if (!filter.isEmpty() && !row.id.startsWith(filter))
            continue;
        if (mode == Apps && row.category != "Applications")
            continue;
        if (mode == Commands && row.category != "Actions")
            continue;
        if (!alias.isEmpty() && !alias.startsWith("builtin:") && row.id != alias)
            continue;
        add(row);
    }
    for (const auto &row : std::as_const(documents))
        add(row);
    for (const auto &row : std::as_const(calculated))
        add(row);
    std::stable_sort(rows.begin(), rows.end(), [](const Result &a, const Result &b) { return a.score > b.score; });
    if (showFallback && option("web")) {
        const auto key = Glob::fold(text).simplified();
        const bool exact = std::any_of(rows.cbegin(), rows.cend(), [&](const Result &row) {
            return row.directMatch || row.id == alias || Glob::fold(row.title).simplified() == key;
        });
        QUrl search("https://duckduckgo.com/");
        search.setQuery("q=" + QUrl::toPercentEncoding(text));
        rows.insert(exact ? rows.size() : 0, {"web:search", "Search the web", text, "internet-web-browser", "Web",
                                              search.toString(QUrl::FullyEncoded), 1});
    }
    if (suggest)
        rows = rows.mid(0, 5);
    Q_EMIT changed(rows);
}

void Search::searchPlaces(const QString &input)
{
    // Use the same Places model as Dolphin, only on explicit request. Never
    // mount a device, resolve network locations or list hidden bookmarks.
    if (!places) {
        places = new KFilePlacesModel(this);
        places->setSupportedSchemes({"file"});
    }
    QStringList excluded;
    for (const auto &root : options.value("exclude").toStringList()) {
        if (!QDir::isAbsolutePath(root))
            continue;
        excluded << QDir::cleanPath(root);
        const auto real = QFileInfo(root).canonicalFilePath();
        if (!real.isEmpty() && real != root)
            excluded << real;
    }
    const auto blocked = [&](const QString &path) {
        return std::any_of(excluded.cbegin(), excluded.cend(), [&](const QString &root) {
            return root == "/" || path == root || path.startsWith(root + '/');
        });
    };
    std::optional<Glob> glob;
    if (Glob::hasPattern(input))
        glob.emplace(input);
    for (int i = 0; i < places->rowCount(); ++i) {
        const auto index = places->index(i, 0);
        if (places->isDevice(index) || places->isHidden(index) || places->isGroupHidden(index))
            continue;
        const auto url = places->url(index);
        if (!url.isLocalFile() || !url.host().isEmpty())
            continue;
        const auto name = places->text(index);
        const auto path = QDir::cleanPath(url.toLocalFile());
        if (glob ? !glob->matches(name)
                 : !name.contains(input, Qt::CaseInsensitive) && !path.contains(input, Qt::CaseInsensitive))
            continue;
        const QFileInfo info(path);
        if (!info.isAbsolute() || blocked(path) || !info.isDir() || !info.isReadable())
            continue;
        const auto canonical = info.canonicalFilePath();
        if (canonical.isEmpty() || blocked(canonical))
            continue;
        local.append({"place:" + path, name, path, "folder-favorites", "Files", path, 90});
    }
}

void Search::clipboard()
{
    // Klipper owns history. Ray requests it only while the user is browsing it.
    const auto call = QDBusMessage::createMethodCall("org.kde.klipper", "/klipper", "org.kde.klipper.klipper",
                                                     "getClipboardHistoryMenu");
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 700), this);
    const quint64 id = serial;
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending, id] {
        pending->deleteLater();
        if (id != serial)
            return;
        const QDBusPendingReply<QStringList> reply = *pending;
        if (reply.isError()) {
            Q_EMIT error("Clipboard history is unavailable. Check that Klipper is running.");
            return;
        }
        int i = 0;
        const QString needle =
            text.startsWith("/clipboard", Qt::CaseInsensitive) || text.startsWith("kind:clipboard", Qt::CaseInsensitive)
                ? text.section(' ', 1).trimmed()
                : text;
        std::optional<Glob> clipPattern;
        if (Glob::hasPattern(needle))
            clipPattern.emplace(needle);
        for (const QString &value : reply.value()) {
            const QString key = QString::number(i++);
            if (value.isEmpty() ||
                (clipPattern ? !clipPattern->matches(value) : !value.contains(needle, Qt::CaseInsensitive)))
                continue;
            local.append({"clip:" + key, value.left(300).simplified(), "Clipboard item " + QString::number(i),
                          "edit-paste", "Clipboard", value, 90});
            if (local.size() >= 200)
                break;
        }
        local.append({"builtin:klipper",
                      "Open Klipper",
                      "Browse the full clipboard, including images",
                      "edit-paste",
                      "Actions",
                      {},
                      1});
        publish();
    });
}

QList<Result> Search::context(const Result &item) const
{
    auto actions = Actions::context(item);
    actions.removeIf([this](const Result &action) { return !integrated(Integrations::owner(action.id)); });
    if (item.category == "Applications") {
        QString browse;
        if (item.payload == "org.kde.dolphin.desktop" && option("files"))
            browse = "places";
        else if (item.payload == "org.kde.kate.desktop")
            browse = "sessions";
        else if (item.payload == "org.kde.konsole.desktop")
            browse = "profiles";
        if (!browse.isEmpty() && integrated(Integrations::owner("builtin:" + browse))) {
            for (const auto &row : Actions::match(browse))
                if (row.id == "builtin:" + browse)
                    actions.insert(1, row);
        }
        actions.append(desktop->actionsFor(item.payload));
        if (option("files"))
            actions.insert(1, {"context:scope",
                               "Find files for " + item.title,
                               "Search by app",
                               "folder-saved-search",
                               "Actions",
                               {},
                               95});
    }
    return actions;
}

bool Search::activateReminder(const Result &row)
{
    return reminders->activate(row);
}

bool Search::activateScript(const Result &row)
{
    const auto key = Scripts::key(row.title);
    if (key.isEmpty() || row.id != "script:" + key || local.isEmpty() || local.first().id != row.id ||
        local.first().payload != row.payload || options.value("scripts").toMap().value(key).toString() != row.payload) {
        Q_EMIT error("Shortcut changed. Search again.");
        return false;
    }
    const auto report = [this, key](const QString &message) { Q_EMIT error(key + "  ·  " + message); };
    const auto failure = Scripts::run(row.payload, this, report);
    if (!failure.isEmpty()) {
        report(failure);
        return false;
    }
    record(row);
    return true;
}

void Search::activateDesktop(const Result &row)
{
    desktop->activate(row);
}
