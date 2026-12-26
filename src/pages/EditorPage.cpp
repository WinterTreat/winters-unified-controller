#include "pages/EditorPage.h"
#include "widgets/CaptureField.h"
#include "widgets/Icons.h"
#include "input/ControllerMonitor.h"
#include "widgets/ScrollBar.h"
#include "input/InputProbe.h"
#include "input/SdlProbe.h"
#include "core/Profile.h"
#include "theme/Theme.h"
#include "widgets/ThemedComboBox.h"
#include "theme/Ui.h"

#include <algorithm>
#include <QHash>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QShowEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

// Sizes of the interface (see Ui.h).
static int minLabelW() { return Ui::px(110); }   // narrowest column of the virtual controller's names
static int rowH() { return Ui::px(32); }         // height of a mapping row
static int groupGap() { return Ui::px(27); }     // space between two groups of a column
static int btnSize() { return Ui::px(38); }      // header buttons, same size as in the other screens
static int clearW() { return Ui::px(32); }       // button that empties a binding (red trash icon)
static int listAir() { return Ui::px(12); }     // air above / below the list at the start / end of the scroll
// Air below the list. A little more than above: the group title carries its own inner margin, and this makes both look equal.
static int footAir() { return listAir() + Ui::px(2); }
static int barGap() { return Ui::px(12); }       // standard space between the content and the scroll bar

// A d-pad made of buttons needs two of them in one row, written "up / down" (or "left / right"): the first one
// pushes the axis to the negative side.
static bool isHat(const QString &dst) { return dst == "ABS_HAT0X" || dst == "ABS_HAT0Y"; }

static QLabel *dimLabel(const QString &text, QWidget *parent = nullptr)
{
    auto *l = new QLabel(text, parent);
    l->setProperty("dim", true);
    l->setWordWrap(true);
    return l;
}

// The event nodes that exist right now and whether they can be read (udev grants access a moment after creating them).
static QStringList inputNodes()
{
    QStringList out;
    const auto nodes = QDir("/dev/input").entryInfoList({"event*"}, QDir::System | QDir::Files, QDir::Name);
    for (const QFileInfo &n : nodes) out << n.fileName() + (n.isReadable() ? "+" : "-");
    return out;
}

// ----------------------------------------------------------------- fila

MapRowWidget::MapRowWidget(const CodeLabel &target, ControllerMonitor *monitor, std::function<QString()> deviceName,
                           Theme *theme, QWidget *parent)
    : QWidget(parent), m_dst(QString::fromLatin1(target.code)), m_label(targetLabel(target))
{
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(Ui::px(16));   // between the name and its capture box

    // The name column is as wide as the longest name needs (EditorPage::syncNameWidth), so no translation gets cut
    // off by the capture box; when the window is too narrow for that, the name wraps onto a second line instead.
    auto *name = m_name = new QLabel(m_label);
    name->setWordWrap(true);
    name->setFixedWidth(minLabelW());
    name->setToolTip(m_dst);   // technical name (evdev), for whoever wants to know

    m_src = new CaptureField(CaptureField::Physical, monitor);
    m_src->setDeviceNameProvider(std::move(deviceName));
    m_src->setPlaceholder(tr("Click and press the control"));
    m_src->setToolTip(tr("Click, then press the button (or move the stick / trigger) of your physical controller "
                         "that should act as “%1” (you have %2 seconds).")
                          .arg(m_label)
                          .arg(CaptureField::kListenSeconds));
    m_src->setFixedHeight(rowH());

    // Only the icon is red (same trash icon as the shortcuts screen); the button itself is neutral like the others.
    auto *clear = new SvgButton("delete.svg");
    m_clear = clear;
    clear->setFixedSize(clearW(), rowH());
    clear->setIconSize(Ui::px(20));
    clear->setToolTip(tr("Clear"));
    auto style = [clear, theme] {
        const QColor red("#e5534b"), fg = theme->foreground();
        QColor border = fg;
        border.setAlpha(Theme::boost(30, 0.3));
        clear->setColors(red, Theme::tint(fg, 20), Theme::tint(fg, 42), Theme::tint(fg, 64), border);
    };
    style();
    connect(theme, &Theme::changed, clear, style);

    // Centered: the name may take two lines, the box and the trash button keep their height.
    h->addWidget(name, 0, Qt::AlignVCenter);
    h->addWidget(m_src, 1, Qt::AlignVCenter);
    h->addWidget(clear, 0, Qt::AlignVCenter);

    connect(clear, &QAbstractButton::clicked, this, [this] { clearBinding(); });
    // Pressing a different physical control makes the carried-over flag meaningless.
    connect(m_src, &CaptureField::captured, this, [this] {
        m_keptInvert = false;
        emit captured();
    });
}

