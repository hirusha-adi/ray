#include "desktopsearch.h"

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KIO/ApplicationLauncherJob>
#include <KIO/OpenUrlJob>
#include <KRunner/QueryMatch>
#include <KRunner/RunnerManager>
#include <KSharedConfig>
#include <KSycoca>

#include <QTimer>

#include <algorithm>

#ifdef RAY_HAVE_LIBICAL
#include <QDateTime>
#include <QDir>
#include <QDirListing>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <libical/ical.h>
#ifdef RAY_USE_KCONTACTS
#include <KContacts/Addressee>
#include <KContacts/VCardConverter>
#else
#include <libical/vcard.h>
#endif
#endif

namespace
{
QString folded(const QString &text)
{
    QString key = text.toCaseFolded().normalized(QString::NormalizationForm_D);
    key.removeIf([](QChar c) { return c.unicode() >= 0x0300 && c.unicode() <= 0x036f; });
    return key.simplified();
}

QString initials(const QString &name)
{
    QString letters;
    bool boundary = true;
    for (QChar c : name) {
        if (boundary && c.isLetterOrNumber())
            letters += c;
        boundary = !c.isLetterOrNumber();
    }
    return letters;
}

struct Entry {
    Result result;
    QString name;
    QString acronym;
    QString description;
    QString keywords;

