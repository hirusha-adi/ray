#include "filesearch.h"
#include "glob.h"

#include <Baloo/IndexerConfig>
#include <Baloo/Query>
#include <KRecentDocument>
#include <KService>

#include <QDir>
#include <QDirListing>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QQueue>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <optional>

namespace
{
constexpr int resultLimit = 32;

// Per-request scope. An unknown application or an empty MIME list must never
// silently turn a scoped request into a search of every file.
class ApplicationScope
{
    QMimeDatabase mime;
    QSet<QString> supported;
    QHash<QString, bool> compatible;

public:
    bool load(const QString &id)
    {
        if (!id.endsWith(".desktop") || id.contains('/') || id.contains(QChar::Null))
            return false;
        const auto service = KService::serviceByStorageId(id);
        if (!service || !service->isApplication() || service->storageId() != id)
            return false;
        for (const auto &type : service->mimeTypes()) {
            const auto canonical = mime.mimeTypeForName(type);
            // Every file inherits application/octet-stream. It cannot narrow results.
            if (canonical.isValid() && !canonical.isDefault())
                supported.insert(canonical.name());
        }
        return !supported.isEmpty();
    }

    bool accepts(const QString &path, bool directory)
    {
        if (directory)
            return supported.contains("inode/directory");
        // Never open a document to sniff its contents.
        const auto type = mime.mimeTypeForFile(path, QMimeDatabase::MatchExtension);
        if (supported.contains(type.name()))
            return true;
        if (const auto known = compatible.constFind(type.name()); known != compatible.cend())
            return *known;
        const auto parents = type.allAncestors();
        const bool match = std::any_of(parents.cbegin(), parents.cend(),
                                       [this](const auto &name) { return supported.contains(name); });
        compatible.insert(type.name(), match);
        return match;
    }
};

QString expandPath(const QString &path)
{
    if (path == "~" || path.startsWith("~/"))
        return QDir::cleanPath(QDir::homePath() + path.mid(1));
    return QDir::cleanPath(path);
}

bool below(const QString &path, const QString &root)
{
    return root == "/" || path == root ||
           (path.startsWith(root) && path.size() > root.size() && path[root.size()] == '/');
}

QString scopePath(const QString &value)
{
    using P = QStandardPaths;
    static const QHash<QString, P::StandardLocation> places = {
        {"desktop", P::DesktopLocation},   {"downloads", P::DownloadLocation}, {"documents", P::DocumentsLocation},
        {"pictures", P::PicturesLocation}, {"videos", P::MoviesLocation},      {"music", P::MusicLocation},
        {"home", P::HomeLocation}};
    if (auto it = places.constFind(value.toLower()); it != places.cend())
        return P::writableLocation(*it);
    return QDir::home().absoluteFilePath(expandPath(value));
}

struct Kind {
    QString balooType;
    QStringList extensions;
};

const QHash<QString, Kind> kinds = {
    {"folder", {"Folder", {}}},
    {"image", {"Image", {"jpg", "jpeg", "png", "gif", "webp", "heic", "avif", "bmp", "tiff", "svg", "jxl", "raw"}}},
    {"screenshot", {"Image", {"png", "jpg", "jpeg", "webp"}}},
    {"audio", {"Audio", {"mp3", "ogg", "oga", "wav", "flac", "m4a", "opus", "aac", "wma", "aiff"}}},
    {"video", {"Video", {"mp4", "mkv", "mov", "avi", "webm", "m4v", "mpeg", "mpg", "wmv", "ogv"}}},
    {"document", {"Document", {"pdf", "doc", "docx", "odt", "txt", "rtf", "md", "tex", "epub", "html"}}},
    {"text", {"Text", {"txt", "md", "rst", "tex", "log", "csv"}}},
    {"archive", {"Archive", {"zip", "gz", "7z", "xz", "tar", "rar", "bz2", "zst"}}},
    {"presentation", {"Presentation", {"ppt", "pptx", "odp", "key"}}},
    {"spreadsheet", {"Spreadsheet", {"xlsx", "xls", "ods", "csv", "numbers"}}},
    {"pdf", {{}, {"pdf"}}},
    {"note", {{}, {"md", "txt", "org", "rst"}}},
    {"font", {{}, {"ttf", "otf", "woff", "woff2", "ttc"}}},
    {"contact", {{}, {"vcf", "vcard"}}},
    {"email", {{}, {"eml", "emlx"}}},
    {"event", {{}, {"ics", "ical"}}}};

QString normalizeKind(QString value)
{
    static const QHash<QString, QString> aliases = {
        {"photo", "image"},      {"picture", "image"},      {"movie", "video"}, {"music", "audio"},
        {"directory", "folder"}, {"directories", "folder"}, {"mail", "email"},  {"calendar", "event"}};
    value = value.toLower();
    if (value.endsWith('s') && value != "directories")
        value.chop(1);
    return aliases.value(value, value);
}

struct DateRange {
    QDate first;
    QDate last;
    bool created = false;