void MapRowWidget::continueCapture()
{
    m_src->setFocus(Qt::OtherFocusReason);   // Esc stops the chain
    m_src->startListening(true);
}

int MapRowWidget::nameWidth() const
{
    m_name->ensurePolished();   // the font comes from the style sheet
    return m_name->fontMetrics().horizontalAdvance(m_label) + 2 * m_name->margin() + 2;
}

void MapRowWidget::setNameWidth(int w) { m_name->setFixedWidth(w); }

int MapRowWidget::textHeight() const { return m_name->heightForWidth(m_name->width()); }

void MapRowWidget::setRowHeight(int h)
{
    m_src->setFixedHeight(h);
    m_clear->setFixedHeight(h);
}

QString MapRowWidget::src() const { return m_src->value().trimmed().toUpper(); }

void MapRowWidget::setBinding(const QString &src, bool invert)
{
    m_src->setValue(src);
    m_src->setInvalid(false);
    const QString code = src.trimmed().toUpper();
    // A button on a d-pad row keeps the flag too: it is what says "left / up".
    m_keptInvert = invert && (code.startsWith("ABS_") || (isHat(m_dst) && !code.contains('/')));   // a stale flag never outlives its axis
}

void MapRowWidget::setInvalid(bool on) { m_src->setInvalid(on); }

// -------------------------------------------------------------- pantalla