    Entry(Result row, const QString &extra = {})
        : result(std::move(row)), name(folded(result.title)), acronym(initials(name)),
          description(folded(result.subtitle)), keywords(folded(extra))
    {
    }
};

// Count a single omission, substitution or adjacent transposition as one typo.
bool nearMatch(QStringView needle, QStringView name)
{
    if (needle.size() < 4 || std::abs(needle.size() - name.size()) > 1)
        return false;
    if (needle.size() > name.size())
        std::swap(needle, name);
    qsizetype i = 0;
    while (i < needle.size() && needle[i] == name[i])
        ++i;
    if (needle.size() != name.size())
        return needle.sliced(i) == name.sliced(i + 1);
    if (i == needle.size() || needle.sliced(i + 1) == name.sliced(i + 1))
        return true;
    return i + 1 < needle.size() && needle[i] == name[i + 1] && needle[i + 1] == name[i] &&
           needle.sliced(i + 2) == name.sliced(i + 2);
}

double score(const Entry &item, const QString &key, const QStringList &words)
{
    const bool action = item.result.category == "Actions";
    if (key.isEmpty())
        return action ? 10 : 20;
    if (item.name == key)
        return action ? 95 : 99;
    if (item.name.startsWith(key))
        return (action ? 89 : 94) - std::min<qsizetype>(20, item.name.size() - key.size()) * 0.2;
    if (key.size() < 2)
        return 0;
    // The common label on every control panel isn't a search keyword.
    if (item.description == key && !item.result.id.startsWith("settings:"))
        return action ? 52 : 90;
    if (item.acronym == key)
        return 89;
    const auto pos = item.name.indexOf(key);
    if (pos >= 0)
        return item.name[pos - 1].isLetterOrNumber() ? 80 : 87;
    if (item.description.startsWith(key))
        return action ? 0 : 83;
    if (key.size() >= 3) {
        if (item.keywords.contains(key))
            return 75;
        if (!action && item.description.contains(key))
            return 72;
    }
    if (nearMatch(key, item.name))
        return 78;
    if (words.size() > 1) {
        bool titleMatch = false;
        for (const QString &word : words) {
            if (item.name.contains(word))
                titleMatch = true;
            else if (!item.description.contains(word) && !item.keywords.contains(word))
                return 0;
        }
        if (titleMatch)
            return action ? 86 : 82;
    } else if (key.size() >= 3) {
        if (item.name.size() <= 5 * key.size() && KApplicationTrader::isSubsequence(key, item.name))
            return (key.front() == item.name.front() ? 68 : 61) - 0.3 * (item.name.size() - key.size());
    }
    return 0;
}

bool settingsModule(const KService::Ptr &service)
{
    return service->storageId().startsWith("kcm_") && service->aliasFor() == "systemsettings";
}

bool visible(const KService::Ptr &service)
{
    return service && service->isApplication() && service->isValid() &&
           (!service->noDisplay() || settingsModule(service)) && service->showInCurrentDesktop() &&
           service->showOnCurrentPlatform() && !service->name().isEmpty() && !service->storageId().isEmpty() &&
           service->storageId() != "io.github.hirusha_adi.ray.desktop";
}

bool usable(const KServiceAction &action)
{
    // Expose constructive desktop actions, never power/session/termination commands.
    static const QStringList prefixes = {"new",      "open",    "compose",      "configure", "capture",
                                         "record",   "kcm-",    "launcher",     "manager",   "updates",
                                         "overview", "history", "applications", "processes"};
    if (action.noDisplay() || action.isSeparator() || action.text().isEmpty() || action.exec().isEmpty())
        return false;
    const QString id = action.name().toLower();
    return id.endsWith("screenshot") || std::any_of(prefixes.cbegin(), prefixes.cend(),
                                                    [&](const QString &prefix) { return id.startsWith(prefix); });
}

const QMap<QString, QString> providers = {
    {"krunner_systemsettings", "settings:"},  {"windows", "window:"},
    {"krunner_bookmarksrunner", "bookmark:"}, {"browsertabs", "tab:"},
    {"browserhistory", "history:"},           {"org.kde.activities2", "activity:"},
    {"krunner_katesessions", "session:"},     {"krunner_konsoleprofiles", "profile:"},
};

const QMap<QString, QString> scopeIntegrations = {
    {"bookmark:", "browser"}, {"tab:", "browser"},     {"history:", "browser"},
    {"window:", "kwin"},      {"activity:", "kwin"},   {"settings:", "systemsettings"},
    {"session:", "kate"},     {"profile:", "konsole"},
};

QStringList allowedRunners(const QSet<QString> &disabled)
{
    QStringList ids;
    for (auto it = providers.cbegin(); it != providers.cend(); ++it)
        if (it.value() != "history:" && !disabled.contains(scopeIntegrations.value(it.value())))
            ids << it.key();
    return ids;
}

#ifdef RAY_HAVE_LIBICAL
// KDE's local file resources only. Never crawl the home directory or ask Akonadi
// to bring remote accounts online. Keep a bounded in-memory index off the UI thread.
constexpr int maxEntries = 6000;

void contacts(const QByteArray &bytes, const QString &path, QList<Entry> &index)
{
    const auto add = [&](qsizetype n, const QString &name, const QStringList &details) {
        if (!name.isEmpty())
            index.emplaceBack(Result{"contact:" + path + '#' + QString::number(n), name, details.join(" · "),
                                     "user-identity", "Other", path});
    };
#ifdef RAY_USE_KCONTACTS
    const auto cards = KContacts::VCardConverter().parseVCards(bytes);
    for (qsizetype n = 0; n < cards.size() && index.size() < maxEntries; ++n) {
        const auto &card = cards.at(n);
        QStringList details;
        const auto email = card.preferredEmail();
        if (!email.isEmpty())
            details << email;
        const auto phones = card.phoneNumbers();
        if (!phones.isEmpty() && !phones.first().number().isEmpty())
            details << phones.first().number();
        add(n, card.formattedName(), details);
    }
#else
    auto root = vcardcomponent_new_from_string(bytes.constData());
    if (!root)
        return;
    const bool single = vcardcomponent_isa(root) == VCARD_VCARD_COMPONENT;
    auto card = single ? root : vcardcomponent_get_first_component(root, VCARD_VCARD_COMPONENT);
    for (int n = 0; card && index.size() < maxEntries; ++n) {
        const QString name = QString::fromUtf8(vcardcomponent_get_fn(card));
        QStringList details;
        for (auto kind : {VCARD_EMAIL_PROPERTY, VCARD_TEL_PROPERTY}) {
            if (auto p = vcardcomponent_get_first_property(card, kind)) {
                const auto value = kind == VCARD_EMAIL_PROPERTY ? vcardproperty_get_email(p) : vcardproperty_get_tel(p);
                if (value)
                    details << QString::fromUtf8(value);
            }
        }
        add(n, name, details);
        card = single ? nullptr : vcardcomponent_get_next_component(root, VCARD_VCARD_COMPONENT);
    }
    vcardcomponent_free(root);
#endif
}

void calendar(const QByteArray &bytes, const QString &path, QList<Entry> &index)
{
    auto root = icalcomponent_new_from_string(bytes.constData());
    if (!root)
        return;
    int n = 0;
    for (auto kind : {ICAL_VEVENT_COMPONENT, ICAL_VTODO_COMPONENT}) {
        const bool single = icalcomponent_isa(root) == kind;
        auto event = single ? root : icalcomponent_get_first_component(root, kind);
        while (event && index.size() < maxEntries) {
            const QString name = QString::fromUtf8(icalcomponent_get_summary(event));
            const auto start =
                kind == ICAL_VEVENT_COMPONENT ? icalcomponent_get_dtstart(event) : icalcomponent_get_due(event);
            QStringList details{kind == ICAL_VEVENT_COMPONENT ? "Calendar" : "Task"};
            if (icaltime_is_valid_time(start) && !icaltime_is_null_time(start)) {
                const QDate day(start.year, start.month, start.day);
                QString date = day.toString(Qt::ISODate);
                if (!icaltime_is_date(start)) {
                    date += " " + QTime(start.hour, start.minute).toString("HH:mm");
                    if (icaltime_is_utc(start))
                        date += " UTC";
                    else if (start.zone)
                        date += " " + QString::fromUtf8(icaltime_get_tzid(start));
                }
                details << date;
            }
            if (const char *location = icalcomponent_get_location(event))
                details << QString::fromUtf8(location);
            if (!name.isEmpty())
                index.emplaceBack(Result{"event:" + path + '#' + QString::number(n++), name, details.join(" · "),
                                         "view-calendar", "Other", path});
            event = single ? nullptr : icalcomponent_get_next_component(root, kind);
        }
    }
    icalcomponent_free(root);
}

QList<Entry> localData(const QStringList &exclusions)
{
    using Flag = QDirListing::IteratorFlag;
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QList<Entry> index;
    const auto excluded = [&exclusions](const QString &path) {
        return std::any_of(exclusions.cbegin(), exclusions.cend(), [&](const QString &root) {
            return root == "/" || path == root || path.startsWith(root + '/');
        });
    };
    if (base.isEmpty() || excluded(base))
        return index;
    qint64 budget = 16 * 1024 * 1024;
    int count = 0;
    for (const QString &directory : {base + "/contacts", base + "/korganizer", base + "/akonadi_ical_resource_0"}) {
        if (excluded(directory) || QFileInfo(directory).isSymLink())
            continue;
        const bool cards = directory.endsWith("/contacts");
        const QStringList filters{cards ? "*.vcf" : "*.ics"};
        for (const auto &item : QDirListing(directory, filters, Flag::FilesOnly)) {
            if (++count > maxEntries || index.size() >= maxEntries || budget <= 0)
                return index;
            const QString path = item.filePath();
            if (excluded(path) || item.isSymLink() || !item.isFile() || item.size() > budget)
                continue;
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const auto bytes = file.read(budget);
            budget -= bytes.size();
            if (cards)
                contacts(bytes, path, index);
            else
                calendar(bytes, path, index);
        }
    }
    return index;
}
#endif
} // namespace

