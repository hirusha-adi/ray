#include "launcher.h"
#include "actions.h"
#include "integrations.h"
#include "preview.h"
#include "scripts.h"
#include <KApplicationTrader>
#include <KIO/ApplicationLauncherJob>
#include <KIO/CommandLauncherJob>
#include <KIO/OpenUrlJob>
#include <KService>
#include <KWindowEffects>
#include <LayerShellQt/Window>
#include <QAbstractListModel>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QDir>
#include <QDrag>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSlider>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QUrlQuery>
#include <QWindow>

using Layer = LayerShellQt::Window;
namespace
{
constexpr int pad = 14;
constexpr int rowHeight = 56;

QFont fontAt(int size, QFont::Weight weight = QFont::Normal)
{
    QFont f = QApplication::font();
    f.setPixelSize(size);
    f.setWeight(weight);
    return f;
}

QIcon glyph(const QString &key, const QColor &color = QColor("#d6d9e0"))
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.scale(2, 2);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (key == "search") {
        p.drawEllipse(QPointF(10, 10), 7, 7);
        p.drawLine(15, 15, 21, 21);
    } else if (key == "settings") {
        for (int i = 0; i < 2; ++i) {
            int x = 8 + i * 8, y = 7 + i * 10;
            p.drawLine(3, y, x - 3, y);
            p.drawEllipse(QPointF(x, y), 2.7, 2.7);
            p.drawLine(x + 3, y, 21, y);
        }
    } else if (key == "Apps") {
        for (int i : {3, 14})
            for (int j : {3, 14})
                p.drawRoundedRect(i, j, 7, 7, 1.7, 1.7);
    } else if (key == "Files") {
        p.drawPolygon(QPolygonF{{2, 5}, {9, 5}, {12, 8}, {22, 8}, {22, 20}, {2, 20}});
    } else if (key == "Actions") {
        p.drawPolygon(QPolygonF{{14, 2}, {4, 14}, {11, 14}, {10, 22}, {20, 10}, {13, 10}});
    } else if (key == "History") {
        p.drawArc(QRectF(3, 3, 18, 18), 155 * 16, -292 * 16);
        p.drawPolyline(QPolygonF{{2, 4}, {3, 10}, {9, 9}});
        p.drawPolyline(QPolygonF{{12, 7}, {12, 12}, {16, 14}});
    } else if (key == "Clipboard") {
        p.drawRoundedRect(5, 4, 14, 17, 2, 2);
        p.drawRoundedRect(9, 2, 6, 4, 1, 1);
        p.drawLine(9, 11, 15, 11);
        p.drawLine(9, 15, 13, 15);
    } else {
        p.drawEllipse(QPointF(12, 12), 9, 9);
        p.drawLine(8, 12, 16, 12);
        p.drawLine(12, 8, 12, 16);
    }
    return QIcon(pm);
}

QIcon resultIcon(const Result &item)
{
    static QHash<QString, QIcon> cache;
    if (auto it = cache.constFind(item.icon); it != cache.cend())
        return *it;
    auto icon = item.icon.startsWith('/') ? QIcon(item.icon) : QIcon::fromTheme(item.icon);
    if (icon.isNull())
        icon = glyph("search");
    if (cache.size() >= 256)
        cache.clear();
    cache.insert(item.icon, icon);
    return icon;
}

QString labelFor(const Result &row)
{
    if (row.id.startsWith("settings:"))
        return "Settings";
    if (row.id.startsWith("window:"))
        return "Window";
    if (row.id.startsWith("tab:"))
        return "Tab";
    if (row.id.startsWith("session:"))
        return "Kate session";
    if (row.id.startsWith("profile:"))
        return "Konsole profile";
    if (row.id.startsWith("place:"))
        return "Dolphin";
    if (row.id.startsWith("contact:"))
        return "Contact";
    if (row.id.startsWith("event:"))
        return "Calendar";
    if (row.id.startsWith("history:"))
        return "History";
    if (row.id.startsWith("bookmark:"))
        return "Bookmark";
    if (row.category == "Files")
        return row.icon.startsWith("folder") ? "Folder" : "File";
    return row.category.endsWith('s') ? row.category.chopped(1) : row.category;
}
} // namespace

class ResultModel final : public QAbstractListModel
{
public:
    explicit ResultModel(QObject *parent) : QAbstractListModel(parent) {}
    QList<Result> rows;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows.size(); }
    QVariant data(const QModelIndex &idx, int role) const override
    {
        if (idx.row() < 0 || idx.row() >= rows.size())
            return {};
        const auto &item = rows.at(idx.row());
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
            return item.title;
        if (role == Qt::AccessibleDescriptionRole)
            return item.subtitle;
        return {};
    }
    void replace(const QList<Result> &values)
    {
        beginResetModel();
        rows = values;
        endResetModel();
    }
    Qt::ItemFlags flags(const QModelIndex &idx) const override
    {
        auto flags = QAbstractListModel::flags(idx);
        if (rows.value(idx.row()).category == "Files")
            flags |= Qt::ItemIsDragEnabled;
        return flags;
    }
    QStringList mimeTypes() const override { return {"text/uri-list"}; }
    QMimeData *mimeData(const QModelIndexList &indices) const override
    {
        auto *data = new QMimeData;
        if (!indices.isEmpty()) {
            const auto file = rows.value(indices.first().row());
            if (file.category == "Files")
                data->setUrls({QUrl::fromLocalFile(file.payload)});
        }
        return data;
    }
};