EditorPage::EditorPage(ConfigStore *store, Theme *theme, QWidget *parent)
    : QWidget(parent), m_store(store), m_monitor(new ControllerMonitor(store, this)), m_theme(theme)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Ui::px(28), Ui::px(20), Ui::px(28), Ui::px(16));
    v->setSpacing(Ui::px(8));

    // Cabecera
    auto *head = new QHBoxLayout;
    head->setSpacing(Ui::px(10));
    auto *back = new SvgButton("back.svg");
    back->setFixedSize(btnSize(), btnSize());
    back->setIconSize(Ui::px(22));
    back->setTrimToContent(true);
    back->setIconOffset(QPointF(-Ui::px(1), 0));
    back->setToolTip(tr("Back"));
    auto styleBack = [back, theme] { back->setNeutral(theme->foreground()); };
    styleBack();
    connect(theme, &Theme::changed, back, styleBack);
    m_title = new QLabel;
    m_title->setObjectName("title");
    head->addWidget(back, 0, Qt::AlignVCenter);
    head->addSpacing(Ui::px(2));
    head->addWidget(m_title, 1, Qt::AlignVCenter);
    v->addLayout(head);
    v->addSpacing(Ui::px(4));

    // Nombre del mando
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    auto *pv = new QVBoxLayout(panel);
    pv->setContentsMargins(Ui::px(16), Ui::px(12), Ui::px(16), Ui::px(12));
    pv->setSpacing(Ui::px(10));
    auto *h2 = new QLabel(tr("Physical controller"));
    h2->setObjectName("h2");
    pv->addWidget(h2);
    auto *nameRow = new QHBoxLayout;
    m_name = new ThemedComboBox;
    // A plain drop-down, like the language one: the name can only be picked, never typed.
    static_cast<ThemedComboBox *>(m_name)->setWheelEnabled(false);
    m_name->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_name->setMinimumContentsLength(8);
    m_name->setPlaceholderText(tr("Select a detected controller"));
    m_name->setToolTip(tr("Connected controllers are detected automatically."));
    // Refresh: looks for connected controllers again and updates the list (without opening it).
    auto *refresh = m_refresh = new SvgButton("restart.svg");
    const int fieldH = m_name->sizeHint().height();   // provisional: syncNameWidth() sets the real one once styled
    refresh->setFixedSize(fieldH, fieldH);
    refresh->setIconSize(Ui::px(20));
    refresh->setToolTip(tr("Refresh the list of connected controllers"));
    auto styleRefresh = [refresh, theme] { refresh->setNeutral(theme->foreground()); };
    styleRefresh();
    connect(theme, &Theme::changed, refresh, styleRefresh);
    nameRow->setSpacing(Ui::px(8));
    nameRow->addWidget(m_name, 1);
    nameRow->addWidget(refresh);
    pv->addLayout(nameRow);
    m_detectInfo = dimLabel({});
    pv->addWidget(m_detectInfo);
    m_autoInfo = dimLabel({});
    m_autoInfo->hide();
    pv->addWidget(m_autoInfo);
    // Only a choice made by the user: loading a saved controller sets the list from code and keeps its mapping.
    connect(m_name, &QComboBox::activated, this, &EditorPage::pickController);
    // The panel, the list and the footer buttons touch (no spacing), so what scrolls disappears right at their edges.
    auto *body = new QVBoxLayout;
    body->setSpacing(0);
    body->addWidget(panel);

    // Mapeo
    m_scroll = new QScrollArea;
    m_scroll->setVerticalScrollBar(new ScrollBar(Qt::Vertical, m_scroll));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget;
    m_rows = new QVBoxLayout(host);
    m_rows->setContentsMargins(0, listAir(), 0, footAir());   // inside the list, so it scrolls with it
    m_rows->setSpacing(groupGap());
    // One row per control of the virtual controller (fixed layout, only the physical side is chosen), gathered in
    // titled groups. A control missing from profileGroups() still gets a row, in a last "Other" group.
    auto deviceName = [this] { return m_name->currentText(); };
    QList<CodeLabel> pending = profileTargets();
    auto takeTarget = [&pending](const char *code, CodeLabel *out) {
        for (int i = 0; i < pending.size(); ++i)
            if (QString::fromLatin1(pending.at(i).code) == QLatin1String(code)) {
                *out = pending.takeAt(i);
                return true;
            }
        return false;
    };
    auto addGroup = [&](const QString &title, const QList<CodeLabel> &targets) {
        auto *g = new QWidget;
        auto *gl = new QVBoxLayout(g);
        gl->setContentsMargins(0, 0, 0, 0);
        gl->setSpacing(Ui::px(4));
        auto *lbl = new QLabel(title);
        lbl->setObjectName("groupTitle");
        gl->addWidget(lbl);
        gl->addSpacing(Ui::px(4));
        for (const CodeLabel &t : targets) {
            auto *w = new MapRowWidget(t, m_monitor, deviceName, theme);
            m_rowWidgets.push_back(w);
            m_screenOrder.push_back(w);
            gl->addWidget(w);
        }
        m_rows->addWidget(g);
    };
    for (const TargetGroup &grp : profileGroups()) {
        QList<CodeLabel> targets;
        for (const char *code : grp.codes) {
            CodeLabel t;
            if (takeTarget(code, &t)) targets.push_back(t);
        }
        if (!targets.isEmpty()) addGroup(groupTitle(grp), targets);
    }
    if (!pending.isEmpty()) addGroup(tr("Other"), pending);
    // Saved rows keep the order of the virtual controller's controls, whatever the groups on screen look like.
    QHash<QString, int> order;
    for (int i = 0; i < profileTargets().size(); ++i) order.insert(QString::fromLatin1(profileTargets().at(i).code), i);
    std::stable_sort(m_rowWidgets.begin(), m_rowWidgets.end(),
                     [&order](const MapRowWidget *a, const MapRowWidget *b) { return order.value(a->dst()) < order.value(b->dst()); });
    m_hiddenNote = dimLabel({});
    m_hiddenNote->hide();
    m_rows->addWidget(m_hiddenNote);   // last thing of the list
    m_rows->addStretch(1);   // free space goes below the groups
    m_scroll->setWidget(host);
    // Standard air (12 px) between the rows and the scroll bar, only while the bar is there (narrow window).
    connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [this](int, int max) {
        const int right = max > 0 ? barGap() : 0;
        if (m_rows->contentsMargins().right() != right) m_rows->setContentsMargins(0, listAir(), right, footAir());
    });
    host->setAutoFillBackground(false);
    m_scroll->viewport()->setAutoFillBackground(false);
    // The list reaches the panel and the buttons, but the scroll bar keeps its distance from both.
    m_scroll->verticalScrollBar()->setStyleSheet(
        QStringLiteral("QScrollBar:vertical { margin: %1px 0; }").arg(listAir()));
    body->addWidget(m_scroll, 1);
    m_scroll->viewport()->installEventFilter(this);
    connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, &EditorPage::updateFold);
    connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [this] {
        updateFold();
        QTimer::singleShot(0, this, [this] { fitRows(); });
    });

    // Pie
    auto *foot = new QHBoxLayout;
    foot->setSpacing(Ui::px(8));   // explicit: it would otherwise inherit the 0 of the layout around it
    auto *clear = new QPushButton(tr("Clear all"));
    auto *xbox = new QPushButton(tr("Xbox"));
    xbox->setToolTip(tr("Maps the controller with the Xbox layout."));
    auto *nintendo = new QPushButton(tr("Nintendo"));
    nintendo->setToolTip(tr("Maps the controller with the Nintendo layout."));
    auto *cancel = new QPushButton(tr("Cancel"));
    auto *save = new QPushButton(tr("Save"));
    save->setObjectName("primary");
    foot->addWidget(xbox);
    foot->addWidget(nintendo);
    foot->addWidget(clear);
    foot->addStretch(1);
    foot->addWidget(cancel);
    foot->addWidget(save);
    body->addLayout(foot);
    v->addLayout(body, 1);

    connect(back, &QPushButton::clicked, this, &EditorPage::finished);
    connect(cancel, &QPushButton::clicked, this, &EditorPage::finished);
    connect(save, &QPushButton::clicked, this, &EditorPage::trySave);
    connect(refresh, &QAbstractButton::clicked, this, [this] { refreshDetected(true); });
    m_poll = new QTimer(this);   // hotplug: the list follows the controllers being connected / unplugged
    m_poll->setInterval(1500);
    connect(m_poll, &QTimer::timeout, this, [this] { refreshDetected(false); });
    m_hold = new QTimer(this);
    m_hold->setInterval(1000);
    connect(m_hold, &QTimer::timeout, this, &EditorPage::holdController);
    // Once a row is assigned, the next one starts listening by itself. Queued: the capture ends from inside the
    // monitor's own signal, which has to return before the device can be opened again.
    for (MapRowWidget *w : std::as_const(m_rowWidgets))
        connect(w, &MapRowWidget::captured, this, [this, w] { captureAfter(w); }, Qt::QueuedConnection);
    connect(clear, &QPushButton::clicked, this, &EditorPage::clearBindings);
    connect(xbox, &QPushButton::clicked, this, [this] { autoMap(AutoMap::Face::Xbox); });
    connect(nintendo, &QPushButton::clicked, this, [this] { autoMap(AutoMap::Face::Nintendo); });
}

