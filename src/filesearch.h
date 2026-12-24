#pragma once

#include "result.h"

#include <QObject>
#include <QThread>
#include <QTimer>
#include <atomic>

class FileSearch final : public QObject
{
    Q_OBJECT

public:
    explicit FileSearch(QObject *parent = nullptr);
    ~FileSearch() override;
    void setExclusions(const QStringList &absolutePaths);
    void cancel();
    void search(const QString &text, quint64 generation, const QString &desktopId = {});

Q_SIGNALS:
    // Each update replaces the entire Files group for this generation.
    void ready(quint64 generation, const QList<Result> &results);
    void finished(quint64 generation);

private:
    class Worker;
    QThread thread;
    Worker *worker;
    std::atomic<quint64> serial = 0;
    QStringList exclusions;
    QTimer debounce;
    QString pending;
    QString pendingDesktopId;
    quint64 generation = 0;
};