    bool parse(QString value)
    {
        const QDate today = QDate::currentDate();
        value = value.toLower().remove(' ');
        const bool earlier = value.startsWith('<');
        const bool later = value.startsWith('>');
        const bool inclusive = value.mid(1, 1) == "=";
        if (earlier || later)
            value.remove(0, inclusive ? 2 : 1);
        if (value == "today")
            first = last = today;
        else if (value == "yesterday")
            first = last = today.addDays(-1);
        else if (value == "thisweek" || value == "lastweek") {
            first = today.addDays(1 - today.dayOfWeek() - (value == "lastweek" ? 7 : 0));
            last = first.addDays(6);
        } else if (value == "thismonth" || value == "lastmonth") {
            first = QDate(today.year(), today.month(), 1).addMonths(value == "lastmonth" ? -1 : 0);
            last = first.addMonths(1).addDays(-1);
        } else if (value.size() == 4) {
            first = QDate(value.toInt(), 1, 1);
            last = QDate(value.toInt(), 12, 31);
        } else if (value.size() == 7) {
            first = QDate::fromString(value + "-01", Qt::ISODate);
            last = first.addMonths(1).addDays(-1);
        } else {
            first = last = QDate::fromString(value, Qt::ISODate);
        }
        if (!first.isValid() || !last.isValid())
            return false;
        if (earlier) {
            last = inclusive ? last : first.addDays(-1);
            first = {};
        } else if (later) {
            first = inclusive ? first : last.addDays(1);
            last = {};
        }
        return true;
    }
};

// Baloo has its own query language. Quote user text and generate only known operators.
QString quoted(QString value)
{
    return '"' + value.replace('"', ' ') + '"';
}

struct Filter {
    QStringList words, omitted, properties;
    QString scope, kind, sender, recipient;
    Kind type;
    DateRange date;
    bool namesOnly = false;
    QList<Glob> required, forbidden;
    std::optional<Glob> pathPattern;
    bool directChildren = false;
    bool showDotFiles = false;

    bool hasGlobs() const { return !required.isEmpty() || !forbidden.isEmpty() || pathPattern.has_value(); }

    bool addName(const QString &value, bool negative = false)
    {
        if (!Glob::hasPattern(value)) {
            (negative ? omitted : words).append(Glob::fold(value));
            return true;
        }
        auto &patterns = negative ? forbidden : required;
        if (!negative && value.startsWith('.'))
            showDotFiles = true;
        patterns.emplaceBack(value);
        return patterns.last().isValid();
    }

    static qsizetype firstPattern(const QString &value)
    {
        static const QRegularExpression syntax(R"([*?\[{])");
        return value.indexOf(syntax);
    }

    // Peel off the literal prefix so e.g. ~/Projects/*/src/**/*.cpp
    // starts in Projects, never at the root of the filesystem.
    bool setPath(const QString &value)
    {
        if (pathPattern)
            return false;
        auto start = firstPattern(value);
        auto slash = value.lastIndexOf('/', start);
        const auto prefix = value.left(slash + 1);
        if (!prefix.isEmpty()) {
            const auto base = scope.isEmpty() ? QDir::homePath() : scope;
            scope = QDir::cleanPath(QDir(base).absoluteFilePath(expandPath(prefix)));
        }
        if (scope.isEmpty())
            scope = QDir::homePath();
        const auto pattern = value.mid(slash + 1);
        if (pattern.startsWith("**/") && !pattern.mid(3).contains('/')) {
            // A recursive leaf is equivalent to a basename test in this scope.
            showDotFiles = pattern.startsWith("**/.");
            required.emplaceBack(pattern.mid(3));
            return required.last().isValid();
        }
        directChildren = !pattern.contains('/') && pattern != "**";
        showDotFiles = pattern.startsWith('.') || pattern.contains("/.");
        pathPattern.emplace(pattern);
        return pathPattern->isValid();
    }

    bool matchesName(const char *name) const
    {
        for (const auto &glob : required)
            if (!glob.matchesFoldedUtf8(name))
                return false;
        for (const auto &glob : forbidden)
            if (glob.matchesFoldedUtf8(name))
                return false;
        return true;
    }

    bool matchesPath(const QString &path) const
    {
        return !pathPattern || pathPattern->matchesPath(path.mid(scope == "/" ? 1 : scope.size() + 1));
    }