EditorPage::~EditorPage() { releaseController(); }

static QString editingFile(const ConfigStore *store) { return QFileInfo(store->path()).dir().filePath(".editing"); }

void EditorPage::holdController()
{
    const QString name = m_name->currentText().trimmed();
    if (!isVisible() || name.isEmpty()) return releaseController();
    QSaveFile f(editingFile(m_store));   // atomic: the service never sees it half written
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(name.toUtf8());
    f.commit();
}

void EditorPage::releaseController() { QFile::remove(editingFile(m_store)); }

void EditorPage::captureAfter(MapRowWidget *row)
{
    const int next = m_screenOrder.indexOf(row) + 1;
    if (!isVisible() || next <= 0 || next >= m_screenOrder.size()) return;   // left the screen, or that was the last
    MapRowWidget *w = m_screenOrder.at(next);
    // Scrolls only when needed, keeping a couple of the following rows in sight.
    m_scroll->ensureWidgetVisible(w, 0, 2 * rowH());
    w->continueCapture();
}

void EditorPage::openNew()
{
    load(DeviceInfo(), -1);   // empty mapping
}

void EditorPage::openEdit(int index) { load(m_store->device(index), index); }

void EditorPage::load(const DeviceInfo &d, int index)
{
    m_loaded = true;
    m_index = index;
    m_current = d;
    m_title->setText(index < 0 ? tr("New controller") : tr("Edit controller"));
    m_name->setCurrentIndex(-1);   // the page is reused: forget the previous selection
    refreshDetected(true);
    selectName(d.name);
    m_picked = d.name;
    clearBindings();
    // Each saved row goes to the row of its virtual control. What the fixed layout cannot show (a target that is
    // not one of the 19, or a second physical control for a target that already has one) is kept untouched.
    QHash<QString, MapRowWidget *> byDst;
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) byDst.insert(w->dst(), w);
    QSet<QString> filled;
    // D-pads made of buttons: two entries of the file share one row.
    QVector<MapRow> rows;
    QHash<QString, QString> side[2];   // hat -> button of the negative / positive side
    for (const MapRow &r : d.rows) {
        const QString dst = r.dst.trimmed().toUpper(), src = r.src.trimmed().toUpper();
        if (!isHat(dst) || !src.startsWith("BTN_")) { rows << r; continue; }
        const bool named = src == "BTN_DPAD_UP" || src == "BTN_DPAD_LEFT";
        const int s = (r.invert || named) ? 0 : 1;
        if (side[s].contains(dst)) m_extraRows.push_back(r);
        else side[s].insert(dst, src);
    }
    for (const QString &dst : {QStringLiteral("ABS_HAT0X"), QStringLiteral("ABS_HAT0Y")}) {
        const QString neg = side[0].value(dst), pos = side[1].value(dst);
        if (!neg.isEmpty() && !pos.isEmpty()) rows.push_back({neg + " / " + pos, dst, false});
        else if (!neg.isEmpty()) rows.push_back({neg, dst, true});
        else if (!pos.isEmpty()) rows.push_back({pos, dst, false});
    }
    for (const MapRow &r : std::as_const(rows)) {
        const QString dst = r.dst.trimmed().toUpper();
        MapRowWidget *w = byDst.value(dst, nullptr);
        if (w && !filled.contains(dst)) {
            w->setBinding(r.src, r.invert);
            filled.insert(dst);
        } else {
            m_extraRows.push_back(r);
        }
    }
    updateHiddenNote();
    m_scroll->verticalScrollBar()->setValue(0);   // the page is reused: always open it at the top
}

