#include "reminders.h"
#include "glob.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <optional>
#include <unistd.h>

namespace
{
constexpr auto insensitive = QRegularExpression::CaseInsensitiveOption;
constexpr int maxSeconds = 365 * 86400;
constexpr int maxCount = 256;
constexpr int maxLength = 500;
constexpr int maxBytes = 2 * 1024 * 1024;
constexpr qint64 maxDue = 253402300799999; // End of year 9999 UTC.

bool usableLocation(const QString &path)
{
    // A FIFO in the data directory would block the GUI before the tray starts.
    const QFileInfo info(path);
    return !path.isEmpty() && !QFileInfo(info.absolutePath()).isSymLink() && !info.isSymLink() &&
           (!info.exists() || (info.isFile() && info.ownerId() == geteuid()));
}

QString when(qint64 ms)
{
    return QDateTime::fromMSecsSinceEpoch(ms).toString("ddd d MMM yyyy, HH:mm:ss");
}

struct Request {
    int seconds = 0;
    QString text;
    bool timer = false;
};

Request parse(const QString &query)
{
    static const QRegularExpression syntax(
        R"(^(timer|remind(?: me)?|reminder) (?:in |for )?(\d{1,8}) *(s(?:ec(?:ond)?s?)?|m(?:in(?:ute)?s?)?|h(?:ou)?rs?|h|days?|d)(?: (.+))?$)",
        insensitive);
    const auto m = syntax.match(query);
    if (!m.hasMatch())
        return {};
    const auto unit = m.captured(3).front().toLower();
    const auto multiplier = unit == 'd' ? 86400 : unit == 'h' ? 3600 : unit == 'm' ? 60 : 1;
    const auto duration = m.captured(2).toLongLong() * multiplier;
    const bool timer = m.captured(1).compare("timer", Qt::CaseInsensitive) == 0;
    auto text = m.captured(4);
    if (text.isEmpty() && timer)
        text = "Timer";
    if (text.isEmpty() || text.size() > maxLength || duration < 1 || duration > maxSeconds)
        return {};
    return {int(duration), text, timer};
}

bool fuzzy(const QString &text, const QString &needle)
{
    qsizetype pos = 0;
    for (auto ch : needle) {
        pos = text.indexOf(ch, pos, Qt::CaseInsensitive);
        if (pos < 0)
            return false;
        ++pos;
    }
    return true;
}
} // namespace

Reminders::Reminders(QObject *parent) : QObject(parent)
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!data.isEmpty())
        path = data + "/ray/reminders.json";
    readOnly = !usableLocation(path);
    QFile file(path);
    if (!readOnly && file.exists()) {
        if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) {
            readOnly = true;
        } else {
            const auto bytes = file.read(maxBytes + 1);
            const auto doc = QJsonDocument::fromJson(bytes);
            const auto list = doc.array();
            readOnly = bytes.size() > maxBytes || file.error() != QFileDevice::NoError || !doc.isArray() ||
                       list.size() > maxCount;
            QSet<QUuid> ids;
            for (auto value : list) {
                auto obj = value.toObject();
                Entry entry{obj["id"].toString(), obj["text"].toString(), obj["due"].toInteger(),
                            obj["timer"].toBool()};
                const QUuid id(entry.id);
                if (readOnly || id.isNull() || ids.contains(id) || entry.text.isEmpty() ||
                    entry.text.size() > maxLength || entry.due <= 0 || entry.due > maxDue || !obj["timer"].isBool()) {
                    readOnly = true;
                    entries.clear();
                    break;
                }
                ids.insert(id);
                entries.append(entry);
            }
        }
    }
    alarm.setSingleShot(true);
    connect(&alarm, &QTimer::timeout, this, &Reminders::check);
    // Let the tray connect before delivering overdue reminders on startup.
    QTimer::singleShot(0, this, [this] {
        if (readOnly)
            Q_EMIT notify("Could not read Ray reminders. Existing data was left unchanged.");
        else
            check();
    });
}

bool Reminders::save()
{
    QJsonArray list;
    for (const auto &e : std::as_const(entries))
        list.append(QJsonObject{{"id", e.id}, {"text", e.text}, {"due", e.due}, {"timer", e.timer}});
    QSaveFile file(path);
    auto bytes = QJsonDocument(list).toJson(QJsonDocument::Compact);
    if (!readOnly && usableLocation(path) && QDir().mkpath(QFileInfo(path).absolutePath()) &&
        file.open(QIODevice::WriteOnly) && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
        file.write(bytes) == bytes.size() && file.commit())
        return true;
    Q_EMIT notify("Could not save reminders. Check the permissions and free space in your data folder.");
    return false;
}

