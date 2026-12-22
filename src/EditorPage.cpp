#include "EditorPage.h"
#include "CaptureField.h"
#include "Icons.h"
#include "ControllerMonitor.h"
#include "ScrollBar.h"
#include "InputProbe.h"
#include "SdlProbe.h"
#include "Profile.h"
#include "Theme.h"
#include "ThemedComboBox.h"
#include "Zoom.h"

#include <algorithm>
#include <QHash>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QShowEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

// Sizes at the current interface zoom (see Zoom.h).
static int minLabelW() { return Zoom::px(110); }   // narrowest column of the virtual controller's names
static int rowH() { return Zoom::px(32); }         // height of a mapping row
static int groupGap() { return Zoom::px(27); }     // space between two groups of a column
static int btnSize() { return Zoom::px(38); }      // header buttons, same size as in the other screens
static int clearW() { return Zoom::px(32); }       // button that empties a binding (red trash icon)
static int barGap() { return Zoom::px(12); }       // standard space between the content and the scroll bar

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
    h->setSpacing(Zoom::px(8));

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
    clear->setFixedSize(clearW(), rowH());
    clear->setIconSize(Zoom::px(20));
    clear->setToolTip(tr("Clear"));
    auto style = [clear, theme] {
        const QColor red("#e5534b"), fg = theme->foreground();
        auto a = [](QColor c, int alpha) { c.setAlpha(alpha); return c; };
        clear->setColors(red, a(fg, 20), a(fg, 42), a(fg, 64), a(fg, 30));
    };
    style();
    connect(theme, &Theme::changed, clear, style);

    // Centered: the name may take two lines, the box and the trash button keep their height.
    h->addWidget(name, 0, Qt::AlignVCenter);
    h->addWidget(m_src, 1, Qt::AlignVCenter);
    h->addWidget(clear, 0, Qt::AlignVCenter);

    m_clear = clear;
    connect(m_src, &CaptureField::listeningChanged, this, &MapRowWidget::listeningChanged);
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

QString MapRowWidget::src() const { return m_src->value().trimmed().toUpper(); }

void MapRowWidget::setBinding(const QString &src, bool invert)
{
    m_src->setValue(src);
    m_src->setInvalid(false);
    m_keptInvert = invert && src.trimmed().toUpper().startsWith("ABS_");   // a stale flag never outlives its axis
}

void MapRowWidget::setInvalid(bool on) { m_src->setInvalid(on); }

void MapRowWidget::setLocked(bool locked)
{
    m_src->setEnabled(!locked);
    m_clear->setEnabled(!locked);
}

// -------------------------------------------------------------- pantalla

