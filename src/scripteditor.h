#pragma once

#include <QStackedWidget>
#include <QVariantMap>

class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

class ScriptEditor final : public QStackedWidget
{
public:
    ScriptEditor();
    void load(const QVariantMap &mappings);
    bool collect(QVariantMap &mappings);
    void focusKey(const QString &key = {});
    bool closePicker();

private:
    struct Row {
        QWidget *widget;
        QLineEdit *key, *path;
    };
    void addRow(const QString &key = {}, const QString &path = {});
    void browse(QLineEdit *field);
    QScrollArea *scroll;
    QVBoxLayout *rows;
    QLabel *validation;
    QList<Row> entries;
    QVariantMap saved;
};