    bool parse(QString input)
    {
        // Keep unquoted spaces in explicit paths. Recognise trailing filters
        // only after the first wildcard, so a directory may contain " - ".
        if (input.startsWith('/') || input.startsWith("~/")) {
            static const QRegularExpression suffix(R"(\s+(?=AND\s|NOT\s|-\S|[a-zA-Z]+:))");
            const auto start = firstPattern(input);
            const auto split = start < 0 ? -1 : input.indexOf(suffix, start);
            if (split < 0)
                return setPath(input.replace("\\ ", " "));
            input = '"' + input.left(split) + '"' + input.mid(split);
        }
        static const QRegularExpression natural(
            R"(^([a-z]+) (?:from )?(today|yesterday|(?:this|last) (?:week|month))$)",
            QRegularExpression::CaseInsensitiveOption);
        const auto match = natural.match(input);
        if (match.hasMatch()) {
            auto category = normalizeKind(match.captured(1));
            if (category == "file" || kinds.contains(category))
                input = "kind:" + category + " modified:" + match.captured(2).remove(' ');
        }

        static const QRegularExpression token(R"((?:\\.|[^\s"\\]|"[^"]*"|\\$)+)");
        bool negate = false;
        QString globPath;
        for (auto it = token.globalMatch(input); it.hasNext();) {
            QString word = it.next().captured().remove('"').replace("\\ ", " ");
            if (word == "AND" || word.isEmpty())
                continue;
            if (word == "NOT") {
                negate = true;
                continue;
            }
            if (negate || word.startsWith('-')) {
                if (!addName(negate ? word : word.mid(1), true))
                    return false;
                negate = false;
                continue;
            }
            const auto colon = word.indexOf(':');
            const auto key = colon > 0 ? word.left(colon).toLower() : QString();
            const auto value = word.mid(colon + 1);
            if (value.isEmpty())
                return false;
            if (key == "in" || key == "folder")
                scope = scopePath(value);
            else if (key == "kind" || key == "type") {
                kind = normalizeKind(value);
                if (kind != "file" && !kinds.contains(kind))
                    return false;
                type = kinds.value(kind);
            } else if (key == "ext" || key == "extension") {
                kind = "extension";
                if (Glob::hasPattern(value)) {
                    if (!addName("*." + value))
                        return false;
                } else
                    type = {{}, {value.toLower()}};
            } else if (key == "modified" || key == "date" || key == "created") {
                date.created = key == "created";
                if (!date.parse(value))
                    return false;
            } else if (key == "from" || key == "to") {
                kind = "email";
                type = kinds.value(kind);
                (key == "from" ? sender : recipient) = value;
            } else if (key == "name" || key == "filename") {
                namesOnly = true;
                if (!addName(value))
                    return false;
            } else if (key == "by") {
                properties << "(author:" + quoted(value) + " OR artist:" + quoted(value) + ')';
            } else if (key == "tag" || key == "tags" || key == "keyword" || key == "keywords" || key == "title" ||
                       key == "artist" || key == "author" || key == "contains" || key == "content" || key == "album" ||
                       key == "genre") {
                const QString field = key == "tag"        ? "tags"
                                      : key == "keyword"  ? "keywords"
                                      : key == "contains" ? "content"
                                                          : key;
                properties << field + ':' + quoted(value);
            } else if (word.contains('/') && Glob::hasPattern(word)) {
                if (!globPath.isEmpty())
                    return false;
                globPath = word;
            } else if (!addName(word))
                return false;
        }
        if (!globPath.isEmpty() && !setPath(globPath))
            return false;
        if ((!sender.isEmpty() || !recipient.isEmpty()) && kind != "email")
            return false;
        if (kind == "screenshot")
            words << "screenshot";
        words.removeAll(QString());
        return words.size() + properties.size() + required.size() + forbidden.size() <= 24 &&
               (hasGlobs() || !words.isEmpty() || !properties.isEmpty() || !kind.isEmpty() || !scope.isEmpty() ||
                date.first.isValid() || date.last.isValid());
    }

    QString indexQuery(bool includeContents) const
    {
        QStringList terms = properties;
        for (const auto &word : words)
            terms << (includeContents ? QString() : QString("filename:")) + quoted(word);
        if (!type.balooType.isEmpty())
            terms << "kind:" + type.balooType;
        else if (!type.extensions.isEmpty()) {
            QStringList alternatives;
            for (const auto &ext : type.extensions)
                alternatives << "filename:" + quoted(ext);
            terms << '(' + alternatives.join(" OR ") + ')';
        }
        if (!date.created) {
            if (date.first.isValid() && date.first == date.last)
                terms << "modified:" + date.first.toString(Qt::ISODate);
            else {
                if (date.first.isValid())
                    terms << "modified>=" + date.first.toString(Qt::ISODate);
                if (date.last.isValid())
                    terms << "modified<" + date.last.addDays(1).toString(Qt::ISODate);
            }
        }
        return terms.join(" AND ");
    }

    bool accepts(const QString &name, bool isDir, bool indexed) const
    {
        if ((kind == "folder" && !isDir) || ((kind == "file" || kind == "extension") && isDir))
            return false;
        if (!type.extensions.isEmpty()) {
            if (isDir)
                return false;
            const auto dot = name.lastIndexOf('.');
            if ((!indexed || type.balooType.isEmpty()) && (dot < 0 || !type.extensions.contains(name.mid(dot + 1))))
                return false;
        }
        for (const auto &word : omitted)
            if (name.contains(word))
                return false;
        return true;
    }

    bool acceptsMetadata(const QFileInfo &info) const
    {
        if (date.first.isValid() || date.last.isValid()) {
            const auto stamp = (date.created ? info.birthTime() : info.lastModified()).date();
            if (!stamp.isValid() || (date.first.isValid() && stamp < date.first) ||
                (date.last.isValid() && stamp > date.last))
                return false;
        }
        if (sender.isEmpty() && recipient.isEmpty())
            return true;
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            return false;
        auto headers = QString::fromUtf8(file.read(32768)).remove('\r').section("\n\n", 0, 0);
        auto matches = [&](const QString &field, const QString &text) {
            if (text.isEmpty())
                return true;
            for (const auto &line : headers.split('\n'))
                if (line.startsWith(field, Qt::CaseInsensitive) && line.contains(text, Qt::CaseInsensitive))
                    return true;
            return false;
        };
        return matches("From:", sender) && matches("To:", recipient);
    }
};

