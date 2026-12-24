#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// Shell-style patterns for labels and path components. All expansion is local.
// No shell, environment substitution or user-supplied regular expressions.
class Glob
{
public:
    static bool hasPattern(QStringView text);
    static QString fold(QString text);
    explicit Glob(const QString &pattern);
    bool isValid() const { return !alternatives.isEmpty(); }
    bool matches(const QString &value) const;
    bool matchesFolded(const QString &value) const;
    bool matchesFoldedUtf8(const char *name) const;
    bool matchesPath(const QString &relativePath) const;

private:
    struct Alternative {
        QByteArray pattern;
        QList<QByteArray> components;
    };
    QList<Alternative> alternatives;
    bool expand(const QString &pattern, int depth);
};