bool EditorPage::eventFilter(QObject *obj, QEvent *ev)
{
    // Queued: the list has to be laid out at its new size before it can be measured.
    if (obj == m_scroll->viewport() && ev->type() == QEvent::Resize)
        QTimer::singleShot(0, this, [this] { fitRows(); });
    return QWidget::eventFilter(obj, ev);
}

void EditorPage::fitRows()
{
    if (!isVisible()) return;
    const int target = m_scroll->viewport()->height() - footAir();   // where a row should end
    int best = -1, bestDelta = 0, extra = 0;
    double bestPerRow = Ui::px(5);   // never stretch or shrink a row more than this
    for (int i = 0; i < m_screenOrder.size(); ++i) {
        const MapRowWidget *w = m_screenOrder.at(i);
        extra += w->height() - qMax(rowH(), w->textHeight());   // added by an earlier fit: measure without it
        const int bottom = w->mapTo(m_scroll->widget(), QPoint(0, w->height())).y() - extra;
        const int delta = target - bottom;
        const double perRow = qAbs(delta) / double(i + 1);
        if (perRow <= bestPerRow) {
            best = i;
            bestDelta = delta;
            bestPerRow = perRow;
        }
    }
    // Whole pixels: every row gets the same share, and the first ones take the remainder.
    const int n = best + 1;
    int share = 0, rest = 0;
    if (n > 0) {
        share = bestDelta / n;
        rest = bestDelta % n;
    }
    for (int i = 0; i < m_screenOrder.size(); ++i) {
        const int one = i < qAbs(rest) ? (rest > 0 ? 1 : -1) : 0;
        m_screenOrder.at(i)->setRowHeight(rowH() + share + one);
    }
    updateFold();
}

