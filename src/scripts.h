#pragma once

#include <QString>
#include <functional>

class QObject;

namespace Scripts
{
QString key(const QString &input);
QString path(const QString &value);
QString validateFile(const QString &value);
// Return an immediate validation error, or report a later failure through failed.
QString run(const QString &value, QObject *parent, std::function<void(QString)> failed);
} // namespace Scripts
