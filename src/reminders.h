#pragma once

#include "result.h"
#include <QTimer>

class Reminders : public QObject
{
    Q_OBJECT
public:
    explicit Reminders(QObject *parent = nullptr);
    QList<Result> match(const QString &input) const;
    bool activate(const Result &row);

Q_SIGNALS:
    void notify(const QString &message);
    void changed();

private:
    struct Entry {
        QString id, text;
        qint64 due;
        bool timer;
    };
    void check();
    bool save();
    QTimer alarm;
    QList<Entry> entries;
    QString path;
    bool readOnly = false;
};