void Reminders::check()
{
    alarm.stop();
    const auto now = QDateTime::currentMSecsSinceEpoch();
    qint64 wait = 5000; // Recheck wall time after suspend or a clock change.
    QStringList due;
    entries.removeIf([&](const Entry &e) {
        if (e.due > now) {
            wait = qMin(wait, e.due - now);
            return false;
        }
        due.append((e.timer ? "Timer finished  ·  " : "Reminder  ·  ") + e.text);
        return true;
    });
    if (!entries.isEmpty())
        alarm.start(int(wait));
    if (due.isEmpty())
        return;
    save();
    Q_EMIT changed();
    for (const auto &message : due)
        Q_EMIT notify(message);
}

QList<Result> Reminders::match(const QString &input) const
{
    const auto query = input.simplified();
    if (query.isEmpty())
        return {};
    static const QRegularExpression scope(R"(^(?:(cancel) )?(?:/|kind:)?(reminders?|timers?)(?: (.*))?$)", insensitive);
    static const QRegularExpression command(R"(^(?:timer|remind(?: me)?|reminder)(?: |$))", insensitive);
    const auto m = scope.match(query);
    const bool cancel = m.hasCaptured(1);
    const bool timers = m.captured(2).startsWith("timer", Qt::CaseInsensitive);
    QList<Result> rows;
    if (command.match(query).hasMatch()) {
        const auto request = parse(query);
        if (request.seconds) {
            const auto due = QDateTime::currentMSecsSinceEpoch() + qint64(request.seconds) * 1000;
            return {{"reminder:add", request.timer ? "Start " + query : "Remind me  ·  " + request.text, when(due),
                     "appointment-new", "Actions", query, 100}};
        }
        const QString hint = "Try “remind 10m check oven” or “timer 5m”  ·  1 second to 365 days";
        rows.append({"reminder:invalid", "Set a reminder or timer", hint, "appointment-new", "Actions", query, 75});
    }
    const auto needle = m.hasMatch() ? m.captured(3) : query;
    std::optional<Glob> pattern;
    if (!cancel && Glob::hasPattern(needle))
        pattern.emplace(needle);
    if (!pattern && !m.hasMatch() && needle.size() < 2)
        return rows;
    for (const auto &e : entries) {
        if (timers && !e.timer)
            continue;
        const bool exact = pattern ? pattern->matches(e.text) : e.text.contains(needle, Qt::CaseInsensitive);
        if (!exact && (pattern || cancel || needle.size() < 3 || !fuzzy(e.text, needle)))
            continue;
        rows.append({(cancel ? "reminder:cancel:" : "reminder:item:") + e.id, cancel ? "Cancel  ·  " + e.text : e.text,
                     when(e.due), cancel ? "edit-delete" : "appointment-soon", cancel ? "Actions" : "Reminders",
                     cancel ? query : QString(),
                     cancel         ? 100.
                     : m.hasMatch() ? 90.
                     : exact        ? 76.
                                    : 49.});
    }
    return rows;
}

bool Reminders::activate(const Result &row)
{
    if (!row.id.startsWith("reminder:"))
        return false;
    const auto previous = entries;
    QString message;
    if (row.id == "reminder:invalid") {
        Q_EMIT notify(row.subtitle);
        return true;
    }
    if (row.id == "reminder:add") {
        const auto r = parse(row.payload);
        if (!r.seconds || entries.size() >= maxCount) {
            Q_EMIT notify(r.seconds ? "Ray already has 256 reminders" : "Enter a valid reminder and duration");
            return true;
        }
        const auto due = QDateTime::currentMSecsSinceEpoch() + qint64(r.seconds) * 1000;
        entries.append({QUuid::createUuid().toString(QUuid::WithoutBraces), r.text, due, r.timer});
        std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) { return a.due < b.due; });
        message = "Scheduled  ·  " + when(due);
    } else {
        const auto id = row.id.section(':', 2);
        auto it = std::find_if(entries.begin(), entries.end(), [&](const auto &e) { return e.id == id; });
        if (it == entries.end()) {
            Q_EMIT notify("That reminder has already finished or been cancelled");
            return true;
        }
        if (row.id != "reminder:cancel:" + id) {
            Q_EMIT notify(it->text + "  ·  " + when(it->due));
            return true;
        }
        message = "Cancelled  ·  " + it->text;
        entries.erase(it);
    }
    if (!save()) {
        entries = previous;
        return true;
    }
    check();
    Q_EMIT changed();
    Q_EMIT notify(message);
    return true;
}
