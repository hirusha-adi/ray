#pragma once

#include "result.h"
#include <QSqlDatabase>

class History
{
    Q_DISABLE_COPY_MOVE(History)
public:
    explicit History() = default;
    ~History();

    bool append(const QString &title, const QString &verb, const QString &query, const QString &icon, int mode);
    QList<Result> items(const QString &filter, int limit = 250) const;
    bool clear();
    QString error() const { return problem; }

private:
    bool open(bool create) const;
    mutable QSqlDatabase db;
    mutable quint64 device = 0, inode = 0;
    mutable QString problem;
};