double nameScore(QStringView name, const QStringList &words)
{
    if (words.isEmpty())
        return 62;
    if (words.size() > 1) {
        for (const auto &word : words)
            if (!name.contains(word))
                return 0;
        return name.startsWith(words.first()) ? 81 : 73;
    }

    const auto &word = words.first();
    if (name == word)
        return 96;
    if (name.startsWith(word))
        return name.size() > word.size() && name[word.size()] == '.' ? 92 : 84;
    const auto pos = name.indexOf(word);
    if (pos > 0)
        return name[pos - 1].isLetterOrNumber() ? 68 : 78;

    // Allow short gaps, e.g. "invce" for "invoice". Avoid scattered incidental matches.
    if (word.size() < 3 || word.contains(' '))
        return 0;
    const auto start = name.indexOf(word.front());
    if (start < 0)
        return 0;
    auto at = start;
    for (auto ch : word) {
        at = name.indexOf(ch, at);
        if (at < 0)
            return 0;
        ++at;
    }
    const auto skipped = at - start - word.size();
    return skipped <= word.size() ? 55 - std::min<qsizetype>(skipped, 10) : 0;
}
} // namespace

// Confine Baloo, directory traversal, MIME lookup and all filesystem calls to one worker.
class FileSearch::Worker : public QObject
{
    struct Entry {
        QString path, name;
        bool directory;
    };
    // Cache UTF-8 names alongside paths in packed pages. This avoids retaining
    // hundreds of thousands of QString allocations or querying Baloo anew for
    // each character of a suffix. Only this short-lived helper owns the cache.
    struct Page {
        struct Offset {
            int name, folder, original;
        };
        QByteArray bytes;
        QList<Offset> positions;
        int scanned = 0;

        int append(const QString &value)
        {
            const int offset = bytes.size();
            bytes.append(value.toUtf8()).append(char(0));
            return offset;
        }

        void add(const QString &path, QHash<QString, int> &folders)
        {
            // Siblings share a directory. Keep the exact spelling for opening
            // the result and only store a second name when folding changes it.
            const auto split = path.lastIndexOf('/') + 1;
            const auto folder = path.left(split);
            auto it = folders.find(folder);
            if (it == folders.end())
                it = folders.insert(folder, append(folder));
            const auto original = path.mid(split);
            const auto folded = Glob::fold(original);
            const int name = append(folded);
            positions.append({name, it.value(), folded == original ? name : append(original)});
        }

        QString path(Offset offsets) const
        {
            return QString::fromUtf8(bytes.constData() + offsets.folder) +
                   QString::fromUtf8(bytes.constData() + offsets.original);
        }
    };
    struct IndexCache {
        QString root, expression;
        QList<Page> pages;
        qsizetype bytes = 0;
        QElapsedTimer age;
    } index;

    QList<Entry> cache;
    QString cacheRoot;
    bool cacheIncludesHidden = false;
    QElapsedTimer age;
    QHash<QString, QDateTime> watched;
    QStringList excluded;
    QRegularExpression ignored;
    QStringList globs;
    QDateTime recentModified;
    QList<QUrl> recentUrls;

