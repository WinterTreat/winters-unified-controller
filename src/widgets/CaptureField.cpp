#include "widgets/CaptureField.h"
#include "input/ControllerMonitor.h"
#include "input/KeyboardInhibitor.h"
#include "theme/Ui.h"

#include <QApplication>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QStyle>

namespace {

// Linux evdev scancodes -> the names the script resolves (KEY_<NAME>, plus its friendly aliases).
// Using the scancode (and not Qt's key) makes the result independent of the keyboard layout and of Shift:
// the virtual keyboard presses physical keys too.
const QHash<int, QString> &scanNames()
{
    static const QHash<int, QString> v = [] {
        QHash<int, QString> m = {
            {1, "ESC"}, {12, "MINUS"}, {13, "EQUAL"}, {14, "BACKSPACE"}, {15, "TAB"},
            {26, "LEFTBRACE"}, {27, "RIGHTBRACE"}, {28, "ENTER"}, {29, "CTRL"},
            {39, "SEMICOLON"}, {40, "APOSTROPHE"}, {41, "GRAVE"}, {42, "SHIFT"}, {43, "BACKSLASH"},
            {51, "COMMA"}, {52, "DOT"}, {53, "SLASH"}, {54, "RIGHTSHIFT"}, {55, "KPASTERISK"},
            {56, "ALT"}, {57, "SPACE"}, {58, "CAPSLOCK"}, {69, "NUMLOCK"}, {70, "SCROLLLOCK"},
            {74, "KPMINUS"}, {78, "KPPLUS"}, {83, "KPDOT"}, {96, "KPENTER"}, {97, "RIGHTCTRL"},
            {98, "KPSLASH"}, {99, "SYSRQ"}, {100, "RIGHTALT"}, {102, "HOME"}, {103, "UP"},
            {104, "PAGEUP"}, {105, "LEFT"}, {106, "RIGHT"}, {107, "END"}, {108, "DOWN"},
            {109, "PAGEDOWN"}, {110, "INSERT"}, {111, "DELETE"}, {113, "MUTE"}, {114, "VOLUMEDOWN"},
            {115, "VOLUMEUP"}, {119, "PAUSE"}, {125, "META"}, {126, "RIGHTMETA"}, {127, "COMPOSE"},
            {139, "MENU"}, {163, "NEXTSONG"}, {164, "PLAYPAUSE"}, {165, "PREVIOUSSONG"}, {166, "STOPCD"},
            {210, "PRINT"},
        };
        const char *row[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P"};
        for (int i = 0; i < 10; ++i) m.insert(16 + i, row[i]);
        const char *home[] = {"A", "S", "D", "F", "G", "H", "J", "K", "L"};
        for (int i = 0; i < 9; ++i) m.insert(30 + i, home[i]);
        const char *bottom[] = {"Z", "X", "C", "V", "B", "N", "M"};
        for (int i = 0; i < 7; ++i) m.insert(44 + i, bottom[i]);
        for (int i = 0; i < 9; ++i) m.insert(2 + i, QString::number(i + 1));   // 1..9
        m.insert(11, "0");
        for (int i = 0; i < 10; ++i) m.insert(59 + i, QString("F%1").arg(i + 1));   // F1..F10
        m.insert(87, "F11");
        m.insert(88, "F12");
        for (int i = 0; i < 12; ++i) m.insert(183 + i, QString("F%1").arg(13 + i)); // F13..F24
        const int kp[] = {71, 72, 73, 75, 76, 77, 79, 80, 81, 82};                  // KP7 KP8 KP9 KP4 KP5 KP6 KP1 KP2 KP3 KP0
        const int kpNum[] = {7, 8, 9, 4, 5, 6, 1, 2, 3, 0};
        for (int i = 0; i < 10; ++i) m.insert(kp[i], QString("KP%1").arg(kpNum[i]));
        return m;
    }();
    return v;
}

// Fallback when the platform gives no scancode (e.g. the offscreen platform): Qt's own key.
QString nameFromQtKey(int key)
{
    if (key >= Qt::Key_A && key <= Qt::Key_Z) return QString(QChar(key));
    if (key >= Qt::Key_0 && key <= Qt::Key_9) return QString(QChar(key));
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24) return QString("F%1").arg(key - Qt::Key_F1 + 1);
    static const QHash<int, QString> m = {
        {Qt::Key_Meta, "META"}, {Qt::Key_Super_L, "META"}, {Qt::Key_Control, "CTRL"}, {Qt::Key_Alt, "ALT"},
        {Qt::Key_Shift, "SHIFT"}, {Qt::Key_Return, "ENTER"}, {Qt::Key_Enter, "ENTER"}, {Qt::Key_Escape, "ESC"},
        {Qt::Key_Tab, "TAB"}, {Qt::Key_Backtab, "TAB"}, {Qt::Key_Space, "SPACE"}, {Qt::Key_Backspace, "BACKSPACE"},
        {Qt::Key_Delete, "DELETE"}, {Qt::Key_Insert, "INSERT"}, {Qt::Key_Home, "HOME"}, {Qt::Key_End, "END"},
        {Qt::Key_PageUp, "PAGEUP"}, {Qt::Key_PageDown, "PAGEDOWN"}, {Qt::Key_Up, "UP"}, {Qt::Key_Down, "DOWN"},
        {Qt::Key_Left, "LEFT"}, {Qt::Key_Right, "RIGHT"}, {Qt::Key_Minus, "MINUS"}, {Qt::Key_Equal, "EQUAL"},
        {Qt::Key_Comma, "COMMA"}, {Qt::Key_Period, "DOT"}, {Qt::Key_Slash, "SLASH"}, {Qt::Key_Backslash, "BACKSLASH"},
        {Qt::Key_Semicolon, "SEMICOLON"}, {Qt::Key_Apostrophe, "APOSTROPHE"}, {Qt::Key_QuoteLeft, "GRAVE"},
        {Qt::Key_BracketLeft, "LEFTBRACE"}, {Qt::Key_BracketRight, "RIGHTBRACE"}, {Qt::Key_CapsLock, "CAPSLOCK"},
        {Qt::Key_Menu, "MENU"}, {Qt::Key_Pause, "PAUSE"}, {Qt::Key_Print, "PRINT"},
    };
    return m.value(key);
}

QString keyName(const QKeyEvent *e)
{
    const quint32 sc = e->nativeScanCode();
    if (sc > 8) {   // xkb keycode = evdev code + 8 (X11 and Wayland)
        const QString n = scanNames().value(int(sc) - 8);
        if (!n.isEmpty()) return n;
    }
    return nameFromQtKey(e->key());
}

}  // namespace

