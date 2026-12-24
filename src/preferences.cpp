#include "integrations.h"
#include "launcher.h"
#include "scripteditor.h"
#include <LayerShellQt/Window>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSlider>
#include <QStandardPaths>
#include <QWindow>

using Layer = LayerShellQt::Window;

QWidget *Launcher::makeSettings()
{
    auto *pane = new QWidget;
    auto *root = new QVBoxLayout(pane);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(12);
    auto *top = new QHBoxLayout;
    top->setSpacing(4);
    auto *title = new QLabel("Settings");
    title->setStyleSheet("font-size:22px;font-weight:600;");
    top->addWidget(title);
    top->addStretch();
    generalTab = new QPushButton("General");
    scriptsTab = new QPushButton("Scripts");
    scriptsTab->setObjectName("scriptsTab");
    auto *integrationsTab = new QPushButton("Integrations");
    integrationsTab->setObjectName("integrationsTab");
    auto *tabs = new QButtonGroup(pane);
    for (auto *tab : {generalTab, integrationsTab, scriptsTab}) {
        tab->setCheckable(true);
        tabs->addButton(tab);
        top->addWidget(tab);
    }
    top->addStretch();
    auto *done = new QPushButton("Save");
    done->setStyleSheet("background:#96d6ff;color:#162437;font-weight:600;padding:8px 18px;");
    auto *cancel = new QPushButton("Cancel");
    top->addWidget(cancel);
    top->addWidget(done);
    root->addLayout(top);
    connect(done, &QPushButton::clicked, this, &Launcher::saveSettings);
    connect(cancel, &QPushButton::clicked, this, [this] { showPreferences(false); });
    settingsPages = new QStackedWidget;
    root->addWidget(settingsPages, 1);
    auto *general = new QWidget;
    settingsPages->addWidget(general);
    auto *integrations = makeIntegrations();
    settingsPages->addWidget(integrations);
    scriptEditor = new ScriptEditor;
    settingsPages->addWidget(scriptEditor);
    connect(generalTab, &QPushButton::clicked, this, [this] {
        scriptEditor->closePicker();
        settingsPages->setCurrentIndex(0);
    });
    connect(scriptsTab, &QPushButton::clicked, this, [this] {
        scriptEditor->closePicker();
        settingsPages->setCurrentWidget(scriptEditor);
        scriptEditor->focusKey();
    });
    connect(integrationsTab, &QPushButton::clicked, this, [this, integrations] {
        scriptEditor->closePicker();
        settingsPages->setCurrentWidget(integrations);
    });
    new QShortcut(
        QKeySequence(Qt::Key_Escape), pane,
        [this] {
            if (!scriptEditor->closePicker())
                showPreferences(false);
        },
        Qt::WidgetWithChildrenShortcut);
    auto *layout = new QVBoxLayout(general);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto *appearance = new QHBoxLayout;
    auto *labelTint = new QLabel("Glass tint");
    labelTint->setStyleSheet("font-size:14px;font-weight:600;");
    appearance->addWidget(labelTint);
    tint = new QSlider(Qt::Horizontal);
    tint->setAccessibleName("Glass tint");
    tint->setRange(35, 90);
    tint->installEventFilter(this);
    tint->setStyleSheet("QSlider::groove:horizontal {height:4px;background:#93969b;border-radius:2px;}"
                        "QSlider::sub-page:horizontal {background:#e8ebef;} QSlider::handle:horizontal "
                        "{background:white;width:16px;margin:-6px 0;border-radius:8px;}");
    appearance->addWidget(tint, 1);
    auto *value = new QLabel;
    value->setFixedWidth(48);
    value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(tint, &QSlider::valueChanged, this, [this, value](int amount) {
        value->setText(QString::number(amount) + "%");
        update();
    });
    appearance->addWidget(value);
    layout->addLayout(appearance);
    auto *opts = new QGridLayout;
    opts->setVerticalSpacing(14);
    opts->setHorizontalSpacing(20);
    const QList<QPair<QString, QString>> items{{"flat", "Flat instead of glass"}, {"autostart", "Start at login"},
                                               {"files", "Files and folders"},    {"answers", "Instant answers"},
                                               {"web", "Web search links"},       {"learn", "Learn from selections"},
                                               {"history", "Record Ray history"}};
    int i = 0;
    for (const auto &[key, label] : items) {
        auto *box = new QCheckBox(label);
        box->setObjectName(key);
        box->installEventFilter(this);
        flags[key] = box;
        opts->addWidget(box, i / 2, i % 2);
        ++i;
    }
    connect(flags["flat"], &QCheckBox::toggled, tint, &QSlider::setDisabled);
    connect(flags["flat"], &QCheckBox::toggled, this, [this] {
        updateBlur();
        update();
    });
    layout->addLayout(opts);
    layout->addSpacing(4);
    auto *label = new QLabel("Exclude files and folders from search");
    label->setStyleSheet("font-size:14px;font-weight:600;");
    layout->addWidget(label);
    exclusions = new QPlainTextEdit;
    exclusions->setPlaceholderText("One absolute path per line, e.g. ~/Documents/Private");
    exclusions->setStyleSheet("QPlainTextEdit {background:rgba(6,10,21,110);color:white;border:1px solid "
                              "#435069;border-radius:8px;padding:7px;font-size:14px;}");
    auto *validation = new QLabel("Each path must start with / or ~/");
    validation->setStyleSheet("color:#ffbcc8;font-size:12px;");
    validation->setObjectName("validation");
    validation->hide();
    connect(exclusions, &QPlainTextEdit::textChanged, validation, &QWidget::hide);
    exclusions->setMinimumHeight(54);
    exclusions->installEventFilter(this);
    layout->addWidget(exclusions, 1);
    layout->addWidget(validation);
    auto *foot = new QHBoxLayout;
    auto *clear = new QPushButton("Reset ranking");
    auto *reset = new QPushButton("Reset window size");
    foot->addWidget(clear);
    foot->addWidget(reset);
    foot->addStretch();
    layout->addLayout(foot);
    connect(clear, &QPushButton::clicked, this, [this, clear] {
        engine.forget();
        clear->setText("History cleared");
        QTimer::singleShot(1800, clear, [clear] { clear->setText("Reset ranking"); });
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        engine.options.remove("size");
        updateSize();
        if (QGuiApplication::platformName().startsWith("wayland"))
            Layer::get(windowHandle())->setMargins({});
    });
    for (auto *b : {clear, reset, done, cancel})
        b->installEventFilter(this);
    return pane;
}