class ResultDelegate final : public QStyledItemDelegate
{
public:
    explicit ResultDelegate(Launcher *parent) : QStyledItemDelegate(parent), panel(parent) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {200, rowHeight}; }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
    {
        const auto &item = static_cast<const ResultModel *>(idx.model())->rows.at(idx.row());
        const auto r = opt.rect.adjusted(0, 1, -1, -1);
        const bool active = opt.state.testFlag(QStyle::State_Selected);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if (active || opt.state.testFlag(QStyle::State_MouseOver)) {
            p->setBrush(active ? panel->flat() ? QColor(130, 166, 255, 52) : QColor(255, 255, 255, 38)
                               : QColor(238, 241, 255, 18));
            const int radius = panel->flat() ? 4 : 11;
            p->drawRoundedRect(r, radius, radius);
            if (active) {
                p->setBrush(QColor("#c3e9ff"));
                p->drawRoundedRect(QRect(r.left() + 2, r.center().y() - 10, 3, 22), 1.5, 1.5);
            }
        }
        resultIcon(item).paint(p, QRect(r.x() + 15, r.y() + 11, 32, 32));
        auto draw = [&](QString value, QRect rect, QFont f, QColor color, Qt::TextElideMode elide = Qt::ElideRight) {
            p->setFont(f);
            p->setPen(color);
            p->drawText(rect, Qt::AlignVCenter | Qt::TextSingleLine,
                        QFontMetrics(f).elidedText(value, elide, rect.width()));
        };
        const auto label = labelFor(item);
        const auto small = fontAt(12);
        const int width = QFontMetrics(small).horizontalAdvance(label) + 3;
        draw(label, QRect(r.right() - width - 14, r.top(), width, r.height()), small, active ? "#d2dffb" : "#d0d3da");
        const int available = r.width() - width - 95;
        const bool detail = !item.subtitle.isEmpty() && item.title != item.subtitle;
        draw(item.title, QRect(r.x() + 60, r.y() + (detail ? 5 : 0), available, detail ? 23 : r.height()),
             fontAt(15, QFont::DemiBold), "#f5f6fc");
        if (detail)
            draw(item.subtitle, QRect(r.x() + 60, r.y() + 27, available, 20), fontAt(13),
                 active ? "#e1e5ec" : "#d1d4dc",
                 item.category == "Files" || item.category == "Scripts" ? Qt::ElideMiddle : Qt::ElideRight);
        p->restore();
    }

private:
    Launcher *panel;
};