CaptureField *CaptureField::s_active = nullptr;
CaptureField *CaptureField::s_draining = nullptr;

namespace {
// Identity of a physical key for the "is it still down" bookkeeping.
quint32 keyId(const QKeyEvent *e) { return e->nativeScanCode() ? e->nativeScanCode() : quint32(e->key()) | 0x80000000u; }
}

CaptureField::CaptureField(Mode mode, ControllerMonitor *monitor, QWidget *parent)
    : QPushButton(parent), m_mode(mode), m_monitor(monitor)
{
    setObjectName("capture");
    setAutoDefault(false);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    // The width comes from the layout, not from the text: a long text (a translation, a long combo) is elided with
    // "…" instead of forcing the screen wider or being cut off.
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_drainTimer.setSingleShot(true);
    connect(&m_drainTimer, &QTimer::timeout, this, [this] { endDrain(); });
    m_ticker.setInterval(1000);
    connect(&m_ticker, &QTimer::timeout, this, &CaptureField::tick);
    connect(this, &QAbstractButton::clicked, this, [this] { m_state == Idle ? startListening() : cancel(); });

    if (m_monitor) {
        const bool raw = mode == Physical;
        connect(m_monitor, raw ? &ControllerMonitor::rawPressed : &ControllerMonitor::controlPressed, this,
                [this](const QString &n) { press(n); });
        connect(m_monitor, raw ? &ControllerMonitor::rawReleased : &ControllerMonitor::controlReleased, this,
                [this](const QString &n) { release(n); });
    }
    refresh();
}

CaptureField::~CaptureField()
{
    blockSignals(true);   // the page may be half destroyed already
    if (m_state != Idle) stopListening();
    endDrain(false);
}

void CaptureField::setValue(const QString &v)
{
    m_value = v;
    refresh();
}

void CaptureField::setPlaceholder(const QString &p)
{
    m_placeholder = p;
    refresh();
}

void CaptureField::setInvalid(bool on) { setFlag("invalid", on); }

void CaptureField::setFlag(const char *prop, bool on)
{
    if (property(prop).toBool() == on) return;
    setProperty(prop, on);
    style()->unpolish(this);
    style()->polish(this);
    update();
}

