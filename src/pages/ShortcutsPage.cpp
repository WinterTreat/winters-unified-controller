#include "pages/ShortcutsPage.h"
#include "widgets/ScrollBar.h"
#include "widgets/CaptureField.h"
#include "input/ControllerMonitor.h"
#include "widgets/Icons.h"
#include "theme/Theme.h"
#include "widgets/ToggleSwitch.h"
#include "theme/Ui.h"

#include <QHBoxLayout>
#include <QHideEvent>
#include <QGridLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStringList>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

static int btnSize() { return Ui::px(38); }
static int fabSize() { return Ui::px(56); }

// ---- What winters-unified-controller.py accepts ---------------------------------------------

// Names of the virtual controller's controls usable in a combo (CONTROL_ALIASES + the BTN_* of the profile).
static const QStringList &comboControls()
{
    static const QStringList v = {
        "LT", "RT", "LB", "RB", "L3", "R3", "START", "SELECT", "GUIDE",
        "SOUTH", "EAST", "NORTH", "WEST",
        "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT",
        "LS_UP", "LS_DOWN", "LS_LEFT", "LS_RIGHT",
        "RS_UP", "RS_DOWN", "RS_LEFT", "RS_RIGHT",
    };
    return v;
}

static const QSet<QString> &profileButtons()
{
    static const QSet<QString> v = {"BTN_SOUTH", "BTN_EAST", "BTN_NORTH", "BTN_WEST", "BTN_TL", "BTN_TR",
                                    "BTN_SELECT", "BTN_START", "BTN_MODE", "BTN_THUMBL", "BTN_THUMBR"};
    return v;
}

// Key names that the script resolves (aliases + KEY_<NAME>). Anything written as KEY_* is accepted as is.
static const QSet<QString> &knownKeys()
{
    static const QSet<QString> v = [] {
        QSet<QString> s = {"META", "SUPER", "WIN", "CTRL", "CONTROL", "ALT", "SHIFT", "ENTER", "RETURN", "ESC", "DEL",
                           "TAB", "SPACE", "BACKSPACE", "DELETE", "INSERT", "HOME", "END", "PAGEUP", "PAGEDOWN",
                           "UP", "DOWN", "LEFT", "RIGHT", "MINUS", "EQUAL", "COMMA", "DOT", "SLASH", "BACKSLASH",
                           "SEMICOLON", "APOSTROPHE", "GRAVE", "LEFTBRACE", "RIGHTBRACE", "CAPSLOCK", "SCROLLLOCK",
                           "NUMLOCK", "SYSRQ", "PAUSE", "MENU", "COMPOSE", "MUTE", "VOLUMEUP", "VOLUMEDOWN",
                           "PLAYPAUSE", "NEXTSONG", "PREVIOUSSONG", "STOPCD", "PRINT",
                           "LEFTCTRL", "RIGHTCTRL", "LEFTALT", "RIGHTALT", "LEFTSHIFT", "RIGHTSHIFT",
                           "LEFTMETA", "RIGHTMETA"};
        for (char c = 'A'; c <= 'Z'; ++c) s.insert(QString(QChar(c)));
        for (char c = '0'; c <= '9'; ++c) s.insert(QString(QChar(c)));
        for (int i = 1; i <= 24; ++i) s.insert(QString("F%1").arg(i));
        for (int i = 0; i <= 9; ++i) s.insert(QString("KP%1").arg(i));
        for (const char *k : {"KPENTER", "KPPLUS", "KPMINUS", "KPASTERISK", "KPSLASH", "KPDOT"}) s.insert(k);
        return s;
    }();
    return v;
}

static QStringList splitPlus(const QString &text)
{
    QStringList out;
    for (const QString &p : text.split('+')) {
        const QString t = p.trimmed().toUpper();
        if (!t.isEmpty()) out << t;
    }
    return out;
}