    bool blocked(const QString &path) const
    {
        for (const auto &folder : excluded)
            if (below(path, folder))
                return true;
        return false;
    }

    bool allowed(const QFileInfo &file) const
    {
        if (blocked(file.filePath()) || !(file.isFile() || file.isDir()) || !file.isReadable())
            return false;
        const auto canonical = file.canonicalFilePath();
        return !canonical.isEmpty() && !blocked(canonical);
    }

    void configure(const Baloo::IndexerConfig &settings, const QStringList &paths)
    {
        QStringList skip;
        for (const auto &path : paths + settings.excludeFolders()) {
            if (path.isEmpty())
                continue;
            const auto absolute = expandPath(path);
            skip << absolute;
            // An excluded directory selected through a link also excludes its real path.
            const auto canonical = QFileInfo(absolute).canonicalFilePath();
            if (!canonical.isEmpty() && absolute != canonical)
                skip << canonical;
        }
        if (excluded != skip || globs != settings.excludeFilters()) {
            index = {};
            excluded = skip;
            globs = settings.excludeFilters();
            QStringList patterns;
            for (const auto &glob : globs)
                patterns << QRegularExpression::wildcardToRegularExpression(glob);
            ignored = QRegularExpression(patterns.isEmpty() ? "(?!)" : patterns.join('|'));
            age.invalidate();
        }
    }

    void populate(const QString &root, bool indexed, bool includeHidden, const std::function<bool()> &cancelled)
    {
        if (cacheRoot == root && cacheIncludesHidden == includeHidden && age.isValid() && age.elapsed() < 30000 &&
            std::all_of(watched.keyBegin(), watched.keyEnd(),
                        [&](const QString &dir) { return QFileInfo(dir).lastModified() == watched.value(dir); }))
            return;

        cacheRoot = root;
        cacheIncludesHidden = includeHidden;
        cache.clear();
        watched.clear();
        age.start();
        // Keep the fallback bounded even on homes containing enormous source trees.
        // Breadth-first traversal gives every personal folder a chance before build trees.
        QQueue<QString> queue;
        queue.enqueue(root);
        const int limit = indexed ? 12000 : 50000;
        const int budget = indexed ? 45 : 200;
        QDirListing::IteratorFlags flags;
        if (includeHidden)
            flags |= QDirListing::IteratorFlag::IncludeHidden;
        while (!queue.isEmpty() && cache.size() < limit && age.elapsed() <= budget) {
            if (cancelled()) {
                age.invalidate();
                return;
            }
            const auto dir = queue.dequeue();
            if (blocked(dir))
                continue;
            if (watched.size() < 16)
                watched.insert(dir, QFileInfo(dir).lastModified());
            for (const auto &entry : QDirListing(dir, flags)) {
                if (cancelled()) {
                    age.invalidate();
                    return;
                }
                if (cache.size() >= limit || age.elapsed() > budget)
                    return;
                if (entry.isSymLink() || (!entry.isFile() && !entry.isDir()) ||
                    ignored.match(entry.fileName()).hasMatch() || blocked(entry.filePath()))
                    continue;
                cache.append({entry.filePath(), Glob::fold(entry.fileName()), entry.isDir()});
                if (entry.isDir() && !entry.fileName().startsWith('.'))
                    queue.enqueue(entry.filePath());
            }
        }
    }

    QList<Result> results(const QHash<QString, double> &scores, ApplicationScope *app) const
    {
        QStringList paths = scores.keys();
        // Leave headroom for stale/deleted entries and links into excluded locations.
        const auto count = std::min<qsizetype>(resultLimit * 2, paths.size());
        auto better = [&](const QString &a, const QString &b) {
            const double sa = scores.value(a), sb = scores.value(b);
            if (sa != sb)
                return sa > sb;
            return a.size() == b.size() ? a < b : a.size() < b.size();
        };
        std::partial_sort(paths.begin(), paths.begin() + count, paths.end(), better);
        QMimeDatabase mime;
        QList<Result> out;
        for (const auto &path : paths.first(count)) {
            const QFileInfo file(path);
            if (!allowed(file))
                continue; // stale Baloo entry or a file removed since the cache was built
            if (app && (!app->accepts(path, file.isDir()) ||
                        (file.isSymLink() && !app->accepts(file.canonicalFilePath(), file.isDir()))))
                continue;
            const QString icon = file.isDir()
                                     ? "folder"
                                     : mime.mimeTypeForFile(file.fileName(), QMimeDatabase::MatchExtension).iconName();
            auto location = file.absolutePath();
            if (below(location, QDir::homePath()))
                location.replace(0, QDir::homePath().size(), "~");
            out.append(
                {"file:" + path, path == "/" ? path : file.fileName(), location, icon, "Files", path, scores[path]});
            if (out.size() == resultLimit)
                break;
        }
        return out;
    }

