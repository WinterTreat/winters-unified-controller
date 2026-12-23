#pragma once
#include <QPointer>
#include <functional>
#include <QPushButton>
#include <QSet>
#include <QStringList>
#include <QTimer>

class ControllerMonitor;

// A field that is filled by pressing things instead of typing.
//
//  * Idle: shows its value (or a placeholder) and is just a clickable box.
//  * Click: it listens for a few seconds (see the constants below). If nothing is pressed in that time it goes back to idle, value untouched.
//    Clicking it again, or clicking anywhere that is not a capture field, cancels; clicking another field moves there.
//  * Once something is pressed, the timeout no longer applies: everything pressed so far is collected (in the order
//    it was pressed) and, as soon as ONE of those inputs is released, the capture ends and the field takes
//    what it had collected. E.g. press LT, press RT, release either -> "LT + RT".
//
// Keyboard mode captures keys of the keyboard; Controller mode captures the controls of the virtual controller
// through a ControllerMonitor. Physical mode captures ONE raw control (BTN_SOUTH, ABS_X...) of a specific physical
// controller, whose name is given by setDeviceNameProvider(). All produce the names that
// winters-unified-controller.py understands.
class CaptureField : public QPushButton {
    Q_OBJECT
public:
    enum Mode { Keyboard, Controller, Physical };

    static constexpr int kListenSeconds = 5;   // same wait in the mapping editor and in the shortcuts screen

    CaptureField(Mode mode, ControllerMonitor *monitor, QWidget *parent = nullptr);
    ~CaptureField() override;

    QString value() const { return m_value; }
    void setValue(const QString &v);
    void setPlaceholder(const QString &p);
    void setInvalid(bool on);
    void setDeviceNameProvider(std::function<QString()> f) { m_deviceName = std::move(f); }   // Physical mode
    bool isListening() const { return m_state != Idle; }
    // `chained`: this capture follows another one, so a control may still be on its way back to rest (Physical mode).
    void startListening(bool chained = false);
    void cancel();

signals:
    void captured(const QString &value);   // the user captured a new value (already stored in the field)
    void listeningChanged(bool listening);

protected:
    bool event(QEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *e) override;   // installed on the application while listening
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    bool focusNextPrevChild(bool next) override;
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    enum State { Idle, Waiting, Capturing };

    void finish();                       // commit what was collected
    void stopListening(bool keepKeyboardGuard = false);
    void releaseGuard();                 // give the keyboard back to the desktop (X11 grab / Wayland inhibitor)
    void beginDrain();                   // capture over, but keys are still down: keep swallowing them
    void endDrain(bool notify = true);
    void press(const QString &name);
    void release(const QString &name);
    void tick();
    void refresh();
    void setFlag(const char *prop, bool on);
    void showElided();                   // sets the button text: what does not fit is replaced by "…"

    Mode m_mode;
    QPointer<ControllerMonitor> m_monitor;
    State m_state = Idle;
    QString m_value, m_placeholder;
    QString m_shown;                     // full text of the button (the button itself may show it elided)
    QStringList m_collected;
    std::function<QString()> m_deviceName;
    QString m_notice;                    // short message shown instead of the value (e.g. no controller found)
    int m_left = 0;
    QTimer m_ticker;
    bool m_grabbed = false;
    bool m_guarding = false;             // an X11 grab / Wayland inhibitor is ours right now
    bool m_pendingCaptured = false;      // "captured" is emitted once the keys are up (saving rebuilds the page)
    bool m_draining = false;             // waiting for the last pressed keys to be released
    QSet<quint32> m_held;                // physical keys (scancodes) that are down right now
    QTimer m_drainTimer;
    static CaptureField *s_draining;
    static CaptureField *s_active;       // only one field listens at a time
};