static QString validateCombo(const QStringList &parts)
{
    if (parts.isEmpty()) return QObject::tr("Enter at least one controller control (e.g. LT + RT + START).");
    for (const QString &p : parts)
        if (!comboControls().contains(p) && !profileButtons().contains(p))
            return QObject::tr("“%1” is not a control of the virtual controller. Use names like LT, RT, START or DPAD_LEFT.").arg(p);
    return {};
}

static QString validateKeys(const QStringList &parts)
{
    static const QRegularExpression full("^KEY_[A-Z0-9_]+$");
    if (parts.isEmpty()) return QObject::tr("Enter at least one key (e.g. META + W).");
    for (const QString &p : parts)
        if (!knownKeys().contains(p) && !full.match(p).hasMatch())
            return QObject::tr("“%1” is not a known key. Use names like META, CTRL, ALT, C, F5, ESC or the full KEY_* name.").arg(p);
    return {};
}

static void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

// ---- Row -----------------------------------------------------------------------------------

ShortcutRowWidget::ShortcutRowWidget(const ShortcutInfo &s, bool draft, Theme *theme, ControllerMonitor *monitor,
                                     QWidget *parent)
    : QFrame(parent), m_base(s), m_isDraft(draft)
{
    setObjectName("card");

    // Two lines, same columns:
    //   Combo | [ capture box ............ ] | [ toggle box ]
    //   Keys  | [ capture box ............ ] | [ delete ]   (a draft has no toggle box)
    auto *g = new QGridLayout(this);
    g->setContentsMargins(Ui::px(14), Ui::px(12), Ui::px(14), Ui::px(12));
    g->setHorizontalSpacing(Ui::px(10));
    g->setVerticalSpacing(Ui::px(8));

    auto *lblCombo = new QLabel(tr("Combo"));
    lblCombo->setProperty("dim", true);
    m_combo = new CaptureField(CaptureField::Controller, monitor);
    m_combo->setPlaceholder(tr("Click and press controller buttons"));
    m_combo->setToolTip(tr("Click, then hold the controls of the controller you want in the combo "
                           "(you have %1 seconds). Release one of them to finish.").arg(CaptureField::kListenSeconds));
    m_combo->setValue(s.combo);
    m_combo->setFixedHeight(ToggleBox::boxSize());

    m_on = new ToggleBox;
    m_on->setChecked(s.enabled);
    m_on->setToolTip(tr("Enable / disable this shortcut"));

    auto *lblKeys = new QLabel(tr("Keys"));
    lblKeys->setProperty("dim", true);
    m_keys = new CaptureField(CaptureField::Keyboard, nullptr);
    m_keys->setPlaceholder(tr("Click and press keyboard keys"));
    m_keys->setToolTip(tr("Click, then hold the keys you want (you have %1 seconds). "
                          "Release one of them to finish.").arg(CaptureField::kListenSeconds));
    m_keys->setValue(s.keys);
    m_keys->setFixedHeight(ToggleBox::boxSize());

    m_error = new QLabel;
    m_error->setProperty("error", true);
    m_error->setWordWrap(true);
    m_error->hide();

    g->addWidget(lblCombo, 0, 0, Qt::AlignVCenter);
    g->addWidget(m_combo, 0, 1);
    if (draft) {   // a new shortcut starts enabled; the on/off box only makes sense once it exists
        m_on->setParent(this);
        m_on->hide();
    } else {
        g->addWidget(m_on, 0, 2, Qt::AlignLeft | Qt::AlignVCenter);
    }
    g->addWidget(lblKeys, 1, 0, Qt::AlignVCenter);
    g->addWidget(m_keys, 1, 1);
    g->addWidget(m_error, 2, 0, 1, 3);
    g->setColumnStretch(1, 1);
    g->setColumnMinimumWidth(0, Ui::px(48));   // grows with the labels ("Combo" / "Keys" in other languages)

    // Last column of the second line: delete (saved shortcut) or discard (draft)
    auto *actions = new QHBoxLayout;
    actions->setSpacing(Ui::px(6));
    actions->setContentsMargins(0, 0, 0, 0);
    const QColor red("#e5534b");
    auto styleDelete = [theme, red](SvgButton *b) {
        // Red icon on the same faint background as the other buttons.
        QColor fg = theme->foreground();
        QColor border = fg;
        border.setAlpha(Theme::boost(30, 0.3));
        b->setColors(red, Theme::tint(fg, 20), Theme::tint(fg, 42), Theme::tint(fg, 64), border);
    };
    if (draft) {
        // A draft has no add button (it is added by itself), only the trash, in the same place as a saved row's.
        auto *cancel = new SvgButton("delete.svg");
        cancel->setFixedSize(ToggleBox::boxSize(), ToggleBox::boxSize());
        cancel->setIconSize(Ui::px(22));
        cancel->setToolTip(tr("Discard"));
        styleDelete(cancel);
        connect(theme, &Theme::changed, cancel, [cancel, styleDelete] { styleDelete(cancel); });
        connect(cancel, &QAbstractButton::clicked, this, &ShortcutRowWidget::cancelRequested);
        actions->addWidget(cancel);
    } else {
        auto *del = new SvgButton("delete.svg");
        del->setFixedSize(ToggleBox::boxSize(), ToggleBox::boxSize());
        del->setIconSize(Ui::px(22));
        del->setToolTip(tr("Delete shortcut"));
        styleDelete(del);
        connect(theme, &Theme::changed, del, [del, styleDelete] { styleDelete(del); });
        connect(del, &QAbstractButton::clicked, this, &ShortcutRowWidget::removeRequested);
        actions->addWidget(del);
    }
    g->addLayout(actions, 1, 2, Qt::AlignLeft | Qt::AlignVCenter);

    connect(m_combo, &CaptureField::listeningChanged, this, &ShortcutRowWidget::listeningChanged);
    connect(m_keys, &CaptureField::listeningChanged, this, &ShortcutRowWidget::listeningChanged);

    // A capture replaces the whole value of its field. A saved shortcut is written right away (if valid);
    // a draft is added as soon as both fields have a value.
    auto onCaptured = [this] {
        if (!m_isDraft) emit edited();
        else if (!m_combo->value().isEmpty() && !m_keys->value().isEmpty()) emit addRequested();
    };
    connect(m_combo, &CaptureField::captured, this, onCaptured);
    connect(m_keys, &CaptureField::captured, this, onCaptured);
    if (!draft) connect(m_on, &QAbstractButton::toggled, this, &ShortcutRowWidget::edited);
}