    void complete(const QString &input, QHash<QString, double> &scores, ApplicationScope *app,
                  const std::function<bool()> &cancelled) const
    {
        auto path = expandPath(input);
        if (allowed(QFileInfo(path)))
            scores[path] = 99;
        if (!input.endsWith('/') && input != "~" && scores.contains(path))
            return;
        auto parent = input.endsWith('/') || input == "~" ? path : QFileInfo(path).absolutePath();
        const auto prefix = path == parent ? QString() : Glob::fold(QFileInfo(path).fileName());
        if (!allowed(QFileInfo(parent)))
            return;
        QElapsedTimer timer;
        timer.start();
        QDirListing::IteratorFlags flags;
        if (prefix.startsWith('.'))
            flags |= QDirListing::IteratorFlag::IncludeHidden;
        for (const auto &entry : QDirListing(parent, flags)) {
            if (cancelled() || timer.elapsed() > 80)
                break;
            const auto name = Glob::fold(entry.fileName());
            const double score = prefix.isEmpty() ? 75 : nameScore(name, {prefix});
            if (score && !blocked(entry.filePath()) && (!app || app->accepts(entry.filePath(), entry.isDir())))
                scores[entry.filePath()] = score;
        }
    }

public:
    void clear()
    {
        index = {};
        age.invalidate();
        cache.clear();
        watched.clear();
        recentUrls.clear();
        recentModified = {};
    }

