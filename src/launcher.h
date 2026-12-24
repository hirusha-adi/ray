#pragma once

#include "search.h"
#include <QWidget>

class QLabel;
class QSlider;
class QLineEdit;
class QListView;
class QToolButton;
class QPlainTextEdit;
class QCheckBox;
class QPushButton;
class QStackedWidget;
class ScriptEditor;
class Preview;
class ResultModel;

class Launcher : public QWidget
{
    Q_OBJECT
public:
    explicit Launcher(QWidget *parent = nullptr);
    void summon();
    void toggle();
    void preferences();
    void setFlat(bool enabled);
    bool flat() const { return isFlat; }
    void notify(const QString &message);
Q_SIGNALS:
    void appearanceChanged(bool flat);
    void notification(const QString &message);

protected:
    bool eventFilter(QObject *target, QEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void hideEvent(QHideEvent *) override;
    void showEvent(QShowEvent *) override;
    void changeEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;

private:
    bool paintFlat() const;
    void updateBlur();
    void refresh();
    void replace(const QList<Result> &rows);
    void showRows(const QList<Result> &rows);
    void setMode(Search::Mode value);
    void select(int index);
    Result current() const;
    void updateFooter();
    void execute(Result row);
    void builtin(const Result &row);
    void quickActions();
    void back();
    void previewItem();
    void assign();
    void saveAlias();
    void reveal(const Result &item);
    void launchTool(const QString &program, const QStringList &arguments);
    void showPreferences(bool visible);
    QWidget *makeSettings();
    QWidget *makeIntegrations();
    void scriptPreferences(const QString &key = {});
    void saveSettings();
    void edit(QString value);
    void updateSize();

    Search engine;
    Search::Mode mode = Search::All;
    Result target, aliasTarget, scopedApp;
    QList<Result> lastRows, contextual;
    QLineEdit *field;
    QLabel *heading, *empty, *notice;
    QToolButton *gear;
    QToolButton *clearHistory;
    QWidget *mainPane, *settings, *footer, *modes;
    QList<QToolButton *> buttons;
    QListView *list;
    ResultModel *model;
    Preview *preview;
    QSlider *tint;
    QPlainTextEdit *exclusions;
    QPushButton *generalTab, *scriptsTab;
    QStackedWidget *settingsPages;
    ScriptEditor *scriptEditor;
    QHash<QString, QCheckBox *> flags;
    QTimer noticeTimer, pendingEnter, noMatches;
    QString savedInput, chosen;
    quint64 session = 0;
    bool isFlat = false, navigating = false, dragging = false, resizing = false;
    QPoint startPoint;
    QSize startSize;
    QMargins startMargins;
};
