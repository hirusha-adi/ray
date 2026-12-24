#pragma once

#include "result.h"

#include <QObject>
#include <QSet>
#include <memory>

class DesktopSearch : public QObject
{
    Q_OBJECT

public:
    explicit DesktopSearch(QObject *parent = nullptr);
    ~DesktopSearch() override;

    void search(const QString &text, quint64 generation, const QString &scope = {});
    void dismiss();
    void activate(const Result &result);
    QList<Result> actionsFor(const QString &desktopID) const;
    void setDisabledIntegrations(const QSet<QString> &disabled);
    void setExclusions(const QStringList &absolutePaths);

signals:
    void ready(quint64 generation, const QList<Result> &results);
    void error(const QString &message);

private:
    void publish();
    void reloadApps();

    struct State;
    std::unique_ptr<State> d;
};