    void run(QString input, const QString &desktopId, const QStringList &paths, const std::function<bool()> &cancelled,
             const std::function<void(const QList<Result> &)> &publish)
    {
        Baloo::IndexerConfig settings;
        configure(settings, paths);
        QHash<QString, double> scores;
        static const QRegularExpression nonFile(R"(^(?:=|https?://|mailto:|[0-9. ]+[+*/^=][0-9. +*/^=-]+$))",
                                                QRegularExpression::CaseInsensitiveOption);
        if (input.size() > 512 || input.contains(QChar::Null) ||
            (!Glob::hasPattern(input) && nonFile.match(input).hasMatch())) {
            publish({});
            return;
        }
        std::optional<ApplicationScope> scope;
        if (!desktopId.isEmpty() && !scope.emplace().load(desktopId)) {
            publish({});
            return;
        }
        auto *app = scope ? &*scope : nullptr;
        const auto slashKind = normalizeKind(input.section(' ', 0, 0).mid(1));
        if (input.startsWith('/') && kinds.contains(slashKind))
            input = "kind:" + input.mid(1);
        const bool explicitPath = input.startsWith('/') || input.startsWith("~/") || input == "~";
        if (explicitPath && !Glob::hasPattern(input)) {
            complete(input, scores, app, cancelled);
            publish(results(scores, app));
            return;
        }

        // KRecentDocument opens the shared bookmark file synchronously. A FIFO
        // or an enormous invalid file must not stall every ordinary name query.
        const QFileInfo xbel(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                             "/recently-used.xbel");
        const bool usable = xbel.isFile() && xbel.isReadable() && xbel.size() > 0 && xbel.size() <= 16 * 1024 * 1024;
        const auto modified = usable ? xbel.lastModified() : QDateTime{};
        if (modified != recentModified) {
            recentModified = modified;
            recentUrls = modified.isValid() ? KRecentDocument::recentUrls() : QList<QUrl>();
        }
        QHash<QString, int> recent;
        // KRecentDocument returns oldest first. Only rank the most recent local files.
        for (auto it = recentUrls.crbegin(); it != recentUrls.crend(); ++it) {
            if (cancelled())
                return;
            const auto &url = *it;
            if (!url.isLocalFile() || !url.host().isEmpty())
                continue;
            const auto path = QDir::cleanPath(url.toLocalFile());
            if (!path.startsWith('/') || path.contains("/.") || blocked(path) ||
                ignored.match(QFileInfo(path).fileName()).hasMatch())
                continue;
            if (app && input.isEmpty() && !app->accepts(path, QFileInfo(path).isDir()))
                continue;
            recent.insert(path, recent.size());
            if (input.isEmpty() && allowed(QFileInfo(path)))
                scores.insert(path, 60.0 - scores.size() * 0.5);
            if (scores.size() == 10 || recent.size() == 100)
                break;
        }
        if (input.isEmpty()) {
            publish(results(scores, app));
            return;
        }

        const auto alternatives = input.split(" OR ", Qt::SkipEmptyParts);
        if (alternatives.size() > 3) {
            publish({});
            return;
        }
        QList<Result> previous;
        bool sent = false;
        auto snapshot = [&] {
            if (cancelled())
                return;
            auto rows = results(scores, app);
            // Deleted cache entries must not stop pagination before we have
            // enough valid results to fill the list.
            if (rows.size() < resultLimit && scores.size() > rows.size()) {
                scores.clear();
                for (const auto &row : std::as_const(rows))
                    scores.insert(row.payload, row.score);
            }
            if (!sent || !std::equal(rows.cbegin(), rows.cend(), previous.cbegin(), previous.cend(),
                                     [](const auto &a, const auto &b) { return a.id == b.id && a.score == b.score; })) {
                publish(rows);
                previous = std::move(rows);
                sent = true;
            }
        };
        QElapsedTimer globTime;
        globTime.start();
        for (const auto &part : alternatives) {
            Filter filter;
            if (!filter.parse(part))
                continue;
            if (!filter.scope.isEmpty()) {
                const QFileInfo scope(filter.scope);
                if (!allowed(scope) || !scope.isDir())
                    continue;
                filter.scope = scope.canonicalFilePath();
            }

            int headerChecks = 0;
            auto consider = [&](const QString &path, const QString &name, bool dir, bool indexed) {
                if (!filter.accepts(name, dir, indexed) || blocked(path) ||
                    (!indexed && filter.hasGlobs() &&
                     (!filter.matchesName(name.toUtf8().constData()) || !filter.matchesPath(path))))
                    return;
                auto score = filter.words.isEmpty() && filter.hasGlobs() ? 88. : nameScore(name, filter.words);
                if (!score && !indexed)
                    return;
                if (app && !app->accepts(path, dir))
                    return;
                if (!score)
                    score = 48; // the match was in indexed content or metadata
                if (!filter.sender.isEmpty() || !filter.recipient.isEmpty()) {
                    const QFileInfo mail(path);
                    if (++headerChecks > 256 || mail.isSymLink() || !mail.isFile() || !allowed(mail))
                        return;
                }
                if (!filter.acceptsMetadata(QFileInfo(path)))
                    return;
                const auto recency = recent.constFind(path);
                if (recency != recent.constEnd())
                    score += 6.0 - *recency * 0.05;
                score -= std::clamp<qsizetype>(path.count('/') - 4, 0, 7);
                scores[path] = std::min(100.0, std::max(scores.value(path), score));
            };

            // A direct path with a wildcard leaf has shell directory semantics.
            // Read just one directory, including non-indexed and explicitly dotted files.
            if (filter.directChildren && filter.properties.isEmpty()) {
                QDirListing::IteratorFlags flags;
                if (filter.showDotFiles)
                    flags |= QDirListing::IteratorFlag::IncludeHidden;
                for (const auto &entry : QDirListing(filter.scope, flags)) {
                    if (cancelled() || globTime.elapsed() > 1500)
                        break;
                    if (entry.isSymLink() || ignored.match(entry.fileName()).hasMatch())
                        continue;
                    consider(entry.filePath(), Glob::fold(entry.fileName()), entry.isDir(), false);
                }
                continue;
            }
            const bool indexed = settings.fileIndexingEnabled();
            // Query indexed names first, even when the local fuzzy cache is cold.
            // Separate content queries keep common terms from burying exact names.
            auto indexSearch = [&](bool contents) {
                const auto expression = filter.indexQuery(contents);
                if (expression.isEmpty() || cancelled())
                    return;
                Baloo::Query query;
                query.setSearchString(expression);
                if (!filter.scope.isEmpty())
                    query.setIncludeFolder(filter.scope);
                query.setLimit(120);
                auto hits = query.exec();
                while (hits.next()) {
                    if (cancelled())
                        return;
                    const auto path = hits.filePath();
                    if (path.isEmpty() || path.contains("/.") || blocked(path) ||
                        (!filter.scope.isEmpty() && !below(path, filter.scope)))
                        continue;
                    const QFileInfo file(path);
                    if (!ignored.match(file.fileName()).hasMatch() && allowed(file))
                        consider(path, Glob::fold(file.fileName()), file.isDir(), true);
                }
            };
            if (indexed && !filter.hasGlobs())
                indexSearch(false);
            if (filter.properties.isEmpty() && !cancelled()) {
                if (indexed && !scores.isEmpty())
                    snapshot();
                const auto root = filter.scope.isEmpty() ? QDir::homePath() : filter.scope;
                populate(root, indexed, filter.showDotFiles, cancelled);
                for (const auto &entry : std::as_const(cache)) {
                    if (cancelled())
                        return;
                    consider(entry.path, entry.name, entry.directory, false);
                }
            }
            if (filter.hasGlobs()) {
                if (!scores.isEmpty())
                    snapshot();
                if (!indexed || cancelled() || scores.size() >= resultLimit)
                    continue;
                // Baloo token search cannot match arbitrary suffixes. Use its
                // directory index for candidates and check names before stat().
                // Each page is cancellable. Never pass a glob as a Baloo expression.
                const auto root = filter.scope.isEmpty() ? QDir::homePath() : filter.scope;
                Baloo::Query query;
                query.setIncludeFolder(root);
                query.setSortingOption(Baloo::Query::SortNone);
                const auto expression = filter.indexQuery(false);
                if (!expression.isEmpty())
                    query.setSearchString(expression);
                if (index.root != root || index.expression != expression || !index.age.isValid() ||
                    index.age.hasExpired(20000)) {
                    index = {};
                    index.root = root;
                    index.expression = expression;
                    index.age.start();
                }
                constexpr int pageSize = 65536;
                constexpr int maxCacheBytes = 64 * 1024 * 1024;
                query.setLimit(pageSize);
                for (int pageNumber = 0; !cancelled() && globTime.elapsed() < 1900; ++pageNumber) {
                    Page transient;
                    const Page *page = nullptr;
                    if (pageNumber < index.pages.size()) {
                        page = &index.pages.at(pageNumber);
                    } else {
                        query.setOffset(pageNumber * pageSize);
                        auto hits = query.exec();
                        QHash<QString, int> folders;
                        while (hits.next()) {
                            if (cancelled())
                                return;
                            if (transient.scanned % 512 == 0 && globTime.elapsed() >= 1900)
                                break;
                            ++transient.scanned;
                            const auto path = hits.filePath();
                            if (below(path, root) && !path.contains("/.") && !blocked(path))
                                transient.add(path, folders);
                        }
                        transient.bytes.squeeze();
                        transient.positions.squeeze();
                        const auto cost = transient.bytes.capacity() +
                                          transient.positions.capacity() * qsizetype(sizeof(Page::Offset));
                        if (pageNumber == index.pages.size() && index.bytes + cost <= maxCacheBytes &&
                            globTime.elapsed() < 1900) {
                            index.bytes += cost;
                            index.pages.append(std::move(transient));
                            page = &index.pages.constLast();
                        } else
                            page = &transient;
                    }
                    int checked = 0;
                    for (auto offsets : page->positions) {
                        if (cancelled())
                            return;
                        if (++checked % 512 == 0 && globTime.elapsed() >= 1900)
                            break;
                        if (!filter.matchesName(page->bytes.constData() + offsets.name))
                            continue;
                        const auto path = page->path(offsets);
                        if (!filter.matchesPath(path))
                            continue;
                        const QFileInfo file(path);
                        if (!ignored.match(file.fileName()).hasMatch() && allowed(file))
                            consider(path, QString::fromUtf8(page->bytes.constData() + offsets.name), file.isDir(),
                                     true);
                        if (scores.size() >= resultLimit * 2)
                            break;
                    }
                    if (!scores.isEmpty())
                        snapshot();
                    if (page->scanned < pageSize || scores.size() >= resultLimit)
                        break;
                }
            } else if (indexed && !filter.namesOnly && filter.words.join(' ').size() >= 3 &&
                       !settings.onlyBasicIndexing()) {
                if (!scores.isEmpty())
                    snapshot();
                indexSearch(true);
            }
        }
        snapshot();
    }
};

