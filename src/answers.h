#pragma once

#include "result.h"
#include <QObject>
#include <QProcess>
#include <QTimer>

class Answers : public QObject
{
    Q_OBJECT
public:
    explicit Answers(QObject *parent = nullptr);
    ~Answers() override;

    static bool isExplicitQuery(const QString &text);
    void search(const QString &text, quint64 generation);

Q_SIGNALS:
    void ready(quint64 generation, const QList<Result> &results);

private:
    void finish(bool success);

    QProcess calculator;
    QTimer deadline;
    QTimer debounce;
    quint64 current = 0;
    QString label;
    QStringList arguments;
    bool running = false;
};