EditorPage::EditorPage(ConfigStore *store, Theme *theme, QWidget *parent)
    : QWidget(parent), m_store(store), m_monitor(new ControllerMonitor(store, this)), m_theme(theme)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Zoom::px(28), Zoom::px(20), Zoom::px(28), Zoom::px(16));
    v->setSpacing(Zoom::px(8));

    // Cabecera
    auto *head = new QHBoxLayout;
    head->setSpacing(Zoom::px(10));
    auto *back = new SvgButton("back.svg");
    back->setFixedSize(btnSize(), btnSize());
    back->setIconSize(Zoom::px(22));
    back->setTrimToContent(true);
    back->setIconOffset(QPointF(-Zoom::px(1), 0));
    back->setToolTip(tr("Back"));
    auto styleBack = [back, theme] { back->setNeutral(theme->foreground()); };
    styleBack();
    connect(theme, &Theme::changed, back, styleBack);
    m_title = new QLabel;
    m_title->setObjectName("title");
    head->addWidget(back, 0, Qt::AlignVCenter);
    head->addSpacing(Zoom::px(2));
    head->addWidget(m_title, 1, Qt::AlignVCenter);
    v->addLayout(head);
    v->addSpacing(Zoom::px(4));

    // Nombre del mando
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    auto *pv = new QVBoxLayout(panel);
    pv->setContentsMargins(Zoom::px(16), Zoom::px(12), Zoom::px(16), Zoom::px(12));
    pv->setSpacing(Zoom::px(6));
    auto *h2 = new QLabel(tr("Physical controller"));
    h2->setObjectName("h2");
    pv->addWidget(h2);
    auto *nameRow = new QHBoxLayout;
    m_name = new ThemedComboBox;
    m_name->setEditable(true);
    m_name->setInsertPolicy(QComboBox::NoInsert);
    m_name->lineEdit()->setPlaceholderText(tr("Pick a detected controller or type its exact name"));
    m_name->setToolTip(tr("The name must match exactly what the controller reports. "
                          "Connected controllers are detected automatically."));
    // Refresh: looks for connected controllers again and updates the list (without opening it).
    auto *refresh = m_refresh = new SvgButton("restart.svg");
    const int fieldH = m_name->sizeHint().height();   // provisional: syncNameWidth() sets the real one once styled
    refresh->setFixedSize(fieldH, fieldH);
    refresh->setIconSize(Zoom::px(20));
    refresh->setToolTip(tr("Refresh the list of connected controllers"));
    auto styleRefresh = [refresh, theme] { refresh->setNeutral(theme->foreground()); };
    styleRefresh();
    connect(theme, &Theme::changed, refresh, styleRefresh);
    nameRow->setSpacing(Zoom::px(8));
    nameRow->addWidget(m_name, 1);
    nameRow->addWidget(refresh);
    pv->addLayout(nameRow);
    m_detectInfo = dimLabel({});
    pv->addWidget(m_detectInfo);
    v->addWidget(panel);
    v->addSpacing(Zoom::px(4));

    // Mapeo
    m_scroll = new QScrollArea;
    m_scroll->setVerticalScrollBar(new ScrollBar(Qt::Vertical, m_scroll));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget;
    m_rows = new QVBoxLayout(host);
    m_rows->setContentsMargins(0, 0, 0, 0);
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
        gl->setSpacing(Zoom::px(4));
        auto *lbl = new QLabel(title);
        lbl->setObjectName("groupTitle");
        gl->addWidget(lbl);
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
    m_rows->addStretch(1);   // free space goes below the groups
    m_scroll->setWidget(host);
    // Standard air (12 px) between the rows and the scroll bar, only while the bar is there (narrow window).
    connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [this](int, int max) {
        const int right = max > 0 ? barGap() : 0;
        if (m_rows->contentsMargins().right() != right) m_rows->setContentsMargins(0, 0, right, 0);
    });
    host->setAutoFillBackground(false);
    m_scroll->viewport()->setAutoFillBackground(false);
    v->addWidget(m_scroll, 1);

    m_hiddenNote = dimLabel({});
    m_hiddenNote->hide();
    v->addWidget(m_hiddenNote);
    v->addSpacing(Zoom::px(6));

    // Pie
    auto *foot = new QHBoxLayout;
    auto *stdBtn = new QPushButton(tr("Standard mapping"));
    stdBtn->setToolTip(tr("Assigns every virtual control the physical control with the same name (1 to 1)"));
    auto *clear = new QPushButton(tr("Clear all"));
    auto *cancel = new QPushButton(tr("Cancel"));
    auto *save = new QPushButton(tr("Save"));
    save->setObjectName("primary");
    foot->addWidget(stdBtn);
    foot->addWidget(clear);
    foot->addStretch(1);
    foot->addWidget(cancel);
    foot->addWidget(save);
    v->addLayout(foot);

    connect(back, &QPushButton::clicked, this, &EditorPage::finished);
    connect(cancel, &QPushButton::clicked, this, &EditorPage::finished);
    connect(save, &QPushButton::clicked, this, &EditorPage::trySave);
    connect(refresh, &QAbstractButton::clicked, this, [this] { refreshDetected(true); });
    m_poll = new QTimer(this);   // hotplug: the list follows the controllers being connected / unplugged
    m_poll->setInterval(1500);
    connect(m_poll, &QTimer::timeout, this, [this] { refreshDetected(false); });
    // One change at a time: while a field is waiting for a press, the rest of the mapping is locked.
    for (MapRowWidget *w : std::as_const(m_rowWidgets))
        connect(w, &MapRowWidget::listeningChanged, this, [this, w, stdBtn, clear](bool on) {
            for (MapRowWidget *other : std::as_const(m_rowWidgets))
                if (other != w) other->setLocked(on);
            stdBtn->setEnabled(!on);
            clear->setEnabled(!on);
        });
    // Once a row is assigned, the next one starts listening by itself. Queued: the capture ends from inside the
    // monitor's own signal, which has to return before the device can be opened again.
    for (MapRowWidget *w : std::as_const(m_rowWidgets))
        connect(w, &MapRowWidget::captured, this, [this, w] { captureAfter(w); }, Qt::QueuedConnection);
    connect(stdBtn, &QPushButton::clicked, this, &EditorPage::fillStandard);
    connect(clear, &QPushButton::clicked, this, &EditorPage::clearBindings);
}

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
    load(DeviceInfo(), -1);   // empty mapping: "Standard mapping" fills it only if the user asks
}