Launcher::Launcher(QWidget *parent) : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    setWindowTitle("Ray");
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_QuitOnClose, false);
    isFlat = engine.options.value("flat", false).toBool();
    setStyleSheet(R"(
        QWidget { color: #eef1fc; }
        QToolButton, QPushButton { background: transparent; border: 0; color: #d6d9e0; font-size: 13px; border-radius: 8px; padding: 6px 10px; }
        QToolButton:hover, QPushButton:hover {background: rgba(255,255,255,24); color:white;}
        QToolButton:checked, QPushButton:checked {background: rgba(255,255,255,38); color:#f0f6ff;}
        QLineEdit {background:transparent;border:none;color:white;placeholder-text-color:#cfd2d9;selection-background-color:#546fb5;}
        QListView {background:transparent;border:0;outline:0;}
        QScrollBar:vertical {width:5px;background:transparent;border:none;margin:4px 0;}
        QScrollBar::handle:vertical {background:rgba(216,227,255,74);border-radius:2px;min-height:24px;}
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0px;}
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:none;}
        QCheckBox {font-size:14px;spacing:9px;}
        QCheckBox::indicator {width:17px;height:17px;border-radius:5px;border:1px solid #8896ad;background:#253044}
        QCheckBox::indicator:checked {background:#97daff;border:4px solid #47628d;width:11px;height:11px;}
    )");
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(pad + 13, pad + 8, pad + 13, pad + 6);
    root->setSpacing(0);
    mainPane = new QWidget;
    root->addWidget(mainPane);
    auto *panel = new QVBoxLayout(mainPane);
    panel->setContentsMargins(0, 0, 0, 0);
    panel->setSpacing(0);
    auto *header = new QHBoxLayout;
    header->setContentsMargins(9, 0, 6, 0);
    header->setSpacing(14);
    auto *icon = new QLabel;
    icon->setPixmap(glyph("search", "#b6dfff").pixmap(27));
    header->addWidget(icon);
    field = new QLineEdit;
    field->setObjectName("search");
    field->setAccessibleName("Search");
    field->setFont(fontAt(23));
    field->setMaxLength(1024);
    field->setFixedHeight(62);
    field->installEventFilter(this);
    field->setContextMenuPolicy(Qt::NoContextMenu);
    header->addWidget(field, 1);
    gear = new QToolButton;
    gear->setIcon(glyph("settings"));
    gear->setIconSize({21, 21});
    gear->setFixedSize(36, 36);
    gear->setFocusPolicy(Qt::NoFocus);
    gear->setStyleSheet("QToolButton { padding:0; }");
    gear->setToolTip("Ray settings  ·  Ctrl+,");
    gear->setAccessibleName("Settings");
    header->addWidget(gear);
    connect(gear, &QToolButton::clicked, this, &Launcher::preferences);
    panel->addLayout(header);

    modes = new QWidget;
    auto *tabs = new QHBoxLayout(modes);
    tabs->setContentsMargins(5, 1, 5, 11);
    tabs->setSpacing(5);
    for (const auto &name : QStringList{"All", "Apps", "Files", "Actions", "Clipboard", "History"}) {
        auto *b = new QToolButton;
        b->setText(name == "All" ? name : " " + name);
        if (name != "All")
            b->setIcon(glyph(name));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setIconSize({16, 16});
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(30);
        b->setMinimumWidth(name == "All" ? 52 : 72);
        int index = buttons.size();
        b->setToolTip(name + "  ·  Ctrl+" + QString::number(index));
        buttons << b;
        tabs->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, index] { setMode(Search::Mode(index)); });
    }
    tabs->addStretch();
    panel->addWidget(modes);

    auto *line = new QWidget;
    line->setStyleSheet("background-color:rgba(213,223,255,30)");
    line->setFixedHeight(1);
    panel->addWidget(line);
    heading = new QLabel;
    heading->setTextFormat(Qt::PlainText);
    heading->setFixedHeight(37);
    heading->setStyleSheet("padding-left:12px;color:#dadde4;font-weight:600;font-size:12px;");
    auto *subheader = new QHBoxLayout;
    subheader->setSpacing(0);
    subheader->addWidget(heading, 1);
    clearHistory = new QToolButton;
    clearHistory->setObjectName("clearHistory");
    clearHistory->setText("Clear history");
    clearHistory->setAccessibleName("Clear all Ray history");
    clearHistory->setFocusPolicy(Qt::NoFocus);
    clearHistory->setCursor(Qt::PointingHandCursor);
    clearHistory->setToolTip("Remove all Ray activity, including entries outside this filter");
    clearHistory->hide();
    subheader->addWidget(clearHistory);
    connect(clearHistory, &QToolButton::clicked, this, [this] {
        if (!engine.clearHistory())
            return;
        setMode(Search::Activity);
        notify("History cleared");
    });
    panel->addLayout(subheader);

    list = new QListView;
    list->setObjectName("results");
    list->setAccessibleName("Search results");
    list->setFocusPolicy(Qt::NoFocus);
    list->setUniformItemSizes(true);
    list->setMouseTracking(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setDragEnabled(true);
    list->setDragDropMode(QAbstractItemView::DragOnly);
    list->setDefaultDropAction(Qt::CopyAction);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->viewport()->setAutoFillBackground(false);
    model = new ResultModel(list);
    list->setModel(model);
    list->setItemDelegate(new ResultDelegate(this));
    panel->addWidget(list, 1);
    empty = new QLabel;
    empty->setAlignment(Qt::AlignCenter);
    empty->setStyleSheet("font-size:15px;color:#dadde4;");
    panel->addWidget(empty, 1);
    preview = new Preview(mainPane);
    preview->hide();
    panel->addWidget(preview, 1);
    panel->addSpacing(8);
    auto *bottomLine = new QWidget;
    bottomLine->setStyleSheet("background-color:rgba(213,223,255,30)");
    bottomLine->setFixedHeight(1);
    panel->addWidget(bottomLine);
    footer = new QWidget;
    footer->setFixedHeight(41);
    auto *bottom = new QHBoxLayout(footer);
    bottom->setContentsMargins(10, 2, 12, 0);
    bottom->setSpacing(7);
    auto *mark = new QLabel;
    mark->setPixmap(QApplication::windowIcon().pixmap(18));
    auto *brand = new QLabel("Ray");
    brand->setStyleSheet("font-size:13px;font-weight:600;color:#d0d9ed;");
    bottom->addWidget(mark);
    bottom->addWidget(brand);
    notice = new QLabel;
    notice->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    notice->setStyleSheet("font-size:12px;color:#d2d6e0");
    bottom->addWidget(notice, 1);
    panel->addWidget(footer);

    settings = makeSettings();
    settings->hide();
    root->addWidget(settings);
    noMatches.setSingleShot(true);
    connect(&noMatches, &QTimer::timeout, this, [this] {
        // A rare suffix may require several pages of indexed filenames.
        if (target.id.isEmpty() && engine.searchingFiles()) {
            noMatches.start(100);
            return;
        }
        if (model->rows.isEmpty() && aliasTarget.id.isEmpty())
            empty->setText("No results");
    });
    pendingEnter.setSingleShot(true);
    connect(&pendingEnter, &QTimer::timeout, this, [this] {
        if (isVisible() && !current().id.isEmpty() && current().category != "Web")
            execute(current());
    });
    noticeTimer.setSingleShot(true);
    connect(&noticeTimer, &QTimer::timeout, this, &Launcher::updateFooter);
    connect(field, &QLineEdit::textChanged, this, &Launcher::refresh);
    connect(&engine, &Search::changed, this, &Launcher::replace);
    connect(&engine, &Search::error, this, &Launcher::notify);
    connect(&engine, &Search::notification, this, &Launcher::notify, Qt::QueuedConnection);
    connect(&engine, &Search::remindersChanged, this, [this] {
        if (isVisible() && settings->isHidden() && target.id.isEmpty() && aliasTarget.id.isEmpty() &&
            preview->isHidden())
            refresh();
    });
    connect(list, &QListView::doubleClicked, this,
            [this](const QModelIndex &idx) { execute(model->rows.value(idx.row())); });
    connect(list, &QListView::clicked, this, [this](const QModelIndex &idx) { select(idx.row()); });
    connect(list, &QListView::customContextMenuRequested, this, [this](QPoint pt) {
        const auto i = list->indexAt(pt);
        if (i.isValid()) {
            select(i.row());
            quickActions();
        }
    });
    updateSize();
    winId();
    if (QGuiApplication::platformName().startsWith("wayland")) {
        auto *layer = Layer::get(windowHandle());
        layer->setScope("ray");
        layer->setLayer(Layer::LayerOverlay);
        layer->setAnchors(Layer::AnchorNone);
        layer->setExclusiveZone(0);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityOnDemand);
#ifdef RAY_LEGACY_LAYER_SHELL
        // Plasma 6.3 uses the compositor's screen choice. summon() also
        // requests activation explicitly after the window becomes visible.
        layer->setScreenConfiguration(Layer::ScreenFromCompositor);
#else
        layer->setWantsToBeOnActiveScreen(true);
        layer->setActivateOnShow(true);
#endif
        layer->setCloseOnDismissed(true);
    }
}

void Launcher::updateSize()
{
    const auto area = screen()->availableSize();
    const auto wanted = engine.options.value("size", QSize(710, 525)).toSize();
    resize(wanted.expandedTo({560, 455}).boundedTo(area - QSize(12, 12)));
}

bool Launcher::paintFlat() const
{
    return settings->isHidden() ? isFlat : flags.value("flat")->isChecked();
}

void Launcher::updateBlur()
{
    if (!windowHandle() || !isVisible() || !QGuiApplication::platformName().startsWith("wayland"))
        return;
    QPainterPath path;
    path.addRoundedRect(QRectF(rect().adjusted(pad, pad, -pad, -pad)), 22, 22);
    KWindowEffects::enableBlurBehind(windowHandle(), !paintFlat(), QRegion(path.toFillPolygon().toPolygon()));
}

void Launcher::setFlat(bool enabled)
{
    isFlat = enabled;
    engine.options.setValue("flat", enabled);
    updateBlur();
    update();
    Q_EMIT appearanceChanged(enabled);
}

void Launcher::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF panel = QRectF(rect()).adjusted(pad + .5, pad + .5, -pad - .5, -pad - .5);
    const int radius = paintFlat() ? 7 : 22;
    if (!paintFlat()) {
        p.setBrush(Qt::NoBrush);
        for (int i = 1; i <= pad; ++i) {
            p.setPen(QColor(3, 6, 12, 2 + (pad - i) * 2));
            p.drawRoundedRect(panel.adjusted(-i, -i + 2, i, i + 2), radius + i, radius + i);
        }
        // The colour comes from the actual desktop through KWin's blur region.
        // Keep just enough neutral tint to read white text over a bright window.
        const int opacity = settings->isHidden() ? engine.options.value("tint", 57).toInt() : tint->value();
        const bool blur = KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
        p.setBrush(QColor(15, 16, 18, blur ? qRound(qBound(35, opacity, 90) * 2.55) : 220));
        p.setPen(QPen(QColor(255, 255, 255, 65), 1));
    } else {
        p.setPen(QColor("#4c5366"));
        p.setBrush(QColor("#1c202a"));
    }
    p.drawRoundedRect(panel, radius, radius);
    const auto pt = panel.bottomRight() - QPointF(9, 9);
    p.setPen(QPen(QColor(220, 230, 255, 88), 1.5, Qt::SolidLine, Qt::RoundCap));
    for (int len : {4, 8})
        p.drawLine(pt - QPointF(len, 0), pt - QPointF(0, len));
}

