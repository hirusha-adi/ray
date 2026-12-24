#pragma once
#include "result.h"
#include <QWidget>

class QProcess;
class QLabel;
class QPlainTextEdit;

// Decode untrusted documents outside the resident process.
int renderPreview(const QString &path);

class Preview : public QWidget
{
    Q_OBJECT
public:
    explicit Preview(QWidget *parent);
    ~Preview() override;
    void display(const Result &item);
    void reset();

private:
    QProcess *decoder = nullptr;
    QLabel *name, *details, *picture;
    QPlainTextEdit *body;
};