struct DesktopSearch::State {
    QList<Entry> apps;
    QList<Result> immediate;
    QHash<QString, KRunner::QueryMatch> matches;
    QString term, scope, runnerTerm;
    quint64 generation = 0;
    QTimer debounce;
    QSet<QString> disabled;
    QStringList runners = allowedRunners({});
    bool active = false;
    KConfig transient{QString(), KConfig::SimpleConfig};
    const KConfigGroup plugins = KSharedConfig::openConfig("krunnerrc", KConfig::NoGlobals)->group("Plugins");
    KRunner::RunnerManager desktop{plugins, transient.group("Desktop"), nullptr};
    KRunner::RunnerManager history{plugins, transient.group("History"), nullptr};
    KRunner::RunnerManager *manager = &desktop;
#ifdef RAY_HAVE_LIBICAL
    QFutureWatcher<QList<Entry>> watcher;
    QList<Entry> records;
    QElapsedTimer age;
    QStringList exclusions;
    QStringList loadingExclusions;
    bool loading = false;
#endif
};

DesktopSearch::DesktopSearch(QObject *parent) : QObject(parent), d(std::make_unique<State>())
{
    d->desktop.setAllowedRunners(d->runners);
    d->history.setAllowedRunners({"browserhistory"});
    for (auto *manager : {&d->desktop, &d->history}) {
        manager->setHistoryEnabled(false);
        connect(manager, &KRunner::RunnerManager::matchesChanged, this, [this, manager] {
            if (d->manager == manager && !d->runnerTerm.isEmpty() && d->runnerTerm == manager->query())
                publish();
        });
    }
    d->debounce.setSingleShot(true);
    d->debounce.setInterval(35);
    connect(&d->debounce, &QTimer::timeout, this, [this] { d->manager->launchQuery(d->runnerTerm); });
#ifdef RAY_HAVE_LIBICAL
    // A malformed third-party calendar or contact must never abort the launcher.
    icalerror_set_errors_are_fatal(false);
    connect(&d->watcher, &QFutureWatcherBase::finished, this, [this] {
        d->loading = false;
        if (!d->disabled.contains("contacts") && d->loadingExclusions == d->exclusions) {
            d->records = d->watcher.result();
            d->age.start();
        }
        if (d->active)
            publish();
    });
#endif
    connect(KSycoca::self(), &KSycoca::databaseChanged, this, &DesktopSearch::reloadApps, Qt::QueuedConnection);
    reloadApps();
}