ShortcutInfo ShortcutRowWidget::info() const
{
    ShortcutInfo s = m_base;
    s.combo = splitPlus(m_combo->value()).join(" + ");
    s.keys = splitPlus(m_keys->value()).join(" + ");
    s.enabled = m_on->isChecked();
    return s;
}

QString ShortcutRowWidget::error() const
{
    const QString e = validateCombo(splitPlus(m_combo->value()));
    return e.isEmpty() ? validateKeys(splitPlus(m_keys->value())) : e;
}

void ShortcutRowWidget::showError(const QString &msg)
{
    m_error->setText(msg);
    m_error->setVisible(!msg.isEmpty());
    const bool comboBad = !validateCombo(splitPlus(m_combo->value())).isEmpty();
    const bool keysBad = !validateKeys(splitPlus(m_keys->value())).isEmpty();
    m_combo->setInvalid(!msg.isEmpty() && comboBad);
    m_keys->setInvalid(!msg.isEmpty() && keysBad);
    repolish(m_error);
}

void ShortcutRowWidget::normalize()
{
    const ShortcutInfo s = info();
    m_combo->setValue(s.combo);
    m_keys->setValue(s.keys);
}

void ShortcutRowWidget::focusCombo() { m_combo->setFocus(); }

bool ShortcutRowWidget::isBlank() const { return m_combo->value().isEmpty() && m_keys->value().isEmpty(); }