QWidget *Launcher::makeIntegrations()
{
    auto *pane = new QWidget;
    auto *layout = new QVBoxLayout(pane);
    layout->setContentsMargins(0, 4, 0, 0);
    auto *help =
        new QLabel("Choose which KDE features appear in Ray. You can still launch apps with their integrations off.");
    help->setStyleSheet("color:#cbd1dc;font-size:13px;");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget {background:transparent;}");
    auto *content = new QWidget;
    auto *grid = new QGridLayout(content);
    grid->setContentsMargins(0, 8, 6, 6);
    grid->setHorizontalSpacing(20);
    grid->setVerticalSpacing(14);
    grid->setAlignment(Qt::AlignTop);
    int index = 0;
    for (const auto &entry : Integrations::catalog()) {
        auto *column = new QVBoxLayout;
        column->setSpacing(3);
        auto *box = new QCheckBox(entry.name);
        box->setObjectName(entry.key);
        box->setIcon(QIcon::fromTheme(entry.icon));
        box->setIconSize({19, 19});
        box->setEnabled(entry.installed);
        box->setAccessibleDescription(entry.detail);
        auto *detail = new QLabel(entry.installed ? entry.detail : "Not installed");
        detail->setStyleSheet("color:#bbc3d1;font-size:12px;");
        detail->setWordWrap(true);
        detail->setIndent(26);
        column->addWidget(box);
        column->addWidget(detail);
        column->addStretch();
        grid->addLayout(column, index / 2, index % 2);
        ++index;
        flags.insert(entry.key, box);
    }
    scroll->setWidget(content);
    layout->addWidget(scroll);
    return pane;
}

namespace
{
QString startupFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) +
           "/autostart/io.github.hirusha_adi.ray.desktop";
}
} // namespace

