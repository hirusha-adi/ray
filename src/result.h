#pragma once

#include <QList>
#include <QString>

struct Result {
    QString id, title, subtitle, icon, category, payload;
    double score = 0;
    bool directMatch = false; // The provider recognized the query even if the title differs.
};

Q_DECLARE_TYPEINFO(Result, Q_RELOCATABLE_TYPE);