DesktopSearch::~DesktopSearch()
{
    d->desktop.disconnect(this);
    d->history.disconnect(this);
    d->manager->matchSessionComplete();
}

void DesktopSearch::dismiss()
{
    d->debounce.stop();
    d->active = false;
    d->term.clear();
    d->scope.clear();
    d->runnerTerm.clear();
    d->immediate.clear();
    d->matches.clear();
    d->manager->launchQuery({}); // Also release KRunner's untrimmed query.
    d->manager->matchSessionComplete();
}

void DesktopSearch::reloadApps()
{
    d->apps.clear();
    QSet<QString> seen;
    const auto services = KApplicationTrader::query(visible);
    for (const auto &service : services) {
        const QString id = service->storageId();
        const QString name = service->name();
        const QString key = name + '\n' + service->exec();
        if (seen.contains(key))
            continue;
        seen.insert(key);
        const QString icon = service->icon().isEmpty() ? QString("application-x-executable") : service->icon();
        if (settingsModule(service)) {
            if (d->disabled.contains("systemsettings"))
                continue;
            // Match the runner's ID so its keyword matches can augment this
            // instant, browsable snapshot without duplicating the same panel.
            d->apps.emplaceBack(Result{"settings:krunner_systemsettings_" + service->desktopEntryName(), name,
                                       "System Settings", icon, "Actions", id});
            continue;
        }
        const QString description = service->genericName().isEmpty() ? service->comment() : service->genericName();
        const QString aliases = service->keywords().join(' ') + ' ' + service->desktopEntryName() + ' ' +
                                service->untranslatedName() + ' ' + service->untranslatedGenericName();
        d->apps.emplaceBack(Result{"app:" + id, name, description, icon, "Applications", id}, aliases);
        // Keep the app itself launchable even when its extra actions are off.
        if ((id.startsWith("org.kde.") && d->disabled.contains(service->desktopEntryName().section('.', -1))) ||
            (id == "systemsettings.desktop" && d->disabled.contains("systemsettings")))
            continue;
        const auto actions = service->actions();
        for (const auto &action : actions) {
            if (usable(action))
                d->apps.emplaceBack(Result{"action:" + id + ':' + action.name(), action.text(), name,
                                           action.icon().isEmpty() ? icon : action.icon(), "Actions", id});
        }
    }
    if (d->active)
        search(d->term, d->generation, d->scope);
}

QList<Result> DesktopSearch::actionsFor(const QString &desktopID) const
{
    QList<Result> rows;
    for (const auto &entry : std::as_const(d->apps)) {
        if (entry.result.category == "Actions" && entry.result.payload == desktopID)
            rows << entry.result;
    }
    return rows;
}

void DesktopSearch::setDisabledIntegrations(const QSet<QString> &disabled)
{
    if (d->disabled == disabled)
        return;
    d->disabled = disabled;
    d->debounce.stop();
    d->runnerTerm.clear();
    d->matches.clear();
    d->manager->reset();
    d->manager->matchSessionComplete();
    d->runners = allowedRunners(disabled);
    // An empty allowlist can mean unrestricted runners. Also skip launchQuery
    // altogether when all desktop providers have been switched off.
    d->desktop.setAllowedRunners(d->runners.isEmpty() ? QStringList{"ray-none"} : d->runners);
#ifdef RAY_HAVE_LIBICAL
    if (disabled.contains("contacts")) {
        d->records.clear();
        d->age.invalidate();
    }
#endif
    reloadApps();
}

