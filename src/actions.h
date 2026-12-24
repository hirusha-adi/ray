#pragma once

#include "result.h"
#include <QObject>
#include <QUrl>

namespace Actions
{
QList<Result> match(const QString &text, const QString &aliasId = {});
QList<Result> context(const Result &item);
QString verb(const Result &result);
QString copyText(const Result &result);
QUrl directUrl(const QString &text);
QString makeNote(const QString &text, QString *error);
void copy(const Result &item, bool fileAsUrl = false);
void media(const QString &command, QObject *receiver, std::function<void(QString)> feedback);
} // namespace Actions