void ShortcutRowWidget::setLocked(bool locked)
{
    if (locked == m_locked) return;
    m_locked = locked;
    for (QWidget *w : findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
        if (qobject_cast<QLabel *>(w)) continue;
        auto *field = qobject_cast<CaptureField *>(w);
        if (!field || !field->isListening()) w->setEnabled(!locked);
    }
}

// ---- Page ----------------------------------------------------------------------------------

ShortcutsPage::ShortcutsPage(ConfigStore *store, Theme *theme, QWidget *parent)
    : QWidget(parent), m_store(store), m_theme(theme), m_monitor(new ControllerMonitor(store, this))
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(Ui::px(28), Ui::px(24), Ui::px(28), Ui::px(28));
    v->setSpacing(Ui::px(14));

    // Header: back (icon only) · title · [restart] [start/stop] [logs] [settings]
    auto *head = new QHBoxLayout;
    head->setSpacing(Ui::px(10));
    m_back = new SvgButton("back.svg");
    m_back->setFixedSize(btnSize(), btnSize());
    m_back->setIconSize(Ui::px(22));
    m_back->setTrimToContent(true);
    m_back->setIconOffset(QPointF(-Ui::px(1), 0));   // the chevron looks better 2 px further left
    m_back->setToolTip(tr("Back"));
    auto *title = new QLabel(tr("Keyboard shortcuts"));
    title->setObjectName("title");
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // may be cut off in a narrow window
    head->addWidget(m_back, 0, Qt::AlignVCenter);
    head->addSpacing(Ui::px(2));
    head->addWidget(title, 1, Qt::AlignVCenter);
    m_headerButtons = new QHBoxLayout;
    m_headerButtons->setSpacing(Ui::px(10));
    head->addLayout(m_headerButtons);
    v->addLayout(head);

    // List
    m_scroll = new QScrollArea;
    m_scroll->setVerticalScrollBar(new ScrollBar(Qt::Vertical, m_scroll));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget;
    m_rows = new QVBoxLayout(host);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(Ui::px(10));
    m_rows->addStretch(1);
    m_scroll->setWidget(host);
    // Air between the cards and the scroll bar, only while the bar is there (otherwise the cards keep the full width).
    connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, [this](int, int max) {
        const int right = max > 0 ? Ui::px(12) : 0;
        if (m_rows->contentsMargins().right() != right) m_rows->setContentsMargins(0, 0, right, 0);
    });
    host->setAutoFillBackground(false);
    m_scroll->viewport()->setAutoFillBackground(false);
    v->addWidget(m_scroll, 1);

    m_empty = new QLabel(tr("No shortcuts yet.\nPress the + button to create the first one."));
    m_empty->setProperty("dim", true);
    m_empty->setAlignment(Qt::AlignCenter);
    v->addWidget(m_empty, 1);

    // Footer: hint + add button
    auto *foot = new QLabel(tr("Changes are saved instantly. Restart the service to apply them."));
    foot->setProperty("dim", true);
    foot->setWordWrap(true);
    m_addBtn = new SvgButton("add-controller.svg");
    m_addBtn->setShape(SvgButton::Rounded);
    m_addBtn->setRadius(Ui::px(8));
    m_addBtn->setFixedSize(fabSize(), fabSize());
    m_addBtn->setIconSize(Ui::px(30));
    m_addBtn->setToolTip(tr("Add shortcut"));
    m_addBtn->setEnabled(!m_store->readOnly());
    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(Ui::px(12));
    bottom->addWidget(foot, 1, Qt::AlignVCenter);
    bottom->addWidget(m_addBtn, 0, Qt::AlignBottom);
    v->addLayout(bottom);

    connect(m_back, &QAbstractButton::clicked, this, &ShortcutsPage::backRequested);
    connect(m_addBtn, &QAbstractButton::clicked, this, &ShortcutsPage::startDraft);
    connect(m_store, &ConfigStore::shortcutsChanged, this, &ShortcutsPage::rebuild);
    connect(m_theme, &Theme::changed, this, &ShortcutsPage::applyTheme);

    applyTheme();
    rebuild();
}