void CaptureField::refresh()
{
    QString text;
    bool dim = false;
    if (m_state == Idle) {
        if (!m_notice.isEmpty()) { text = m_notice; dim = true; }
        else if (m_value.isEmpty()) { text = m_placeholder; dim = true; }
        else text = m_value;
    } else if (m_state == Waiting) {
        text = tr("Waiting for input…");
        dim = true;
    } else {
        text = m_collected.join(" + ");
    }
    m_shown = text;
    showElided();
    setFlag("empty", dim);
    setFlag("error", m_state == Idle && m_notice == tr("Controller not found. Is it connected?"));
    setFlag("listening", m_state != Idle);
}

// The style sheet leaves 10 px of padding plus 1 screen px (border or padding) on each side (Theme.cpp, #capture).
void CaptureField::showElided()
{
    const int room = qMax(0, width() - 2 * Ui::px(10) - 2);
    const QString t = width() > 0 ? fontMetrics().elidedText(m_shown, Qt::ElideRight, room) : m_shown;
    if (t != text()) setText(t);
}

void CaptureField::resizeEvent(QResizeEvent *e)
{
    QPushButton::resizeEvent(e);
    showElided();
}

void CaptureField::changeEvent(QEvent *e)
{
    QPushButton::changeEvent(e);
    // The font comes from the style sheet, so it can change after construction (polish, theme).
    if (e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange) showElided();
}

void CaptureField::startListening(bool chained)
{
    if (m_state != Idle || !isEnabled()) return;
    if (s_active && s_active != this) s_active->cancel();   // a single field listens at a time
    m_notice.clear();
    m_collected.clear();

    if (m_mode != Keyboard) {
        const QString device = m_mode == Physical && m_deviceName ? m_deviceName().trimmed() : QString();
        if (m_mode == Physical && device.isEmpty()) {
            m_notice = tr("Choose the controller first");
            refresh();
            QTimer::singleShot(2000, this, [this] { if (m_state == Idle) { m_notice.clear(); refresh(); } });
            return;
        }
        const int opened = !m_monitor ? 0 : (m_mode == Physical ? m_monitor->startRaw(device, chained) : m_monitor->start());
        if (opened == 0) {
            // Nothing to listen to: tell the user for a moment instead of waiting for nothing.
            if (m_mode == Physical && m_monitor && m_monitor->deniedCount() > 0)
                m_notice = tr("Stop the service first: it has taken this controller");
            else if (m_monitor && m_monitor->deniedCount() > 0)
                m_notice = tr("No permission to read the controller");
            else if (m_mode == Physical)
                m_notice = tr("Controller not found. Is it connected?");
            else if (m_monitor && !m_monitor->virtualPresent())
                m_notice = tr("Service not running");
            else
                m_notice = tr("No controller input available");
            refresh();
            QTimer::singleShot(2000, this, [this] { if (m_state == Idle) { m_notice.clear(); refresh(); } });
            return;
        }
    } else {
        if (s_draining) s_draining->endDrain();   // a previous field may still be holding the guard
        m_held.clear();
        setFocus(Qt::OtherFocusReason);
        // Keep the desktop's own shortcuts (e.g. META + W in KDE Plasma) from firing while the keys are captured.
        //  * X11: an active keyboard grab.
        //  * Wayland: the compositor is asked to stop processing its shortcuts for this window
        //    (zwp_keyboard_shortcuts_inhibit_v1, supported by KWin, Mutter, Sway...).
        if (QGuiApplication::platformName() == QLatin1String("xcb")) {
            grabKeyboard();
            m_grabbed = true;
        }
        KeyboardInhibitor::acquire(window());
        m_guarding = true;
    }
    s_active = this;
    m_state = Waiting;
    m_left = kListenSeconds;
    m_ticker.start();
    qApp->installEventFilter(this);
    refresh();
    emit listeningChanged(true);
}

void CaptureField::releaseGuard()
{
    if (!m_guarding) return;
    m_guarding = false;
    if (m_grabbed) { releaseKeyboard(); m_grabbed = false; }
    KeyboardInhibitor::release();
}

void CaptureField::beginDrain()
{
    m_draining = true;
    s_draining = this;
    m_drainTimer.start(3000);   // safety net: never keep the keyboard away from the desktop for long
}

void CaptureField::endDrain(bool notify)
{
    m_drainTimer.stop();
    if (s_draining == this) s_draining = nullptr;
    if (!m_draining) return;
    m_draining = false;
    m_held.clear();
    releaseGuard();
    if (m_pendingCaptured) {
        m_pendingCaptured = false;
        if (notify) emit captured(m_value);   // may delete this field (the page rebuilds itself on save)
    }
}

