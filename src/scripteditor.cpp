#include "scripteditor.h"
#include "scripts.h"

#include <QDir>
#include <QFileSystemModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

ScriptEditor::ScriptEditor()
{
    auto *form = new QWidget;
    addWidget(form);
    auto *layout = new QVBoxLayout(form);
    layout->setContentsMargins(0, 6, 0, 0);
    layout->setSpacing(12);
    auto *header = new QHBoxLayout;
    auto *title = new QLabel("Bash shortcuts");
    title->setStyleSheet("font-size:17px;font-weight:600;");
    header->addWidget(title);
    header->addStretch();
    auto *add = new QPushButton("+ Add shortcut");
    add->setObjectName("addScript");
    add->setStyleSheet("QPushButton {background:rgba(150,214,255,30);color:#bfe6ff;font-weight:600;}"
                       "QPushButton:hover {background:rgba(150,214,255,54);}");
    header->addWidget(add);
    connect(add, &QPushButton::clicked, this, [this] {
        addRow();
        entries.last().key->setFocus();
    });
    layout->addLayout(header);
    auto *help = new QLabel("Type @ in Ray to see your shortcuts. To run one, type its full name and press Enter.");
    help->setWordWrap(true);
    help->setStyleSheet("color:#cbd1dc;font-size:13px;");
    layout->addWidget(help);
    auto *labels = new QHBoxLayout;
    labels->setSpacing(8);
    auto *key = new QLabel("Shortcut");
    key->setFixedWidth(132);
    labels->addWidget(key);
    labels->addWidget(new QLabel("Bash script"), 1);
    layout->addLayout(labels);
    scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget {background:transparent;}"
                          "QLineEdit {background:rgba(6,10,21,110);border:1px solid #435069;border-radius:7px;"
                          "padding:8px;font-size:14px;placeholder-text-color:#adb6c5;}"
                          "QLineEdit:focus {border-color:#96d6ff;}");
    auto *container = new QWidget;
    rows = new QVBoxLayout(container);
    rows->setContentsMargins(0, 0, 6, 0);
    rows->setSpacing(8);
    rows->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    layout->addWidget(scroll, 1);
    validation = new QLabel;
    validation->setTextFormat(Qt::PlainText);
    validation->setWordWrap(true);
    validation->setStyleSheet("color:#ffbcc8;font-size:13px;");
    validation->hide();
    layout->addWidget(validation);
    auto *note =
        new QLabel("Only add scripts you trust. They run as your user in the script’s folder, without a terminal.");
    note->setWordWrap(true);
    note->setStyleSheet("color:#cbd1dc;font-size:13px;");
    layout->addWidget(note);
}

void ScriptEditor::load(const QVariantMap &mappings)
{
    closePicker();
    for (const auto &row : std::as_const(entries))
        delete row.widget;
    entries.clear();
    saved = mappings;
    validation->hide();
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        addRow(it.key(), it.value().toString());
    if (entries.isEmpty())
        addRow();
}

void ScriptEditor::addRow(const QString &key, const QString &path)
{
    auto *row = new QWidget;
    auto *line = new QHBoxLayout(row);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(8);
    auto *name = new QLineEdit(key);
    name->setObjectName("scriptKey");
    name->setAccessibleName("Shortcut");
    name->setPlaceholderText("@test");
    name->setFixedWidth(132);
    auto *file = new QLineEdit(path);
    file->setObjectName("scriptPath");
    file->setAccessibleName("Bash script path");
    file->setPlaceholderText("~/Scripts/test.sh");
    file->setMinimumWidth(100);
    auto *choose = new QPushButton("Browse…");
    choose->setObjectName("browseScript");
    auto *remove = new QPushButton("×");
    remove->setObjectName("removeScript");
    remove->setAccessibleName("Remove shortcut");
    remove->setToolTip("Remove shortcut");
    remove->setStyleSheet("QPushButton {font-size:20px;padding:2px 8px;} QPushButton:hover {color:#ffbcc8;}");
    line->addWidget(name);
    line->addWidget(file, 1);
    line->addWidget(choose);
    line->addWidget(remove);
    rows->addWidget(row);
    row->show();
    if (isVisible())
        QTimer::singleShot(0, row, [this, row] { scroll->ensureWidgetVisible(row); });
    entries.append({row, name, file});
    for (auto *edit : {name, file}) {
        connect(edit, &QLineEdit::textChanged, validation, &QWidget::hide);
        connect(edit, &QLineEdit::textChanged, edit, &QWidget::setToolTip);
        edit->setToolTip(edit->text());
    }
    connect(choose, &QPushButton::clicked, this, [this, file] { browse(file); });
    connect(remove, &QPushButton::clicked, this, [this, row] {
        entries.removeIf([row](const Row &entry) { return entry.widget == row; });
        row->hide();
        row->deleteLater();
        validation->hide();
    });
}