FileSearch::FileSearch(QObject *parent) : QObject(parent), worker(new Worker)
{
    worker->moveToThread(&thread);
    connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    thread.start();
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, [this] {
        QMetaObject::invokeMethod(worker, [this, id = serial.load(), gen = generation, input = pending,
                                           app = pendingDesktopId, skip = exclusions] {
            auto cancelled = [this, id] { return serial != id; };
            if (cancelled())
                return;
            worker->run(input, app, skip, cancelled, [this, id, gen](const QList<Result> &hits) {
                QMetaObject::invokeMethod(this, [this, id, gen, hits] {
                    if (serial == id)
                        Q_EMIT ready(gen, hits);
                });
            });
            QMetaObject::invokeMethod(this, [this, id, gen] {
                if (serial == id)
                    Q_EMIT finished(gen);
            });
        });
    });
}

FileSearch::~FileSearch()
{
    cancel();
    thread.quit();
    thread.wait();
}

void FileSearch::cancel()
{
    ++serial;
    debounce.stop();
    pending.clear();
    pendingDesktopId.clear();
}

void FileSearch::setExclusions(const QStringList &paths)
{
    if (paths == exclusions)
        return;
    cancel();
    QMetaObject::invokeMethod(worker, &Worker::clear);
    exclusions = paths;
}

void FileSearch::search(const QString &text, quint64 current, const QString &desktopId)
{
    ++serial;
    pending = text.trimmed();
    pendingDesktopId = desktopId;
    generation = current;
    debounce.start(pending.isEmpty() ? 0 : 24);
}