void DesktopSearch::setExclusions(const QStringList &absolutePaths)
{
#ifdef RAY_HAVE_LIBICAL
    QStringList clean;
    for (const auto &path : absolutePaths)
        if (QDir::isAbsolutePath(path))
            clean.append(QDir::cleanPath(path));
    if (d->exclusions == clean)
        return;
    d->exclusions = clean;
    d->records.clear();
    d->age.invalidate();
    if (d->active)
        publish();
#else
    Q_UNUSED(absolutePaths)
#endif
}

void DesktopSearch::search(const QString &text, quint64 generation, const QString &scope)
{
    d->term = text.trimmed();
    d->scope = scope;
    d->generation = generation;
    d->active = true;
    d->immediate.clear();
    d->debounce.stop();
    // The KDE runners use their own search syntax to list open windows and
    // bookmarks. A slash also matches browser tabs with an ordinary URL path.
    d->runnerTerm.clear();
    auto *manager = scope == "history:" ? &d->history : &d->desktop;
    if (d->manager != manager) {
        d->manager->reset();
        d->manager->matchSessionComplete();
        d->manager = manager;
    }
    if (scope != "contact:" && scope != "event:" && scope != "app:" && d->term.size() <= 256 &&
        (d->term.size() >= 2 || !d->scope.isEmpty()))
        d->runnerTerm = d->term;
    if (d->term.isEmpty()) {
        if (d->scope == "bookmark:")
            d->runnerTerm = "bookmarks";
        if (d->scope == "window:")
            d->runnerTerm = "window";
        if (d->scope == "tab:")
            d->runnerTerm = "/";
    }
    // These two runners only respond to their app keyword, even for a
    // non-empty query. The keyword alone browses all saved entries.
    if ((scope == "session:" || scope == "profile:") && d->term.size() <= 256)
        d->runnerTerm = (scope == "session:" ? QString("kate ") : QString("konsole ")) + d->term;
    d->runnerTerm = d->runnerTerm.trimmed();
    if (d->disabled.contains(scopeIntegrations.value(scope)) || (manager == &d->desktop && d->runners.isEmpty()))
        d->runnerTerm.clear();
    if (d->runnerTerm != manager->query())
        manager->reset();
    if (d->runnerTerm.isEmpty())
        manager->matchSessionComplete();
    else if (d->runnerTerm != manager->query())
        d->debounce.start();

    if (d->term.size() <= 256 && (scope.isEmpty() || scope == "app:" || scope == "action:" || scope == "settings:")) {
        const auto key = folded(d->term);
        const auto words = key.split(' ', Qt::SkipEmptyParts);
        for (const Entry &entry : std::as_const(d->apps)) {
            if (!scope.isEmpty() && !entry.result.id.startsWith(scope) &&
                !(scope == "action:" && entry.result.category == "Actions"))
                continue;
            const double value = score(entry, key, words);
            if (value > 0) {
                auto row = entry.result;
                row.score = value;
                d->immediate << row;
            }
        }
    }
    publish();
}

