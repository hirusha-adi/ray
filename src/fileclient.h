#pragma once

#include "result.h"
#include <QProcess>
#include <QTimer>

// Keep Baloo's memory mappings and potentially blocking filesystem calls
// outside the launcher. Reuse the worker between keystrokes and short visits.
class FileClient final : public QObject
{
    Q_OBJECT
public:
    explicit FileClient(QObject *parent = nullptr);
    ~FileClient() override;
    void setExclusions(const QStringList &paths);
    void cancel();
    bool isSearching() const { return active; }
    void search(const QString &text, quint64 generation, const QString &app = {});
Q_SIGNALS:
    void ready(quint64 generation, const QList<Result> &rows);
    void error(const QString &reason);

private:
    void stop();
    QProcess *process = nullptr;
    QTimer timeout, idle;
    QStringList exclusions;
    quint64 current = 0;
    bool active = false;
};

int fileWorker();