void EditorPage::openEdit(int index) { load(m_store->device(index), index); }

void EditorPage::load(const DeviceInfo &d, int index)
{
    m_loaded = true;
    m_index = index;
    m_current = d;
    m_title->setText(index < 0 ? tr("New controller") : tr("Edit controller"));
    refreshDetected(true);
    m_name->setCurrentText(d.name);
    clearBindings();
    // Each saved row goes to the row of its virtual control. What the fixed layout cannot show (a target that is
    // not one of the 19, or a second physical control for a target that already has one) is kept untouched.
    QHash<QString, MapRowWidget *> byDst;
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) byDst.insert(w->dst(), w);
    QSet<QString> filled;
    for (const MapRow &r : d.rows) {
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
}

void EditorPage::showEvent(QShowEvent *ev)
{
    QWidget::showEvent(ev);
    m_poll->start();
    syncNameWidth();   // now the style sheet is applied: the fonts (and so the widths) are the real ones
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
    const int fieldH = m_name->sizeHint().height();   // with the style sheet applied (the zoom changes it)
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
    m_name->setCurrentText(snap.name);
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
        const QString keep = m_name->currentText();   // what the user typed or picked stays as is
        m_name->clear();
        for (const auto &c : found) {
            m_name->addItem(c.name);
            m_name->setItemData(m_name->count() - 1,
                                QStringLiteral("%1\nVID:PID %2:%3")
                                    .arg(c.path, QString::number(c.vendor, 16).rightJustified(4, '0'),
                                         QString::number(c.product, 16).rightJustified(4, '0')),
                                Qt::ToolTipRole);
        }
        m_name->setCurrentText(keep);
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

void EditorPage::clearBindings()
{
    m_monitor->stop();
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) w->clearBinding();
    m_extraRows.clear();
    updateHiddenNote();
}

void EditorPage::updateHiddenNote()
{
    m_hiddenNote->setVisible(!m_extraRows.isEmpty());
    if (!m_extraRows.isEmpty())
        m_hiddenNote->setText(tr("This controller has %n extra mapping(s) that do not fit the virtual controller layout. "
                                 "They are kept as they are when you save.", nullptr, int(m_extraRows.size())));
}

void EditorPage::fillStandard()
{
    clearBindings();
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) w->setBinding(w->dst(), false);
}

void EditorPage::trySave()
{
    auto warn = [this](const QString &msg) { QMessageBox::warning(window(), tr("Cannot save"), msg); };

    DeviceInfo d = m_current;
    d.name = m_name->currentText().trimmed();
    if (d.name.isEmpty()) return warn(tr("Enter the controller name."));
    if (m_store->indexOfName(d.name, m_index) >= 0)
        return warn(tr("A controller named “%1” already exists.").arg(d.name));

    static const QRegularExpression codeRe("^(ABS|BTN|KEY)_[A-Z0-9_]+$");
    d.rows.clear();
    QHash<QString, QString> usedBy;   // physical code -> label of the virtual control that has it
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) w->setInvalid(false);
    for (MapRowWidget *w : std::as_const(m_rowWidgets)) {
        const QString src = w->src();
        if (src.isEmpty()) continue;   // unassigned: that virtual control simply is not used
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
        d.rows.push_back({src, w->dst(), w->invert()});
    }
    for (const MapRow &r : std::as_const(m_extraRows)) {   // kept as found in the file
        if (usedBy.contains(r.src.trimmed().toUpper()) ) continue;
        d.rows.push_back(r);
    }
    if (d.rows.isEmpty()) return warn(tr("The mapping is empty: assign at least one control."));

    m_store->upsert(m_index, d);
    emit finished();
}