void CaptureField::stopListening(bool keepKeyboardGuard)
{
    m_ticker.stop();
    qApp->removeEventFilter(this);
    if (s_active == this) s_active = nullptr;
    if (m_mode == Keyboard && !keepKeyboardGuard) releaseGuard();
    if (m_mode != Keyboard && m_monitor) m_monitor->stop();
    const bool was = m_state != Idle;
    m_state = Idle;
    m_collected.clear();
    if (was) emit listeningChanged(false);
}

void CaptureField::cancel()
{
    if (m_state == Idle) return;
    stopListening();
    refresh();
}

void CaptureField::tick()
{
    if (m_state != Waiting) return;   // once something is pressed the time limit no longer applies
    if (--m_left <= 0) cancel();
}

void CaptureField::finish()
{
    const QStringList got = m_collected;
    // Keys still held down (e.g. META after letting go of W) keep the desktop's shortcuts blocked until released.
    const bool drain = m_mode == Keyboard && m_guarding && !m_held.isEmpty();
    stopListening(drain);
    if (!got.isEmpty()) {
        m_value = got.join(" + ");
        refresh();
        if (drain) m_pendingCaptured = true;
        else emit captured(m_value);
    } else {
        refresh();
    }
    if (drain) beginDrain();
}

void CaptureField::press(const QString &name)
{
    if (m_state == Idle) return;
    if (m_mode == Physical && !m_collected.isEmpty() && !m_collected.contains(name)) return;   // one control only
    m_state = Capturing;
    if (!m_collected.contains(name)) m_collected << name;
    refresh();
}

void CaptureField::release(const QString &name)
{
    if (m_state != Capturing || !m_collected.contains(name)) return;
    finish();   // the first release of something that belongs to the combo closes the capture
}

bool CaptureField::event(QEvent *e)
{
    // While listening every key belongs to the capture: no application shortcut may take it.
    if (e->type() == QEvent::ShortcutOverride && (m_state != Idle || m_draining) && m_mode == Keyboard) {
        e->accept();
        return true;
    }
    return QPushButton::event(e);
}

// A click outside the capture fields cancels. It is not consumed: whatever was clicked still gets it. A click on an
// enabled field is left to that field (itself: cancels; another one: takes over).
bool CaptureField::eventFilter(QObject *watched, QEvent *e)
{
    if ((e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) && watched->isWidgetType()) {
        const auto *field = qobject_cast<CaptureField *>(watched);
        if (!field || !field->isEnabled()) cancel();
    }
    return QPushButton::eventFilter(watched, e);
}

bool CaptureField::focusNextPrevChild(bool next)
{
    if ((m_state != Idle || m_draining) && m_mode == Keyboard) return false;   // Tab is a key like any other here
    return QPushButton::focusNextPrevChild(next);
}

void CaptureField::keyPressEvent(QKeyEvent *e)
{
    if (m_draining) {   // the capture is over; these are the last keys of the combination still going up
        e->accept();
        if (!e->isAutoRepeat()) m_held.insert(keyId(e));
        return;
    }
    if (m_state == Idle) {
        QPushButton::keyPressEvent(e);   // Space / Enter activate it like any button
        return;
    }
    if (m_mode != Keyboard) {
        if (e->key() == Qt::Key_Escape) cancel();
        return;   // the controller decides, not the keyboard
    }
    e->accept();
    if (e->isAutoRepeat()) return;
    m_held.insert(keyId(e));
    const QString n = keyName(e);
    if (n.isEmpty()) return;
    press(n);
}

void CaptureField::keyReleaseEvent(QKeyEvent *e)
{
    if (m_draining) {
        e->accept();
        if (e->isAutoRepeat()) return;
        m_held.remove(keyId(e));
        if (m_held.isEmpty()) m_drainTimer.start(120);   // a short grace period, then the desktop gets the keyboard back
        return;
    }
    if (m_state == Idle) {
        QPushButton::keyReleaseEvent(e);
        return;
    }
    if (m_mode != Keyboard) return;
    e->accept();
    if (e->isAutoRepeat()) return;
    m_held.remove(keyId(e));
    const QString n = keyName(e);
    if (n.isEmpty()) return;
    release(n);
}

void CaptureField::focusOutEvent(QFocusEvent *e)
{
    QPushButton::focusOutEvent(e);
    if (m_mode == Keyboard && m_state != Idle) cancel();   // the keys would go elsewhere
    endDrain();
}

void CaptureField::hideEvent(QHideEvent *e)
{
    QPushButton::hideEvent(e);
    cancel();
    endDrain();
}