void Launcher::summon()
{
    if (!isVisible()) {
        updateSize();
        show();
    }
    if (!settings->isHidden())
        showPreferences(false);
    field->setFocus(Qt::ShortcutFocusReason);
    field->selectAll();
    if (windowHandle())
        windowHandle()->requestActivate();
}

void Launcher::toggle()
{
    if (isVisible())
        hide();
    else
        summon();
}

void Launcher::showEvent(QShowEvent *event)
{
    ++session;
    QWidget::showEvent(event);
    setMode(Search::All);
    updateBlur();
}

void Launcher::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateBlur();
}

void Launcher::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    noticeTimer.stop();
    pendingEnter.stop();
    engine.cancel(true);
    scopedApp = {};
    preview->reset();
    preview->hide();
    settings->hide();
    mainPane->show();
    model->replace({});
    lastRows.clear();
    contextual.clear();
    noMatches.stop();
    target = aliasTarget = {};
    savedInput.clear();
    chosen.clear();
    navigating = false;
    dragging = resizing = false;
    QSignalBlocker block(field);
    field->clear();
}

void Launcher::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isVisible() && !isActiveWindow()) {
        const auto showing = session;
        QTimer::singleShot(25, this, [this, showing] {
            if (showing == session && !isActiveWindow() && !QApplication::activePopupWidget())
                hide();
        });
    }
}

void Launcher::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    startPoint = event->globalPosition().toPoint();
    startSize = size();
    const QPoint pt = event->pos();
    if (pt.x() > width() - pad - 26 && pt.y() > height() - pad - 26) {
        resizing = true;
    } else if (pt.y() < pad + 72 || pt.y() > height() - pad - 48) {
        dragging = true;
        if (QGuiApplication::platformName().startsWith("wayland"))
            startMargins = Layer::get(windowHandle())->margins();
    }
}

void Launcher::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint delta = event->globalPosition().toPoint() - startPoint;
    const QSize area = screen()->availableSize();
    if (resizing) {
        resize(
            (startSize + QSize(delta.x() * 2, delta.y() * 2)).expandedTo({560, 455}).boundedTo(area - QSize(12, 12)));
    } else if (dragging && QGuiApplication::platformName().startsWith("wayland")) {
        const int dx = qMax(0, (area.width() - width()) / 2), dy = qMax(0, (area.height() - height()) / 2);
        const int x = qBound(-dx, startMargins.left() + delta.x(), dx);
        const int y = qBound(-dy, startMargins.top() + delta.y(), dy);
        Layer::get(windowHandle())->setMargins({x, y, -x, -y});
    }
}

void Launcher::mouseReleaseEvent(QMouseEvent *)
{
    if (resizing)
        engine.options.setValue("size", size());
    dragging = resizing = false;
}

void Launcher::edit(QString value)
{
    QSignalBlocker blocked(field);
    field->setText(value);
    refresh();
}