void ScriptEditor::focusKey(const QString &key)
{
    for (const auto &entry : std::as_const(entries)) {
        if (key.isEmpty() || entry.key->text() == key ||
            (entry.key->text().isEmpty() && entry.path->text().isEmpty())) {
            if (entry.key->text().isEmpty())
                entry.key->setText(key);
            (key.isEmpty() ? entry.key : entry.path)->setFocus();
            return;
        }
    }
    addRow(key);
    entries.last().path->setFocus();
}

bool ScriptEditor::collect(QVariantMap &mappings)
{
    closePicker();
    auto fail = [this](QLineEdit *field, const QString &message) {
        validation->setText(message);
        validation->show();
        field->setFocus();
        scroll->ensureWidgetVisible(field);
        return false;
    };
    for (const auto &entry : std::as_const(entries)) {
        const auto input = entry.key->text().trimmed();
        const auto path = entry.path->text();
        if (input.isEmpty() && path.isEmpty())
            continue;
        const auto key = Scripts::key(input);
        if (key.isEmpty())
            return fail(
                entry.key,
                "Start with @ and a letter or number. Use up to 64 letters, digits, dots, dashes or underscores.");
        if (mappings.contains(key))
            return fail(entry.key, key + " is already assigned. Choose another shortcut.");
        // An unplugged drive must not prevent saving unrelated settings.
        if (!saved.contains(key) || saved.value(key).toString() != path) {
            if (const auto problem = Scripts::validateFile(path); !problem.isEmpty())
                return fail(entry.path, problem);
        }
        mappings.insert(key, path);
    }
    return true;
}

// Keep browsing inside the layer surface. A separate file dialog can end up
// underneath an overlay, and a focus change normally dismisses Ray.
void ScriptEditor::browse(QLineEdit *field)
{
    auto *picker = new QWidget;
    auto *layout = new QVBoxLayout(picker);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *bar = new QHBoxLayout;
    auto *back = new QPushButton("Back");
    auto *up = new QPushButton("Up");
    auto *location = new QLabel;
    location->setTextFormat(Qt::PlainText);
    auto *select = new QPushButton("Choose");
    bar->addWidget(back);
    bar->addWidget(up);
    bar->addWidget(location, 1);
    bar->addWidget(select);
    layout->addLayout(bar);
    auto *list = new QListView;
    list->setObjectName("scriptFiles");
    list->setAccessibleName("Choose a Bash script");
    list->setUniformItemSizes(true);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setStyleSheet("QListView::item {padding:6px;} QListView::item:selected {background:rgba(150,214,255,48);}");
    auto *model = new QFileSystemModel(list);
    model->setOption(QFileSystemModel::DontUseCustomDirectoryIcons);
    model->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    model->sort(0);
    list->setModel(model);
    layout->addWidget(list, 1);
    addWidget(picker);
    setCurrentWidget(picker);
    auto open = [=](const QString &folder) {
        list->setRootIndex(model->setRootPath(folder));
        location->setText(
            location->fontMetrics().elidedText(folder, Qt::ElideMiddle, qMax(120, picker->width() - 250)));
        location->setToolTip(folder);
        up->setEnabled(folder != "/");
        list->clearSelection();
        list->setCurrentIndex({});
        list->setFocus();
    };
    auto choose = [=, this](const QModelIndex &index) {
        if (!index.isValid())
            return;
        if (model->isDir(index))
            return open(model->filePath(index));
        field->setText(model->filePath(index));
        closePicker();
        field->setFocus();
    };
    connect(list, &QListView::activated, picker, choose);
    connect(select, &QPushButton::clicked, picker, [=] { choose(list->currentIndex()); });
    connect(up, &QPushButton::clicked, picker, [=] { open(QFileInfo(model->rootPath()).absolutePath()); });
    connect(back, &QPushButton::clicked, picker, [this, field] {
        closePicker();
        field->setFocus();
    });
    const auto path = Scripts::path(field->text());
    const QFileInfo info(path);
    open(path.isEmpty() || !info.absoluteDir().exists() ? QDir::homePath() : info.isDir() ? path : info.absolutePath());
}

bool ScriptEditor::closePicker()
{
    if (currentIndex() == 0)
        return false;
    auto *picker = currentWidget();
    setCurrentIndex(0);
    removeWidget(picker);
    picker->deleteLater();
    return true;
}