void DesktopSearch::publish()
{
    QList<Result> rows = d->immediate;
    d->matches.clear();
    if (!d->runnerTerm.isEmpty() && d->runnerTerm == d->manager->query()) {
        const auto matches = d->manager->matches();
        for (const KRunner::QueryMatch &match : matches) {
            if (!match.isValid() || !match.isEnabled() || match.text().isEmpty())
                continue;
            const auto prefix = providers.value(match.runner()->id());
            if (prefix.isEmpty() || d->disabled.contains(scopeIntegrations.value(prefix)))
                continue;
            if (!d->scope.isEmpty() && d->scope != prefix && !(d->scope == "action:" && prefix == "settings:"))
                continue;
            // KWin's action 0 activates a window, 8 switches desktops.
            // Other IDs include window close, even for queries in other locales.
            if (prefix == "window:" && !match.id().startsWith("windows_0_") && !match.id().startsWith("windows_8_"))
                continue;
            const bool permission = prefix == "history:" && match.id() == "browserhistory_REQUEST_PERMISSION";
            if (prefix == "bookmark:" || (prefix == "history:" && !permission)) {
                const auto url = match.urls().value(0);
                if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() ||
                    (url.scheme() != "https" && url.scheme() != "http"))
                    continue;
            }
            const auto source =
                prefix == "tab:" || prefix == "history:" ? match.data().toList().value(0).toString() + ':' : QString{};
            const QString id = prefix + source + match.id();
            if (d->matches.contains(id))
                continue;
            d->matches.insert(id, match);
            if (prefix == "settings:" && std::any_of(d->immediate.cbegin(), d->immediate.cend(),
                                                     [&](const Result &row) { return row.id == id; }))
                continue;
            const bool exact = match.text().compare(d->term, Qt::CaseInsensitive) == 0;
            const double rank = exact ? 92 : 54 + 24 * match.relevance() + 0.08 * match.categoryRelevance();
            const QString icon = match.iconName().isEmpty() ? match.runner()->metadata().iconName() : match.iconName();
            QString description = match.subtext().isEmpty() ? match.runner()->name() : match.subtext();
            if (permission)
                description = tr("Request browser history access for Plasma Integration");
            rows << Result{id,
                           match.text(),
                           description,
                           icon,
                           prefix == "settings:" ? "Actions" : "Other",
                           match.urls().value(0).toString(),
                           rank};
        }
    }

#ifdef RAY_HAVE_LIBICAL
    const bool browse = d->scope == "contact:" || d->scope == "event:";
    if (!d->disabled.contains("contacts") && d->term.size() <= 256 &&
        (browse || (d->scope.isEmpty() && d->term.size() >= 2))) {
        if ((!d->age.isValid() || d->age.hasExpired(60000)) && !d->loading) {
            d->loading = true;
            d->loadingExclusions = d->exclusions;
            d->watcher.setFuture(QtConcurrent::run(localData, d->exclusions));
        }
        const auto key = folded(d->term);
        const auto words = key.split(' ', Qt::SkipEmptyParts);
        for (const Entry &record : std::as_const(d->records)) {
            if (browse && !record.result.id.startsWith(d->scope))
                continue;
            const double value = score(record, key, words);
            if ((browse && key.isEmpty()) || value >= 70) {
                auto row = record.result;
                row.score = value - 4;
                rows << row;
            }
        }
    }
#endif

    std::sort(rows.begin(), rows.end(), [](const Result &a, const Result &b) {
        if (a.score != b.score)
            return a.score > b.score;
        const int cmp = a.title.compare(b.title, Qt::CaseInsensitive);
        return cmp ? cmp < 0 : a.id < b.id;
    });
    emit ready(d->generation, rows);
}

void DesktopSearch::activate(const Result &row)
{
    if (const auto match = d->matches.value(row.id); match.isValid() && match.isEnabled()) {
        d->manager->run(match);
        return;
    }
    auto start = [this](KJob *job) {
        connect(job, &KJob::result, this, [this](KJob *job) {
            if (job->error())
                emit error(job->errorString());
        });
        job->start();
    };
#ifdef RAY_HAVE_LIBICAL
    if (row.id.startsWith("event:") || row.id.startsWith("contact:")) {
        for (const auto &entry : std::as_const(d->records)) {
            if (entry.result.id != row.id)
                continue;
            const QFileInfo file(entry.result.payload);
            if (file.isSymLink() || !file.isFile())
                break;
            auto *job = new KIO::OpenUrlJob(QUrl::fromLocalFile(entry.result.payload), this);
            job->setRunExecutables(false);
            return start(job);
        }
    }
#endif
    // Resolve current desktop metadata on activation. Never treat query text or
    // a cached payload as an executable or command line.
    for (const auto &entry : std::as_const(d->apps)) {
        if (entry.result.id != row.id)
            continue;
        const auto service = KService::serviceByStorageId(entry.result.payload);
        if (!visible(service))
            break;
        KIO::ApplicationLauncherJob *job = nullptr;
        if (entry.result.category == "Applications" || settingsModule(service)) {
            job = new KIO::ApplicationLauncherJob(service, this);
        } else {
            const auto actions = service->actions();
            for (const auto &action : actions) {
                if (usable(action) && row.id == "action:" + service->storageId() + ':' + action.name()) {
                    job = new KIO::ApplicationLauncherJob(action, this);
                    break;
                }
            }
        }
        if (!job)
            break;
        return start(job);
    }
    emit error(tr("This item is no longer available. Try searching again."));
}