void Launcher::setMode(Search::Mode value)
{
    if (value == Search::Clipboard && !engine.option("clipboard"))
        return notify("Clipboard is disabled in settings");
    if (value == Search::Files && !engine.option("files"))
        return notify("File search is disabled in settings");
    if (!target.id.isEmpty() || !aliasTarget.id.isEmpty() || mode == Search::Clipboard || value == Search::Clipboard ||
        mode == Search::Activity || value == Search::Activity || engine.viewingHistory()) {
        QSignalBlocker block(field);
        field->clear();
    }
    if (value != Search::Files)
        scopedApp = {};
    contextual.clear();
    mode = value;
    target = aliasTarget = {};
    preview->hide();
    preview->reset();
    modes->show();
    const QStringList hints{"Search apps, files and more…", "Find an application…",
                            "Search files and folders…",    "Find an action…",
                            "Search clipboard history…",    "Search Ray history…"};
    field->setPlaceholderText(scopedApp.id.isEmpty() ? hints.at(mode) : "Search files for " + scopedApp.title + "…");
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setChecked(i == mode);
    buttons[Search::Clipboard]->setVisible(engine.option("clipboard"));
    buttons[Search::Files]->setVisible(engine.option("files"));
    field->setFocus();
    refresh();
}

void Launcher::refresh()
{
    pendingEnter.stop();
    noticeTimer.stop();
    navigating = false;
    chosen.clear();
    if (!preview->isHidden()) {
        preview->reset();
        preview->hide();
    }
    if (!aliasTarget.id.isEmpty()) {
        showRows({});
        heading->setText(
            heading->fontMetrics().elidedText("Quick key for " + aliasTarget.title, Qt::ElideRight, width() - 90));
        empty->setText("Use 1–12 letters or numbers. Clear the field to remove the key.");
    } else if (!target.id.isEmpty()) {
        auto actions = contextual;
        const auto input = field->text();
        if (Glob::hasPattern(input)) {
            const Glob pattern(input);
            actions.removeIf([&](const Result &r) { return !pattern.matches(r.title); });
        } else
            actions.removeIf([&](const Result &r) { return !r.title.contains(input, Qt::CaseInsensitive); });
        showRows(actions);
    } else {
        engine.query(field->text(), mode, scopedApp.payload);
    }
}

void Launcher::replace(const QList<Result> &rows)
{
    lastRows = rows;
    if (!target.id.isEmpty() || !aliasTarget.id.isEmpty() || !preview->isHidden())
        return;
    showRows(rows);
    if (pendingEnter.isActive() && !rows.isEmpty() && rows.first().category != "Web") {
        pendingEnter.start(0);
    }
}

void Launcher::showRows(const QList<Result> &rows)
{
    // Keep the selected item anchored when another provider replies.
    const int oldScroll = list->verticalScrollBar()->value();
    model->replace(rows);
    const bool blank = field->text().trimmed().isEmpty();
    const QStringList labels{"Suggested", "Applications", "Recent files", "Actions", "Clipboard history"};
    const bool activity = engine.viewingHistory();
    clearHistory->setVisible(activity && !rows.isEmpty());
    const QString label = activity ? (engine.option("history") ? "History" : "History  ·  Recording paused")
                          : !target.id.isEmpty()    ? "Actions for " + target.title
                          : !scopedApp.id.isEmpty() ? "Files for " + scopedApp.title
                          : blank                   ? labels.at(mode)
                                                    : "Search results";
    heading->setText(heading->fontMetrics().elidedText(label, Qt::ElideRight, width() - 90));
    list->setVisible(!rows.isEmpty());
    empty->setVisible(rows.isEmpty());
    noMatches.stop();
    if (rows.isEmpty()) {
        if (activity)
            empty->setText(!blank ? "No matching activity"
                           : engine.option("history")
                               ? "No history yet"
                               : "History is off. Enable it in settings to record new activity.");
        else if (blank && mode == Search::Files)
            empty->setText("Type a filename or try *.{pdf,txt}");
        else {
            empty->setText("Searching…");
            noMatches.start(280);
        }
    }
    int index = 0;
    if (navigating) {
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i].id == chosen) {
                index = i;
                break;
            }
    }
    list->setCurrentIndex(model->index(index, 0));
    if (navigating)
        list->verticalScrollBar()->setValue(oldScroll);
    if (!rows.isEmpty())
        list->scrollTo(list->currentIndex());
    updateFooter();
}

void Launcher::select(int index)
{
    if (model->rows.isEmpty())
        return;
    index = qBound(0, index, int(model->rows.size()) - 1);
    navigating = true;
    chosen = model->rows.at(index).id;
    list->setCurrentIndex(model->index(index, 0));
    list->scrollTo(list->currentIndex());
    if (!preview->isHidden())
        preview->display(current());
    updateFooter();
}

Result Launcher::current() const
{
    return model->rows.value(list->currentIndex().row());
}

void Launcher::notify(const QString &message)
{
    if (!isVisible()) {
        Q_EMIT notification(message);
        return;
    }
    notice->setTextFormat(Qt::PlainText);
    notice->setText(notice->fontMetrics().elidedText(message, Qt::ElideRight, notice->width() - 5));
    noticeTimer.start(3800);
}