void EditorPage::updateFold()
{
    QWidget *view = m_scroll->viewport();
    const QScrollBar *bar = m_scroll->verticalScrollBar();
    // Not scrolled: the list ends the same distance from the buttons as it starts from the panel. As soon as it is
    // scrolled, it runs right up to the buttons.
    if (bar->maximum() > 0 && bar->value() == 0)
        view->setMask(QRegion(0, 0, view->width(), view->height() - footAir()));
    else
        view->clearMask();
}

void EditorPage::showEvent(QShowEvent *ev)
{
    QWidget::showEvent(ev);
    m_poll->start();
    m_hold->start();
    holdController();
    syncNameWidth();   // now the style sheet is applied: the fonts (and so the widths) are the real ones
    QTimer::singleShot(0, this, [this] { fitRows(); });
}

void EditorPage::resizeEvent(QResizeEvent *ev)
{
    QWidget::resizeEvent(ev);
    syncNameWidth();
}

// One name column for every row: as wide as the longest name needs, so none is cut off by the capture box (some
// translations are much longer than the English names). It never takes more than 45 % of the width: in a narrow
// window the longest names wrap onto a second line instead of squeezing the capture box.
void EditorPage::syncNameWidth()
{
    if (!isVisible() || m_rowWidgets.isEmpty()) return;
    m_name->ensurePolished();
    const int fieldH = m_name->sizeHint().height();   // with the style sheet applied (it sets the font)
    if (m_refresh->height() != fieldH) m_refresh->setFixedSize(fieldH, fieldH);
    int wanted = 0;
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) wanted = qMax(wanted, w->nameWidth());
    // The scroll area's own width, not the viewport's: that one changes when the scroll bar appears, which would make
    // the names wrap, change the height, and show / hide the bar again.
    const int cap = qMax(minLabelW(), m_scroll->width() * 45 / 100);
    const int width = qBound(minLabelW(), wanted, cap);
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) w->setNameWidth(width);
}

EditorSnapshot EditorPage::snapshot() const
{
    EditorSnapshot s;
    if (!m_loaded) return s;
    s.valid = true;
    s.index = m_index;
    s.current = m_current;
    s.name = m_name->currentText();
    for (const MapRowWidget *w : m_rowWidgets) {
        s.sources << w->src();
        s.inverts << w->invert();
    }
    s.extraRows = m_extraRows;
    s.scroll = m_scroll->verticalScrollBar()->value();
    return s;
}

void EditorPage::restore(const EditorSnapshot &snap)
{
    if (!snap.valid) return;
    m_loaded = true;
    m_index = snap.index;
    m_current = snap.current;
    m_title->setText(m_index < 0 ? tr("New controller") : tr("Edit controller"));
    refreshDetected(true);
    selectName(snap.name);
    m_picked = snap.name;
    for (int i = 0; i < m_rowWidgets.size() && i < snap.sources.size(); ++i)
        m_rowWidgets[i]->setBinding(snap.sources.at(i), snap.inverts.value(i));
    m_extraRows = snap.extraRows;
    updateHiddenNote();
    const int scroll = snap.scroll;
    QTimer::singleShot(0, this, [this, scroll] { m_scroll->verticalScrollBar()->setValue(scroll); });
}