// One change at a time: while a field is waiting for input, the rest of the list is locked.
void ShortcutsPage::setLocked(bool locked)
{
    for (auto *row : m_scroll->widget()->findChildren<ShortcutRowWidget *>()) row->setLocked(locked);
    m_addBtn->setEnabled(!locked && !m_store->readOnly());
}

void ShortcutsPage::applyTheme()
{
    m_back->setNeutral(m_theme->foreground());
    const QColor acc = Theme::accent();
    m_addBtn->setColors(Theme::onAccent(), acc, Theme::accentHover(), Theme::accentPressed());
}

void ShortcutsPage::rebuild()
{
    while (m_rows->count() > 1) {
        QLayoutItem *it = m_rows->takeAt(0);
        if (QWidget *w = it->widget()) w->deleteLater();
        delete it;
    }
    m_draft = nullptr;
    m_addBtn->setEnabled(!m_store->readOnly());

    for (int i = 0; i < m_store->shortcutCount(); ++i) {
        auto *row = new ShortcutRowWidget(m_store->shortcut(i), false, m_theme, m_monitor);
        row->setEnabled(!m_store->readOnly());
        connect(row, &ShortcutRowWidget::listeningChanged, this, &ShortcutsPage::setLocked);
        connect(row, &ShortcutRowWidget::edited, this, [this, i, row] { saveRow(i, row); });
        connect(row, &ShortcutRowWidget::removeRequested, this, [this, i] { m_store->removeShortcut(i); });
        m_rows->insertWidget(m_rows->count() - 1, row);
        if (const QString err = row->error(); !err.isEmpty()) row->showError(err);   // invalid hand-written entry
    }
    m_scroll->setVisible(m_store->shortcutCount() > 0);
    m_empty->setVisible(m_store->shortcutCount() == 0);
}

void ShortcutsPage::saveRow(int index, ShortcutRowWidget *row)
{
    const QString err = row->error();
    row->showError(err);
    if (!err.isEmpty()) return;   // never write something the script cannot start with
    row->normalize();
    m_store->setShortcut(index, row->info());
}

void ShortcutsPage::startDraft()
{
    if (m_store->readOnly()) return;
    if (m_draft) {
        m_draft->focusCombo();
        return;
    }
    m_draft = new ShortcutRowWidget(ShortcutInfo(), true, m_theme, m_monitor);
    ShortcutRowWidget *draft = m_draft;
    connect(draft, &ShortcutRowWidget::listeningChanged, this, &ShortcutsPage::setLocked);
    connect(draft, &ShortcutRowWidget::cancelRequested, this, &ShortcutsPage::discardDraft);
    connect(draft, &ShortcutRowWidget::addRequested, this, [this, draft] {
        const QString err = draft->error();
        draft->showError(err);
        if (!err.isEmpty()) return;
        m_store->addShortcut(draft->info());   // emits shortcutsChanged -> the list is rebuilt
    });
    m_rows->insertWidget(0, draft);
    m_scroll->setVisible(true);
    m_empty->setVisible(false);
    QTimer::singleShot(0, this, [this, draft] {
        m_scroll->verticalScrollBar()->setValue(0);
        draft->focusCombo();
    });
}

void ShortcutsPage::discardDraft()
{
    if (!m_draft) return;
    m_draft->hide();
    m_draft->deleteLater();
    m_draft = nullptr;
    m_scroll->setVisible(m_store->shortcutCount() > 0);
    m_empty->setVisible(m_store->shortcutCount() == 0);
}

void ShortcutsPage::hideEvent(QHideEvent *e)
{
    QWidget::hideEvent(e);
    // spontaneous = the window was minimized, the user did not leave the screen
    if (!e->spontaneous() && m_draft && m_draft->isBlank()) discardDraft();
}
