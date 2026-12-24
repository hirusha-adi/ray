#include "history.h"
#include "glob.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
// SQLite's default lower() is ASCII-only. Fold in Qt for consistent Unicode
// matching, and use instr() so filenames containing % or _ are literal.
QString folded(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C).toCaseFolded();
}
} // namespace

History::~History()
{
    if (db.isValid()) {
        const auto connection = db.connectionName();
        db = {};
        QSqlDatabase::removeDatabase(connection);
    }
}

bool History::open(bool create) const
{
    problem.clear();
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString directory = base + "/ray";
    const QString path = directory + "/history.sqlite";
    const auto encoded = QFile::encodeName(path);
    struct stat current{};
    if (db.isOpen()) {
        // SQLite can continue reading a deleted log via its open descriptor.
        // Reopen after a cleanup or restore, even if the name is unchanged.
        if (db.databaseName() == path && ::lstat(encoded.constData(), &current) == 0 && current.st_dev == device &&
            current.st_ino == inode && current.st_uid == geteuid() && !(current.st_mode & (S_IRWXG | S_IRWXO)))
            return true;
        db.close();
    }
    const QFileInfo info(path);
    constexpr auto privateMode = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (base.isEmpty() || QFileInfo(directory).isSymLink() || info.isSymLink() ||
        (info.exists() && (!info.isFile() || info.ownerId() != geteuid()))) {
        problem = "The history location is unavailable.";
        return false;
    }
    if (!info.exists()) {
        if (!create)
            return false;
        // SQLite otherwise creates the database using the process umask.
        QFile file(path);
        if (!QDir().mkpath(directory) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly, privateMode)) {
            problem = "Could not create the history file.";
            return false;
        }
    } else if (!QFile::setPermissions(path, privateMode)) {
        problem = "Could not secure the history file.";
        return false;
    }

    if (!db.isValid()) {
        if (!QSqlDatabase::isDriverAvailable("QSQLITE")) {
            problem = "The Qt SQLite driver is unavailable.";
            return false;
        }
        db = QSqlDatabase::addDatabase("QSQLITE", QUuid::createUuid().toString());
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=75");
    }
    db.setDatabaseName(path);
    if (::lstat(encoded.constData(), &current) != 0 || !S_ISREG(current.st_mode) || current.st_uid != geteuid()) {
        problem = "The history location is unavailable.";
        return false;
    }
    if (!db.open()) {
        problem = db.lastError().text();
        return false;
    }
    device = current.st_dev;
    inode = current.st_ino;

    QSqlQuery q(db);
    if (!q.exec("PRAGMA secure_delete=ON") ||
        !q.exec("CREATE TABLE IF NOT EXISTS activity (id INTEGER PRIMARY KEY, stamp INTEGER, "
                "title TEXT, verb TEXT, query TEXT, icon TEXT, mode INTEGER, searchable TEXT)")) {
        problem = q.lastError().text();
        db.close();
        return false;
    }
    return true;
}

bool History::append(const QString &title, const QString &verb, const QString &query, const QString &icon, int mode)
{
    if (!open(true))
        return false;
    QSqlQuery q(db);
    q.prepare("INSERT INTO activity(stamp,title,verb,query,icon,mode,searchable) VALUES (?,?,?,?,?,?,?)");
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.addBindValue(title);
    q.addBindValue(verb);
    q.addBindValue(query);
    q.addBindValue(icon);
    q.addBindValue(mode);
    q.addBindValue(folded(title + '\n' + verb + '\n' + query));
    if (q.exec())
        return true;
    problem = q.lastError().text();
    return false;
}

QList<Result> History::items(const QString &filter, int limit) const
{
    QList<Result> rows;
    if (!open(false) || limit <= 0)
        return rows;
    QSqlQuery q(db);
    q.setForwardOnly(true);
    const QString text = filter.trimmed();
    std::optional<Glob> pattern;
    if (Glob::hasPattern(text) && !pattern.emplace(text).isValid())
        return rows;
    const QString needle = pattern ? QString() : folded(text);
    QString sql = "SELECT id,stamp,title,verb,query,icon,mode FROM activity ";
    if (!needle.isEmpty())
        sql += "WHERE instr(searchable,?)>0 ";
    q.prepare(sql + "ORDER BY id DESC LIMIT ?");
    if (!needle.isEmpty())
        q.addBindValue(needle);
    // For globs, stream until one more matching row than the page size.
    // Limiting the SQL rows first would hide older, sparse matches.
    q.addBindValue(pattern ? -1 : qint64(limit) + 1);
    if (!q.exec()) {
        problem = q.lastError().text();
        return rows;
    }

    const QLocale locale;
    while (q.next()) {
        const QString title = q.value(2).toString();
        const QString verb = q.value(3).toString();
        const QString query = q.value(4).toString();
        if (pattern && !pattern->matches(title) && !pattern->matches(verb) &&
            (query.isEmpty() || !pattern->matches(query)))
            continue;
        if (rows.size() == limit) {
            rows.append({"history-more", "Show older activity", {}, "go-down", "History", {}, 90});
            break;
        }
        const auto stamp = QDateTime::fromMSecsSinceEpoch(q.value(1).toLongLong());
        QStringList detail{verb};
        if (!query.isEmpty() && query != title)
            detail.append(query);
        detail.append(locale.toString(stamp, QLocale::ShortFormat));
        rows.append({"history-entry:" + q.value(6).toString() + ':' + q.value(0).toString(), title,
                     detail.join("  ·  "), q.value(5).toString(), "History", query, 90});
    }
    if (q.lastError().isValid())
        problem = q.lastError().text();
    return rows;
}

bool History::clear()
{
    if (!open(false))
        return problem.isEmpty(); // Clearing an unused log must not create it.
    QSqlQuery q(db);
    // secure_delete overwrites the deleted contents in the database, including
    // overflow pages. SQLite commits the deletion as a single transaction.
    if (q.exec("DELETE FROM activity"))
        return true;
    problem = q.lastError().text();
    return false;
}