void EditorPage::hideEvent(QHideEvent *ev)
{
    QWidget::hideEvent(ev);
    m_poll->stop();
    m_hold->stop();
    releaseController();
}

void EditorPage::refreshDetected(bool manual)
{
    // Do not touch the list while the user is looking at it.
    if (!manual && m_name->view()->isVisible()) return;

    // Start over on a manual refresh, or when a device was plugged in / unplugged since the last look.
    const QStringList nodes = inputNodes();
    if (manual || nodes != m_nodes) SdlProbe::rescan();
    m_nodes = nodes;

    QString error;
    const auto found = SdlProbe::connected(m_store->virtualName(), &error);
    QStringList names;
    for (const auto &c : found) names << c.name;

    if (manual || names != m_detected) {
        const QString keep = m_name->currentText();   // what was picked stays picked
        m_name->clear();
        for (const auto &c : found) {
            m_name->addItem(c.name);
            m_name->setItemData(m_name->count() - 1,
                                QStringLiteral("%1\nVID:PID %2:%3")
                                    .arg(c.path, QString::number(c.vendor, 16).rightJustified(4, '0'),
                                         QString::number(c.product, 16).rightJustified(4, '0')),
                                Qt::ToolTipRole);
        }
        selectName(keep);
        m_detected = names;
    }

    if (!error.isEmpty())
        m_detectInfo->setText(tr("Could not start controller detection (SDL3): %1").arg(error));
    else if (names.isEmpty())
        m_detectInfo->setText(tr("No controllers detected"));
    else
        m_detectInfo->setText(names.size() == 1 ? tr("1 controller detected.")
                                                : tr("%1 controllers detected.").arg(names.size()));
}

// The list cannot be typed in, so a saved controller that is not connected gets an entry of its own.
void EditorPage::selectName(const QString &name)
{
    int index = -1;
    for (int i = 0; i < m_name->count() && index < 0; ++i)
        if (InputProbe::normalize(m_name->itemText(i)) == InputProbe::normalize(name)) index = i;
    if (index < 0 && !name.isEmpty()) {
        m_name->addItem(name);
        index = m_name->count() - 1;
        m_name->setItemData(index, tr("Not connected"), Qt::ToolTipRole);
    }
    m_name->setCurrentIndex(index);
}

void EditorPage::clearBindings()
{
    m_monitor->stop();
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) w->clearBinding();
    m_extraRows.clear();
    updateHiddenNote();
    m_autoInfo->hide();
    ++m_mapRequest;
}

void EditorPage::pickController(int index)
{
    const QString name = m_name->itemText(index);
    if (InputProbe::normalize(name) == InputProbe::normalize(m_picked)) return;
    m_picked = name;
    holdController();
    // A new controller starts empty; an existing one keeps its mapping unless the automatic one succeeds.
    if (m_index < 0) clearBindings();
    autoMap(AutoMap::Face::Printed);
}