void Launcher::updateFooter()
{
    if (noticeTimer.isActive())
        return;
    notice->setTextFormat(Qt::RichText);
    const auto row = current();
    auto key = [](QString name) { return " &nbsp;<b style='color:#e4eeff'>" + name + "</b> &nbsp; "; };
    QString hint;
    if (!aliasTarget.id.isEmpty())
        hint = key("Esc") + "Cancel &nbsp; " + key("↵") + "Save";
    else if (!preview->isHidden())
        hint = key("↑ ↓") + "Browse &nbsp; " + key("Esc") + "Back";
    else if (row.category == "History")
        hint = key("↑ ↓") + "Browse &nbsp; " + key("↵") + (row.id == "history-more" ? "Load more" : "Revisit");
    else if (row.id.startsWith("complete:"))
        hint = key("↑ ↓") + "Browse &nbsp; " + key("↵") + "Complete";
    else if (row.id == "configure-script")
        hint = key("↵") + "Configure";
    else if (row.id.isEmpty())
        hint = key("Esc") + "Close";
    else {
        if (target.id.isEmpty()) {
            if (row.category == "Files" || row.id.startsWith("script:"))
                hint = key("Ctrl Space") + "Preview &nbsp; ";
            else if (row.category == "Applications" || row.id.startsWith("builtin:") || row.id.startsWith("action:")) {
                auto alias = engine.aliasFor(row.id);
                hint = key("Ctrl K") + (alias.isEmpty() ? "Quick key" : alias) + " &nbsp; ";
            }
            hint += key("Tab") + "Actions &nbsp; ";
        } else
            hint = key("Esc") + "Back &nbsp; ";
        hint += key("↵") + Actions::verb(row);
    }
    notice->setText(hint);
}

void Launcher::back()
{
    if (!settings->isHidden())
        return showPreferences(false);
    if (!preview->isHidden()) {
        preview->reset();
        preview->hide();
        return showRows(lastRows);
    }
    if (!aliasTarget.id.isEmpty() || !target.id.isEmpty()) {
        const auto restore = target.id;
        target = aliasTarget = {};
        QSignalBlocker block(field);
        field->setText(savedInput);
        setMode(mode);
        if (!restore.isEmpty()) {
            navigating = true;
            chosen = restore;
            showRows(lastRows);
        }
        return;
    }
    if (!scopedApp.id.isEmpty()) {
        scopedApp = {};
        return setMode(Search::Files);
    }
    if (mode != Search::All)
        return setMode(Search::All);
    hide();
}

void Launcher::quickActions()
{
    if (!target.id.isEmpty())
        return back();
    if (engine.viewingHistory() || current().id.isEmpty() || current().id.startsWith("complete:") ||
        current().id == "configure-script" || !aliasTarget.id.isEmpty())
        return;
    target = current();
    contextual = engine.context(target);
    savedInput = field->text();
    modes->hide();
    field->setPlaceholderText("Search actions…");
    edit({});
}

void Launcher::previewItem()
{
    if (!preview->isHidden())
        return back();
    if (engine.viewingHistory() || current().id.isEmpty() || current().id.startsWith("complete:") ||
        current().id == "configure-script" || !target.id.isEmpty())
        return;
    engine.record(current(), "Previewed");
    navigating = true;
    chosen = current().id;
    list->hide();
    preview->show();
    heading->setText("Preview");
    auto item = current();
    if (item.id.startsWith("script:")) {
        item.category = "Files";
        item.payload = Scripts::path(item.payload);
    }
    preview->display(item);
    updateFooter();
}

void Launcher::assign()
{
    const Result item = target.id.isEmpty() ? current() : target;
    if (!item.id.startsWith("app:") && !item.id.startsWith("action:") && !item.id.startsWith("builtin:"))
        return;
    aliasTarget = item;
    if (target.id.isEmpty())
        savedInput = field->text();
    target = {};
    modes->hide();
    field->setPlaceholderText("Quick key");
    edit(engine.aliasFor(item.id));
    field->selectAll();
}

void Launcher::saveAlias()
{
    if (!engine.setAlias(aliasTarget.id, field->text().trimmed().toLower()))
        return notify("That key is invalid or already in use");
    back();
    notify("Quick keys updated");
}

bool Launcher::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() != QEvent::KeyPress)
        return QWidget::eventFilter(obj, event);
    auto *e = static_cast<QKeyEvent *>(event);
    const int k = e->key();
    const auto mods = e->modifiers();
    if (k == Qt::Key_Escape) {
        back();
        return true;
    }
    if (!settings->isHidden())
        return false;
    if (k == Qt::Key_Return || k == Qt::Key_Enter) {
        if (!e->isAutoRepeat()) {
            if (!aliasTarget.id.isEmpty())
                saveAlias();
            else if (current().id.isEmpty() && !field->text().trimmed().isEmpty() && target.id.isEmpty())
                pendingEnter.start(300);
            else
                execute(current());
        }
        return true;
    }
    if (!aliasTarget.id.isEmpty())
        return false;
    if (k == Qt::Key_Tab || k == Qt::Key_Backtab) {
        if (!preview->isHidden())
            back();
        quickActions();
        return true;
    }
    if (mods.testFlag(Qt::ControlModifier)) {
        if (k >= Qt::Key_0 && k <= Qt::Key_5) {
            setMode(Search::Mode(k - Qt::Key_0));
            return true;
        }
        if (k == Qt::Key_Comma) {
            preferences();
            return true;
        }
        if (k == Qt::Key_K) {
            assign();
            return true;
        }
        if (k == Qt::Key_R) {
            reveal(current());
            return true;
        }
        if (k == Qt::Key_Space) {
            previewItem();
            return true;
        }
        if (k == Qt::Key_C && !field->hasSelectedText() && !current().id.isEmpty()) {
            engine.record(current(), "Copied");
            Actions::copy(current(), !mods.testFlag(Qt::ShiftModifier));
            notify("Copied to clipboard");
            return true;
        }
    }
    if (k == Qt::Key_Space && (!preview->isHidden() || (navigating && current().category == "Files"))) {
        previewItem();
        return true;
    }
    if ((k == Qt::Key_Right || k == Qt::Key_Left) && target.id.isEmpty() &&
        ((field->text().isEmpty() && mods == Qt::NoModifier) || mods == Qt::AltModifier)) {
        const int count = buttons.size();
        const int step = k == Qt::Key_Left ? -1 : 1;
        int next = (mode + step + count) % count;
        while (buttons.at(next)->isHidden())
            next = (next + step + count) % count;
        setMode(Search::Mode(next));
        return true;
    }
    if (k == Qt::Key_Backspace && field->text().isEmpty() && (!target.id.isEmpty() || mode != Search::All)) {
        back();
        return true;
    }
    if (k == Qt::Key_Up || k == Qt::Key_Down) {
        const int count = model->rowCount();
        if (count > 0)
            select((list->currentIndex().row() + (k == Qt::Key_Up ? -1 : 1) + count) % count);
        return true;
    }
    if (k == Qt::Key_PageDown || k == Qt::Key_PageUp) {
        const int step = qMax(1, list->height() / rowHeight);
        select(list->currentIndex().row() + (k == Qt::Key_PageDown ? step : -step));
        return true;
    }
    return false;
}

