#pragma once

#include <QList>
#include <QSet>
#include <QString>

class QSettings;

namespace Integrations
{
struct Entry {
    QString key, name, icon, detail;
    bool installed = true;
};

const QList<Entry> &catalog();
QSet<QString> disabled(const QSettings &settings);
QString owner(const QString &resultId);
} // namespace Integrations