void EditorPage::autoMap(AutoMap::Face face, int attempt)
{
    m_monitor->stop();
    const int request = ++m_mapRequest;
    auto report = [this](const QString &text, bool error = false) {
        m_autoInfo->setProperty("error", error);   // in red
        m_autoInfo->style()->unpolish(m_autoInfo);
        m_autoInfo->style()->polish(m_autoInfo);
        m_autoInfo->setText(text);
        m_autoInfo->show();
    };
    const QString name = m_name->currentText().trimmed();
    if (name.isEmpty()) return report(tr("Choose the controller first"));

    holdController();
    // Listed by the kernel even while the service hides it. If it is not there, it is unplugged: say so at once.
    // An empty list means it could not be read, which says nothing about the controller.
    const QList<InputProbe::Entry> entries = InputProbe::entries();
    const bool plugged = entries.isEmpty() || std::any_of(entries.cbegin(), entries.cend(), [&](const InputProbe::Entry &e) {
        return InputProbe::normalize(e.name) == InputProbe::normalize(name);
    });
    if (!plugged) return report(tr("Controller not found. Is it connected?"), true);

    const AutoMap::Result found = AutoMap::forDevice(name, face);
    // A running service takes a moment to let go of the controller: try again for up to 3 seconds.
    if (attempt < 15 && (found.status == AutoMap::Status::NotConnected || found.status == AutoMap::Status::NoPermission)) {
        QTimer::singleShot(200, this, [this, face, attempt, request] {
            if (request != m_mapRequest || !isVisible()) return;
            refreshDetected(false);
            autoMap(face, attempt + 1);
        });
        return;
    }
    switch (found.status) {
    case AutoMap::Status::NotConnected: return report(tr("Controller not found. Is it connected?"), true);
    case AutoMap::Status::NoPermission: return report(tr("Stop the service first: it has taken this controller"));
    case AutoMap::Status::NotRecognized:
        return report(tr("SDL does not know the layout of this controller. Map it by pressing each control."));
    case AutoMap::Status::Failed: return report(tr("Automatic mapping failed: %1").arg(found.error));
    case AutoMap::Status::Ok: break;
    }

    clearBindings();
    QStringList missing;
    for (MapRowWidget *w : std::as_const(m_screenOrder)) {
        const auto it = found.rows.constFind(w->dst());
        if (it == found.rows.cend()) missing << w->label();
        else w->setBinding(it->src, it->invert);
    }
    if (missing.isEmpty()) m_autoInfo->hide();   // nothing to say: the rows show it
    else report(tr("Mapped automatically, except: %1.").arg(missing.join(", ")));
}

void EditorPage::updateHiddenNote()
{
    m_hiddenNote->setVisible(!m_extraRows.isEmpty());
    if (!m_extraRows.isEmpty())
        m_hiddenNote->setText(tr("This controller has %n extra mapping(s) that do not fit the virtual controller layout. "
                                 "They are kept as they are when you save.", nullptr, int(m_extraRows.size())));
}

void EditorPage::trySave()
{
    auto warn = [this](const QString &msg) { QMessageBox::warning(window(), tr("Cannot save"), msg); };

    DeviceInfo d = m_current;
    d.name = m_name->currentText().trimmed();
    if (d.name.isEmpty()) return warn(tr("Select a controller from the list."));
    if (m_store->indexOfName(d.name, m_index) >= 0)
        return warn(tr("A controller named “%1” already exists.").arg(d.name));

    static const QRegularExpression codeRe("^(ABS|BTN|KEY)_[A-Z0-9_]+$");
    d.rows.clear();
    QHash<QString, QString> usedBy;   // physical code -> label of the virtual control that has it
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) w->setInvalid(false);
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) {
        const QString value = w->src();
        if (value.isEmpty()) continue;   // unassigned: that virtual control simply is not used
        const QStringList parts = isHat(w->dst()) ? value.split(" / ") : QStringList{value};
        for (int i = 0; i < parts.size(); ++i) {
            const QString src = parts.at(i);
            if (!codeRe.match(src).hasMatch()) {
                w->setInvalid(true);
                return warn(tr("“%1” (%2) is not a valid control. Assign it again by pressing it on the controller.")
                                .arg(src, w->label()));
            }
            if (usedBy.contains(src)) {
                w->setInvalid(true);
                return warn(tr("The same physical control (%1) is assigned to “%2” and to “%3”. "
                               "Each physical control can only be used once.").arg(src, usedBy.value(src), w->label()));
            }
            usedBy.insert(src, w->label());
            const bool negative = parts.size() == 2
                ? i == 0
                : w->invert() || (isHat(w->dst()) && (src == "BTN_DPAD_UP" || src == "BTN_DPAD_LEFT"));
            d.rows.push_back({src, w->dst(), negative});
        }
    }
    for (const MapRow &r : std::as_const(m_extraRows)) {   // kept as found in the file
        if (usedBy.contains(r.src.trimmed().toUpper()) ) continue;
        d.rows.push_back(r);
    }
    if (d.rows.isEmpty()) return warn(tr("The mapping is empty: assign at least one control."));

    emit aboutToSave();
    m_store->upsert(m_index, d);
    emit saved();
    emit finished();
}