void Launcher::reveal(const Result &item)
{
    if (item.category != "Files")
        return;
    if (!engine.integrated("dolphin"))
        return notify("Enable Dolphin in Settings → Integrations");
    if (!QFileInfo::exists(item.payload))
        return notify("That file is no longer available");
    engine.record(item, "Revealed");
    launchTool("dolphin", {"--select", QUrl::fromLocalFile(item.payload).toString(QUrl::FullyEncoded)});
}

void Launcher::launchTool(const QString &program, const QStringList &arguments)
{
    auto *job = new KIO::CommandLauncherJob(program, arguments, this);
    job->setDesktopName("org.kde." + program);
    connect(job, &KJob::result, this, [this](KJob *job) {
        if (job->error())
            notify(job->errorString());
    });
    job->start();
    hide();
}

void Launcher::execute(Result row)
{
    pendingEnter.stop();
    if (row.id.isEmpty())
        return;
    if (row.id == "configure-script")
        return scriptPreferences(row.payload);
    if (row.category == "History") {
        if (row.id == "history-more") {
            const int previous = list->currentIndex().row();
            engine.moreHistory();
            select(previous);
            return;
        }
        const int original = qBound(0, row.id.section(':', 1, 1).toInt(), int(Search::Clipboard));
        const auto restore = ((original == Search::Files && !engine.option("files")) ||
                              (original == Search::Clipboard && !engine.option("clipboard")))
                                 ? Search::All
                                 : Search::Mode(original);
        setMode(restore);
        edit(row.payload);
        return;
    }
    if (row.id.startsWith("context:")) {
        if (!engine.integrated(Integrations::owner(row.id)))
            return notify("This integration is disabled");
        const auto action = row.id.mid(8);
        if (action == "script-settings")
            return scriptPreferences(target.title);
        if (action == "alias")
            return assign();
        if (action == "reveal")
            return reveal(target);
        if (action == "konsole") {
            const QFileInfo file(target.payload);
            if (target.category != "Files" || !file.exists())
                return notify("That location is no longer available");
            engine.record(target, "Opened in Konsole");
            return launchTool("konsole", {"--workdir", file.isDir() ? file.absoluteFilePath() : file.absolutePath()});
        }
        if (action == "preview") {
            const auto item = target;
            target = {};
            modes->show();
            QSignalBlocker block(field);
            field->setText(savedInput);
            field->setPlaceholderText("Search files and folders…");
            navigating = true;
            chosen = item.id;
            showRows(lastRows);
            return previewItem();
        }
        if (action == "cutout") {
            engine.record(target, "Removed background");
            auto *task = new QProcess(this);
            connect(task, &QProcess::finished, this, [this, task](int code, QProcess::ExitStatus status) {
                task->deleteLater();
                const auto message = QString::fromUtf8(task->readAllStandardOutput());
                if (status != QProcess::NormalExit || message.isEmpty())
                    notify("Image processing failed");
                else if (code)
                    notify(message);
                else
                    notify("Saved " + QFileInfo(message).fileName());
            });
            connect(task, &QProcess::errorOccurred, this, [this, task](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) {
                    notify("Could not start image processing");
                    task->deleteLater();
                }
            });
            QTimer::singleShot(15000, task, [task] {
                if (task->state() != QProcess::NotRunning)
                    task->kill();
            });
            task->start(QCoreApplication::applicationFilePath(), {"--remove-background", target.payload});
            return hide();
        }
        if (action == "scope") {
            scopedApp = target;
            return setMode(Search::Files);
        }
        if (action == "folder") {
            const auto path = target.payload;
            setMode(Search::Files);
            edit("in:\"" + path + "\" ");
            return;
        }
        if (action == "note") {
            const auto value = target.category == "Files"
                                   ? QUrl::fromLocalFile(target.payload).toString(QUrl::FullyEncoded)
                                   : Actions::copyText(target);
            return builtin({"builtin:note", {}, {}, {}, "Actions", value});
        }
        if (action == "copy" || action == "path") {
            engine.record(target, action == "copy" ? "Copied" : "Copied path");
            Actions::copy(target, action == "copy");
            return hide();
        }
        if (action.startsWith("with:")) {
            if (!QFileInfo::exists(target.payload))
                return notify("That file is no longer available");
            const auto app = KService::serviceByStorageId(action.mid(5));
            if (!app)
                return notify("Application no longer available");
            engine.record(target, "Opened with " + app->name());
            auto *job = new KIO::ApplicationLauncherJob(app, this);
            job->setUrls({QUrl::fromLocalFile(target.payload)});
            connect(job, &KJob::result, this, [this](KJob *job) {
                if (job->error())
                    notify(job->errorString());
            });
            job->start();
            return hide();
        }
        row = target;
    }
    if (row.id.startsWith("complete:"))
        return edit(row.title);
    if (row.category == "Scripts") {
        if (engine.activateScript(row))
            hide();
        return;
    }
    if (row.id.startsWith("reminder:")) {
        if (engine.activateReminder(row)) {
            if (row.id != "reminder:invalid")
                engine.record(row);
            hide();
        }
        return;
    }
    engine.remember(row);
    if (!row.id.startsWith("builtin:") || row.category == "Answers")
        engine.record(row);
    if (row.category == "Answers" || row.category == "Clipboard") {
        Actions::copy(row);
    } else if (row.id.startsWith("builtin:")) {
        return builtin(row);
    } else if (row.category == "Files") {
        if (!QFileInfo::exists(row.payload))
            return notify("That file is no longer available");
        if (row.id.startsWith("place:") && engine.integrated("dolphin"))
            return launchTool("dolphin", {QUrl::fromLocalFile(row.payload).toString(QUrl::FullyEncoded)});
        if (!scopedApp.id.isEmpty()) {
            const auto service = KService::serviceByStorageId(scopedApp.payload);
            if (!service)
                return notify("Application is no longer available");
            auto *job = new KIO::ApplicationLauncherJob(service, this);
            job->setUrls({QUrl::fromLocalFile(row.payload)});
            connect(job, &KJob::result, this, [this](KJob *job) {
                if (job->error())
                    notify(job->errorString());
            });
            job->start();
            return hide();
        }
        auto *job = new KIO::OpenUrlJob(QUrl::fromLocalFile(row.payload), this);
        job->setRunExecutables(false);
        connect(job, &KJob::result, this, [this](KJob *job) {
            if (job->error())
                notify(job->errorString());
        });
        job->start();
    } else if (row.category == "Web") {
        const QUrl url(row.payload);
        if ((url.scheme() != "https" && url.scheme() != "http") || !QDesktopServices::openUrl(url))
            return notify("Could not open this URL");
    } else {
        engine.activateDesktop(row);
    }
    hide();
}

