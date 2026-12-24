#pragma once

#include "glob.h"
#include "history.h"
#include "result.h"
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <optional>

class DesktopSearch;
class FileClient;
class KFilePlacesModel;
class Answers;
class Reminders;

class Search : public QObject
{
    Q_OBJECT
public:
    enum Mode { All, Apps, Files, Commands, Clipboard, Activity };
    explicit Search(QObject *parent = nullptr);
    void query(QString input, Mode mode, const QString &desktopId = {});
    void cancel(bool dismiss = false);
    void reload();
    void remember(const Result &result);
    void forget();
    void activateDesktop(const Result &row);
    bool activateReminder(const Result &row);
    bool activateScript(const Result &row);
    QList<Result> context(const Result &item) const;
    bool option(const QString &key) const { return options.value(key, true).toBool(); }
    bool integrated(const QString &key) const { return !disabled.contains(key); }
    QString aliasFor(const QString &id) const;
    bool setAlias(const QString &id, const QString &key);
    bool clearHistory();
    void record(const Result &item, QString verb = {});
    void moreHistory();
    bool viewingHistory() const { return mode == Activity; }
    bool searchingFiles() const;
    QSettings options;
    quint64 generation() const { return serial; }
Q_SIGNALS:
    void changed(const QList<Result> &rows);
    void error(const QString &message);
    void notification(const QString &message);
    void remindersChanged();

private:
    void clipboard();
    void searchPlaces(const QString &input);
    void publish();
    History history;
    int historyLimit = 250;
    QTimer fallbackTimer;
    bool showFallback = false;
    DesktopSearch *desktop;
    FileClient *files;
    KFilePlacesModel *places = nullptr;
    Answers *answers;
    Reminders *reminders;
    quint64 serial = 0;
    Mode mode = All;
    QString text, filter, alias;
    std::optional<Glob> pattern;
    QList<Result> local, applications, documents, calculated;
    QVariantMap aliases, usage;
    QSet<QString> disabled;
    bool batching = false;
};