void Launcher::preferences()
{
    if (!isVisible())
        summon();
    showPreferences(true);
}

void Launcher::scriptPreferences(const QString &key)
{
    preferences();
    scriptsTab->setChecked(true);
    settingsPages->setCurrentWidget(scriptEditor);
    scriptEditor->focusKey(key);
}

void Launcher::showPreferences(bool visible)
{
    pendingEnter.stop();
    if (visible)
        mainPane->hide();
    settings->setVisible(visible);
    if (!visible)
        mainPane->show();
    if (visible) {
        generalTab->setChecked(true);
        settingsPages->setCurrentIndex(0);
        scriptEditor->load(engine.options.value("scripts").toMap());
        settings->findChild<QLabel *>("validation")->hide();
        for (auto it = flags.cbegin(); it != flags.cend(); ++it)
            it.value()->setChecked(it.value()->isEnabled() && engine.option(it.key()));
        tint->setValue(engine.options.value("tint", 57).toInt());
        flags["flat"]->setChecked(flat());
        flags["autostart"]->setChecked(QFileInfo::exists(startupFile()));
        exclusions->setPlainText(engine.options.value("exclude").toStringList().join('\n'));
        flags["flat"]->setFocus();
    } else {
        field->setFocus();
    }
    updateBlur();
    update();
}

void Launcher::saveSettings()
{
    QStringList directories;
    for (QString path : exclusions->toPlainText().split('\n', Qt::SkipEmptyParts)) {
        path = path.trimmed();
        if (path == "~" || path.startsWith("~/"))
            path.replace(0, 1, QDir::homePath());
        if (path.isEmpty())
            continue;
        if (!QDir::isAbsolutePath(path)) {
            generalTab->click();
            settings->findChild<QLabel *>("validation")->show();
            exclusions->setFocus();
            return;
        }
        directories << QDir::cleanPath(path);
    }
    directories.removeDuplicates();
    QVariantMap mappings;
    if (!scriptEditor->collect(mappings)) {
        scriptsTab->setChecked(true);
        settingsPages->setCurrentWidget(scriptEditor);
        return;
    }
    engine.options.setValue("scripts", mappings);
    if (engine.options.value("exclude").toStringList() != directories)
        engine.forget();
    engine.options.setValue("exclude", directories);
    for (auto it = flags.cbegin(); it != flags.cend(); ++it)
        if (it.key() != "autostart" && it.value()->isEnabled())
            engine.options.setValue(it.key(), it.value()->isChecked());
    engine.options.setValue("tint", tint->value());
    setFlat(flags["flat"]->isChecked());
    bool success = true;
    QFile startup(startupFile());
    if (flags["autostart"]->isChecked() && !startup.exists()) {
        QDir().mkpath(QFileInfo(startup).absolutePath());
        QString path = QCoreApplication::applicationFilePath();
        // The executable inside an AppImage lives on a temporary mount. Only
        // use the image path when Ray itself is running from that AppDir.
        const QString appDir = qEnvironmentVariable("APPDIR");
        const QFileInfo image(qEnvironmentVariable("APPIMAGE"));
        if (!appDir.isEmpty() && path.startsWith(appDir + '/') && image.isAbsolute() && image.isFile() &&
            image.isExecutable())
            path = image.filePath();
        path.replace("%", "%%").replace("\\", "\\\\\\\\").replace("\"", "\\\"");
        const QByteArray data = "[Desktop Entry]\nType=Application\nName=Ray\nExec=\"" + path.toUtf8() +
                                "\" --background\nIcon=io.github.hirusha_adi.ray\nStartupNotify=false\n";
        success = startup.open(QIODevice::WriteOnly | QIODevice::NewOnly) && startup.write(data) == data.size() &&
                  startup.flush();
    } else if (!flags["autostart"]->isChecked() && startup.exists()) {
        success = startup.remove();
    }
    engine.options.sync();
    engine.reload();
    showPreferences(false);
    setMode(Search::All);
    edit({});
    notify(engine.options.status() != QSettings::NoError ? "Could not save Ray settings"
           : success                                     ? "Settings saved"
                                                         : "Could not update the login item");
}