void Launcher::builtin(const Result &row)
{
    if (!engine.integrated(Integrations::owner(row.id)))
        return notify("This integration is disabled");
    const QString key = row.id.mid(8);
    const QString arg = row.payload;
    if (key == "clipboard")
        return setMode(Search::Clipboard);
    if (key != "email" && key != "call" && key != "message" && key != "note" && key != "random")
        engine.record(row);
    if (key == "screenshot") {
        hide();
        // Let KWin remove Ray from the frame before Spectacle freezes it.
        QTimer::singleShot(120, this, [this, showing = session] {
            if (!isVisible() && showing == session && engine.integrated("spectacle"))
                launchTool("spectacle", {"--background", "--region", "--copy-image"});
        });
        return;
    }
    if (key == "klipper" || key == "overview" || key == "dropdown") {
        auto call = QDBusMessage::createMethodCall("org.kde.klipper", "/klipper", "org.kde.klipper.klipper",
                                                   "showKlipperPopupMenu");
        if (key == "overview") {
            call = QDBusMessage::createMethodCall("org.kde.kglobalaccel", "/component/kwin",
                                                  "org.kde.kglobalaccel.Component", "invokeShortcut");
            call << QStringLiteral("Overview");
        } else if (key == "dropdown") {
            call = QDBusMessage::createMethodCall("org.kde.yakuake", "/yakuake/window", "org.kde.yakuake",
                                                  "toggleWindowState");
        }
        hide();
        auto *request = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 2500), this);
        connect(request, &QDBusPendingCallWatcher::finished, this, [this, request, title = row.title] {
            request->deleteLater();
            if (request->isError())
                notify(title + "  ·  KDE could not perform the action");
        });
        return;
    }
    if (key == "settings")
        return preferences();
    if (key == "places" || key == "sessions" || key == "profiles") {
        setMode(Search::All);
        return edit("/" + key + " ");
    }
    if (key == "flat" || key == "glass") {
        setFlat(key == "flat");
        return notify("Appearance updated");
    }
    if (key == "nowplaying" || key == "playpause" || key == "next" || key == "previous") {
        Actions::media(key, this, [this](QString message) { notify(message); });
        if (key != "nowplaying")
            hide();
        return;
    }
    if (key == "upper" || key == "lower" || key == "titlecase" || key == "trim") {
        const auto text = QApplication::clipboard()->text();
        if (text.trimmed().isEmpty())
            return notify("Copy some text first");
        if (text.size() > 1024 * 1024)
            return notify("Clipboard text is too large");
        Actions::copy(Actions::match(key + " " + text).first());
        return hide();
    }
    if (arg.isEmpty()) {
        setMode(Search::All);
        edit(key + " ");
        return notify(row.subtitle);
    }
    if (key == "note") {
        QString error;
        if (Actions::makeNote(arg, &error).isEmpty())
            return notify(error);
        engine.record(row, "Created");
        hide();
        return notify("Saved a new note in Documents/Ray");
    }
    const QString recipient = arg.section(' ', 0, 0);
    const QString body = arg.section(' ', 1);
    const bool email = key == "email";
    static const QRegularExpression address(R"(^[\w.+-]+@[\w.-]+\.[a-zA-Z]{2,63}$)");
    static const QRegularExpression number(R"(^\+?[0-9-]{3,24}$)");
    if (!(email ? address : number).match(recipient).hasMatch())
        return notify(email ? "Enter an email address" : "Enter a phone number without spaces");
    QUrl uri;
    uri.setScheme(email ? "mailto" : key == "call" ? "tel" : "sms");
    uri.setPath(recipient);
    if (!body.isEmpty() && key != "call") {
        uri.setQuery(QString(email ? "subject=" : "body=") + QUrl::toPercentEncoding(body));
    }
    if (!QDesktopServices::openUrl(uri))
        return notify("No application handles this action");
    engine.record(row);
    hide();
}
