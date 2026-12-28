#pragma once
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>

class ConfigStore;
class QSocketNotifier;
struct MapRow;
struct DeviceInfoRef;

// Watches which controls of the virtual controller are pressed, with the same names and rules that
// winters-unified-controller.py uses for the combos of a shortcut (LT, RT, LB, DPAD_UP, LS_LEFT...).
//
// Two kinds of devices are read (evdev, read-only: nothing is grabbed):
//  * The virtual controller itself ("virtual_name"), which exists while the service is running. Its events are
//    already what the shortcut engine evaluates.
//  * The physical controllers listed (and enabled) in controllers.json, translated with their own "mapping" exactly
//    as the script does. While the service runs they are grabbed by it and stay silent, so there is no double
//    counting; while it is stopped they are the only source.
class ControllerMonitor : public QObject {
    Q_OBJECT
public:
    explicit ControllerMonitor(ConfigStore *store, QObject *parent = nullptr);
    ~ControllerMonitor() override;

    // Name of an evdev code (type EV_KEY or EV_ABS) as written in a "mapping"; empty if the app does not use it.
    static QString codeName(int type, int code);

    // Opens the devices that are available right now. Returns how many could be opened (0 = nothing to listen to).
    int start();
    // Opens only the physical controller called `deviceName` and reports its RAW controls (BTN_SOUTH, ABS_X...)
    // through rawPressed / rawReleased, without any mapping. Used to capture "which control is this?" in the editor.
    // Axes count as pressed when they move away from their resting position. Returns how many devices were opened.
    // With `keepRest` the resting positions read by the previous startRaw() are reused, and an axis that is still away
    // from its own is ignored until it gets back: a trigger being let go must not count as a new press.
    int startRaw(const QString &deviceName, bool keepRest = false);
    // For the input test screen. An empty name reads only the virtual controller; otherwise only that physical
    // controller, translated with `rows`. Emits inspected() on every report.
    int startInspect(const QString &deviceName, const QVector<MapRow> &rows);
    bool isDown(const QString &control) const { return m_down.contains(control); }   // "LT", "SOUTH"...
    double axis(int code) const;          // virtual axis, -1..1 (triggers 0..1)
    bool lostDevice() const;              // a device being read was unplugged / removed
    void stop();
    bool isActive() const { return !m_sources.isEmpty(); }
    // After a start() that returned 0: how many device nodes exist but could not be read (permissions), and
    // whether the virtual controller was in the system's device list at all (i.e. the service is running).
    int deniedCount() const { return m_denied; }
    bool virtualPresent() const { return m_virtualPresent; }
    // After a start() that returned 0: a one-line description of what was looked for and what the system has.
    QString diagnostics() const { return m_diagnostics; }

signals:
    void inspected();
    void controlPressed(const QString &name);    // e.g. "LT"
    void controlReleased(const QString &name);
    void rawPressed(const QString &code);        // e.g. "BTN_SOUTH", "ABS_X" (startRaw only)
    void rawReleased(const QString &code);

private:
    struct Source;
    int scan(const QHash<QString, DeviceInfoRef> &wanted, bool vendorFallback, const QString &lookingFor);
    void evaluateRaw(Source *src);
    void openSource(const QString &devPath, const DeviceInfoRef &ref);
    void onReadable(Source *src);
    void evaluate(Source *src);
    void recompute();

    ConfigStore *m_store;
    QVector<Source *> m_sources;
    QVector<Source *> m_dead;   // stopped, waiting to be freed
    int m_denied = 0;
    bool m_virtualPresent = false;
    QString m_diagnostics;
    bool m_raw = false;     // startRaw() mode: raw codes instead of virtual-controller control names
    QHash<QString, QHash<int, int>> m_rest;   // raw mode: device node -> axis -> resting value
    QSet<QString> m_down;   // controls currently pressed (union of all sources)
};
