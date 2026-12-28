#include "input/ControllerMonitor.h"
#include "core/ConfigStore.h"
#include "input/InputProbe.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

// ---- The virtual controller's profile (same as winters-unified-controller.py) -------------------------------

struct Range { int min, max; };

const QHash<int, Range> &virtualRanges()
{
    static const QHash<int, Range> v = {
        {ABS_X, {-32768, 32767}}, {ABS_Y, {-32768, 32767}}, {ABS_RX, {-32768, 32767}}, {ABS_RY, {-32768, 32767}},
        {ABS_Z, {0, 255}}, {ABS_RZ, {0, 255}}, {ABS_HAT0X, {-1, 1}}, {ABS_HAT0Y, {-1, 1}},
    };
    return v;
}

// CONTROL_ALIASES of the script: a control is a button, or one side of an axis.
struct Control { const char *name; bool isKey; int code; int dir; };

const QVector<Control> &controls()
{
    static const QVector<Control> v = {
        {"LT", false, ABS_Z, 1}, {"RT", false, ABS_RZ, 1},
        {"LB", true, BTN_TL, 0}, {"RB", true, BTN_TR, 0},
        {"L3", true, BTN_THUMBL, 0}, {"R3", true, BTN_THUMBR, 0},
        {"START", true, BTN_START, 0}, {"SELECT", true, BTN_SELECT, 0}, {"GUIDE", true, BTN_MODE, 0},
        {"SOUTH", true, BTN_SOUTH, 0}, {"EAST", true, BTN_EAST, 0}, {"NORTH", true, BTN_NORTH, 0}, {"WEST", true, BTN_WEST, 0},
        {"DPAD_UP", false, ABS_HAT0Y, -1}, {"DPAD_DOWN", false, ABS_HAT0Y, 1},
        {"DPAD_LEFT", false, ABS_HAT0X, -1}, {"DPAD_RIGHT", false, ABS_HAT0X, 1},
        {"LS_UP", false, ABS_Y, -1}, {"LS_DOWN", false, ABS_Y, 1},
        {"LS_LEFT", false, ABS_X, -1}, {"LS_RIGHT", false, ABS_X, 1},
        {"RS_UP", false, ABS_RY, -1}, {"RS_DOWN", false, ABS_RY, 1},
        {"RS_LEFT", false, ABS_RX, -1}, {"RS_RIGHT", false, ABS_RX, 1},
    };
    return v;
}

// ---- Names of the evdev codes that a "mapping" can use ------------------------------------------------------

using Code = QPair<int, int>;   // (EV_KEY | EV_ABS, code)

#define C_ABS(n) {#n, {EV_ABS, n}}
#define C_BTN(n) {#n, {EV_KEY, n}}

const QHash<QString, Code> &codeTable()
{
    static const QHash<QString, Code> v = {
        C_ABS(ABS_X), C_ABS(ABS_Y), C_ABS(ABS_Z), C_ABS(ABS_RX), C_ABS(ABS_RY), C_ABS(ABS_RZ),
        C_ABS(ABS_THROTTLE), C_ABS(ABS_RUDDER), C_ABS(ABS_WHEEL), C_ABS(ABS_GAS), C_ABS(ABS_BRAKE),
        C_ABS(ABS_HAT0X), C_ABS(ABS_HAT0Y), C_ABS(ABS_HAT1X), C_ABS(ABS_HAT1Y),
        C_ABS(ABS_HAT2X), C_ABS(ABS_HAT2Y), C_ABS(ABS_HAT3X), C_ABS(ABS_HAT3Y),
        C_ABS(ABS_PRESSURE), C_ABS(ABS_DISTANCE), C_ABS(ABS_TILT_X), C_ABS(ABS_TILT_Y), C_ABS(ABS_MISC),
        C_BTN(BTN_SOUTH), C_BTN(BTN_EAST), C_BTN(BTN_NORTH), C_BTN(BTN_WEST), C_BTN(BTN_C), C_BTN(BTN_Z),
        C_BTN(BTN_A), C_BTN(BTN_B), C_BTN(BTN_X), C_BTN(BTN_Y),
        C_BTN(BTN_TL), C_BTN(BTN_TR), C_BTN(BTN_TL2), C_BTN(BTN_TR2),
        C_BTN(BTN_SELECT), C_BTN(BTN_START), C_BTN(BTN_MODE), C_BTN(BTN_THUMBL), C_BTN(BTN_THUMBR),
        C_BTN(BTN_DPAD_UP), C_BTN(BTN_DPAD_DOWN), C_BTN(BTN_DPAD_LEFT), C_BTN(BTN_DPAD_RIGHT),
        C_BTN(BTN_TRIGGER), C_BTN(BTN_THUMB), C_BTN(BTN_THUMB2), C_BTN(BTN_TOP), C_BTN(BTN_TOP2),
        C_BTN(BTN_PINKIE), C_BTN(BTN_BASE), C_BTN(BTN_BASE2), C_BTN(BTN_BASE3), C_BTN(BTN_BASE4),
        C_BTN(BTN_BASE5), C_BTN(BTN_BASE6), C_BTN(BTN_DEAD),
        C_BTN(BTN_GEAR_DOWN), C_BTN(BTN_GEAR_UP),
        C_BTN(BTN_TRIGGER_HAPPY1), C_BTN(BTN_TRIGGER_HAPPY2), C_BTN(BTN_TRIGGER_HAPPY3), C_BTN(BTN_TRIGGER_HAPPY4),
        C_BTN(BTN_TRIGGER_HAPPY5), C_BTN(BTN_TRIGGER_HAPPY6), C_BTN(BTN_TRIGGER_HAPPY7), C_BTN(BTN_TRIGGER_HAPPY8),
        C_BTN(BTN_TRIGGER_HAPPY9), C_BTN(BTN_TRIGGER_HAPPY10), C_BTN(BTN_TRIGGER_HAPPY11), C_BTN(BTN_TRIGGER_HAPPY12),
        C_BTN(BTN_TRIGGER_HAPPY13), C_BTN(BTN_TRIGGER_HAPPY14), C_BTN(BTN_TRIGGER_HAPPY15), C_BTN(BTN_TRIGGER_HAPPY16),
    };
    return v;
}

bool isAbs(const Code &c) { return c.first == EV_ABS; }

// Code -> name, for the raw capture. Some evdev names share a number (BTN_A = BTN_SOUTH, BTN_X = BTN_NORTH...):
// the BTN_SOUTH/EAST/NORTH/WEST spelling wins, otherwise the alphabetically first one (deterministic).
const QHash<Code, QString> &codeNames()
{
    static const QHash<Code, QString> v = [] {
        const QSet<QString> preferred = {"BTN_SOUTH", "BTN_EAST", "BTN_NORTH", "BTN_WEST"};
        QHash<Code, QString> m;
        for (auto it = codeTable().cbegin(); it != codeTable().cend(); ++it) {
            const auto cur = m.constFind(it.value());
            if (cur == m.cend()) { m.insert(it.value(), it.key()); continue; }
            if (preferred.contains(*cur)) continue;
            if (preferred.contains(it.key()) || it.key() < *cur) m.insert(it.value(), it.key());
        }
        return m;
    }();
    return v;
}

// How far an axis is from its resting position (`a.value`), 0..1 of the farthest it can go from there.
double deflection(const input_absinfo &a, int value)
{
    const double travel = qMax(a.value - a.minimum, a.maximum - a.value);
    return travel > 0 ? qAbs(double(value - a.value)) / travel : 0.0;
}

// Many controllers report a trigger twice: as an analog axis and as a button that fires somewhere along the pull.
bool isTriggerButton(int code) { return code == BTN_TL2 || code == BTN_TR2; }

// An axis that rests at one end of its range, like a trigger (sticks and hats rest in the middle).
bool restsAtMinimum(const input_absinfo &a) { return a.value - a.minimum <= (a.maximum - a.minimum) / 20; }

}  // namespace

// What we need to know about one device to read it.
struct DeviceInfoRef {
    bool isVirtual = false;
    bool isRaw = false;         // report raw codes (startRaw)
    QHash<Code, Code> table;    // physical -> virtual (physical devices only)
    QSet<Code> invert;
};

static DeviceInfoRef refFromRows(const QVector<MapRow> &rows)
{
    DeviceInfoRef r;
    for (const MapRow &row : rows) {
        const auto src = codeTable().constFind(row.src.trimmed().toUpper());
        const auto dst = codeTable().constFind(row.dst.trimmed().toUpper());
        if (src == codeTable().cend() || dst == codeTable().cend()) continue;
        r.table.insert(src.value(), dst.value());
        if (row.invert) r.invert.insert(src.value());
    }
    return r;
}

struct ControllerMonitor::Source {
    int fd = -1;
    QSocketNotifier *notifier = nullptr;
    DeviceInfoRef ref;
    QHash<int, input_absinfo> srcAbs;      // physical axes that the mapping uses
    QHash<int, int> axisPressed;           // axis -> button state (to send only changes)
    QSet<int> vkeys;                       // virtual buttons that are down
    QHash<int, QHash<int, int>> hatHeld;   // virtual hat axis -> physical button held -> direction (-1 / 1)
    QHash<int, int> vaxes;                 // virtual axes' values
    QSet<QString> active;                  // controls this source holds down right now
    QHash<int, input_absinfo> rawAbs;      // raw mode: every axis the device has (with its resting value)
    QHash<int, int> rawAbsValue;           // raw mode: latest value of those axes
    QSet<int> rawReturning;                // raw mode: axes not yet back at rest since the previous capture
    QSet<int> rawKeys;                     // raw mode: buttons that are down
    QSet<int> rawHeldBack;                 // raw mode: BTN_TL2 / BTN_TR2 down, not reported (see evaluateRaw)
    bool dead = false;                     // closed by stop(); freed later (stop() can run from inside onReadable)
};

QString ControllerMonitor::codeName(int type, int code) { return codeNames().value(Code(type, code)); }

ControllerMonitor::ControllerMonitor(ConfigStore *store, QObject *parent) : QObject(parent), m_store(store) {}

ControllerMonitor::~ControllerMonitor()
{
    stop();
    qDeleteAll(m_dead);
}

// A control's release usually ends a capture, and the capture calls stop() from inside the signal we are emitting
// while reading that very source. So the devices are closed right away, but the objects are freed afterwards.
void ControllerMonitor::stop()
{
    for (Source *s : std::as_const(m_sources)) {
        s->dead = true;
        s->notifier->setEnabled(false);
        s->notifier->deleteLater();
        s->notifier = nullptr;
        if (s->fd >= 0) ::close(s->fd);
        s->fd = -1;
        m_dead.push_back(s);
    }
    m_sources.clear();
    m_down.clear();
    if (!m_dead.isEmpty())
        QTimer::singleShot(0, this, [this] { qDeleteAll(m_dead); m_dead.clear(); });
}

int ControllerMonitor::start()
{
    stop();
    m_raw = false;
    m_denied = 0;
    m_virtualPresent = false;

    // Which devices do we care about?
    const QString virt = InputProbe::normalize(m_store->virtualName());
    QHash<QString, DeviceInfoRef> wanted;   // normalized name -> how to read it
    DeviceInfoRef v;
    v.isVirtual = true;
    wanted.insert(virt, v);

    for (int i = 0; i < m_store->count(); ++i) {
        const DeviceInfo d = m_store->device(i);
        if (!d.enabled) continue;   // the script ignores disabled controllers
        const QString key = InputProbe::normalize(d.name);
        if (key == virt) continue;
        const DeviceInfoRef r = refFromRows(d.rows);
        if (!r.table.isEmpty()) wanted.insert(key, r);
    }

    return scan(wanted, true, QString("\"%1\" (%2:%3)").arg(m_store->virtualName())
                                                       .arg(m_store->virtualVendor(), 4, 16, QChar('0'))
                                                       .arg(m_store->virtualProduct(), 4, 16, QChar('0')));
}

int ControllerMonitor::startInspect(const QString &deviceName, const QVector<MapRow> &rows)
{
    stop();
    m_raw = false;
    m_denied = 0;
    m_virtualPresent = false;
    const bool isVirtual = deviceName.isEmpty();
    const QString name = isVirtual ? m_store->virtualName() : deviceName;
    DeviceInfoRef r = refFromRows(rows);
    r.isVirtual = isVirtual;
    return scan({{InputProbe::normalize(name), r}}, isVirtual, QString("\"%1\"").arg(name));
}

double ControllerMonitor::axis(int code) const
{
    const Range r = virtualRanges().value(code, {0, 0});
    double best = 0;
    for (const Source *s : m_sources) {
        const double v = s->vaxes.value(code, 0);
        const double n = r.max ? v / (v < 0 ? -r.min : r.max) : 0;
        if (qAbs(n) > qAbs(best)) best = n;
    }
    return best;
}

bool ControllerMonitor::lostDevice() const
{
    for (const Source *s : m_sources)
        if (!s->notifier->isEnabled()) return true;
    return false;
}

int ControllerMonitor::startRaw(const QString &deviceName, bool keepRest)
{
    stop();
    if (!keepRest) m_rest.clear();
    m_denied = 0;
    m_virtualPresent = false;
    m_raw = true;
    DeviceInfoRef r;
    r.isRaw = true;
    QHash<QString, DeviceInfoRef> wanted;
    wanted.insert(InputProbe::normalize(deviceName), r);
    return scan(wanted, false, QString("\"%1\"").arg(deviceName));
}

int ControllerMonitor::scan(const QHash<QString, DeviceInfoRef> &wanted, bool vendorFallback, const QString &lookingFor)
{
    // The device nodes are found in two independent ways, so that one oddity of either does not hide the virtual
    // controller: /sys/class/input/eventN/device (name + bus/vendor/product, readable by everybody) and
    // /proc/bus/input/devices (name + handlers). A device is ours if its name is one we want, or, for the virtual
    // controller, if its vendor:product is the configured one (the name may differ in spacing or quote characters).
    const int wantVendor = m_store->virtualVendor(), wantProduct = m_store->virtualProduct();
    QSet<int> seen, listed;
    QStringList listing;
    auto consider = [&](int event, const QString &name, int vendor, int product) {
        if (event < 0 || seen.contains(event)) return;
        if (!listed.contains(event)) {
            listed.insert(event);
            listing << QString("event%1 \"%2\"").arg(event).arg(name);
        }
        DeviceInfoRef ref;
        const auto it = wanted.constFind(InputProbe::normalize(name));
        if (it != wanted.cend()) {
            ref = it.value();
        } else if (vendorFallback && vendor >= 0 && wantVendor >= 0 && vendor == wantVendor && product == wantProduct) {
            ref.isVirtual = true;
        } else {
            return;
        }
        seen.insert(event);
        if (ref.isVirtual) m_virtualPresent = true;
        openSource("/dev/input/event" + QString::number(event), ref);
    };
    auto readLine = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readLine()).trimmed() : QString();
    };

    const QDir sys("/sys/class/input");
    for (const QString &node : sys.entryList({"event*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int event = node.mid(5).toInt(&ok);
        if (!ok) continue;
        const QString base = sys.filePath(node) + "/device/";
        const QString name = readLine(base + "name");
        if (name.isEmpty()) continue;
        const int vendor = readLine(base + "id/vendor").toInt(&ok, 16);
        const int vendorOk = ok ? vendor : -1;
        const int product = readLine(base + "id/product").toInt(&ok, 16);
        consider(event, name, vendorOk, ok ? product : -1);
    }

    static const QRegularExpression eventRe(R"(\bevent(\d+)\b)");
    for (const InputProbe::Entry &e : InputProbe::entries()) {
        const auto m = eventRe.match(e.handlers);
        if (m.hasMatch()) consider(m.captured(1).toInt(), e.name, -1, -1);
    }

    if (m_sources.isEmpty()) {
        m_diagnostics = QString("looking for %1; input devices seen: %2")
                            .arg(lookingFor)
                            .arg(listing.isEmpty() ? QString("none") : listing.join(", "));
    } else {
        m_diagnostics.clear();
    }
    return m_sources.size();
}

void ControllerMonitor::openSource(const QString &devPath, const DeviceInfoRef &ref)
{
    const int fd = ::open(devPath.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {   // no permission (hidden by the service) or gone: nothing to read here
        if (errno == EACCES || errno == EPERM) ++m_denied;
        return;
    }

    auto *s = new Source;
    s->fd = fd;
    s->ref = ref;
    if (ref.isRaw) {
        for (auto it = codeTable().cbegin(); it != codeTable().cend(); ++it) {
            if (!isAbs(it.value())) continue;
            input_absinfo info{};
            if (ioctl(fd, EVIOCGABS(it.value().second), &info) == 0 && info.maximum != info.minimum) {
                const int code = it.value().second;
                const int now = info.value;
                info.value = m_rest[devPath].value(code, now);   // from here on, `value` is the resting position
                m_rest[devPath].insert(code, info.value);
                s->rawAbs.insert(code, info);
                s->rawAbsValue.insert(code, now);
                if (deflection(info, now) >= m_store->analogThreshold() * 0.5) s->rawReturning.insert(code);
            }
        }
    } else if (!ref.isVirtual) {
        // Axis ranges of the physical device; mapped codes it does not have are simply never sent.
        for (auto it = ref.table.cbegin(); it != ref.table.cend(); ++it) {
            if (!isAbs(it.key())) continue;
            input_absinfo info{};
            if (ioctl(fd, EVIOCGABS(it.key().second), &info) == 0 && info.maximum != info.minimum)
                s->srcAbs.insert(it.key().second, info);
        }
    }
    s->notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(s->notifier, &QSocketNotifier::activated, this, [this, s] { onReadable(s); });
    m_sources.push_back(s);
}

// Which controls does this source hold down? (same test as ShortcutEngine._active, with a little hysteresis so that
// a stick resting right at the threshold does not flicker). Called at every SYN_REPORT, so a press and release that
// arrive in the same read are both seen.
void ControllerMonitor::evaluate(Source *s)
{
    if (s->ref.isRaw) { evaluateRaw(s); return; }
    const double thr = m_store->analogThreshold();
    QSet<QString> now;
    for (const Control &c : controls()) {
        const QString name = QString::fromLatin1(c.name);
        if (c.isKey) {
            if (s->vkeys.contains(c.code)) now.insert(name);
            continue;
        }
        const Range r = virtualRanges().value(c.code);
        if ((c.dir > 0 && r.max <= 0) || (c.dir < 0 && r.min >= 0)) continue;
        const double value = s->vaxes.value(c.code, 0);
        const double limit = c.dir > 0 ? r.max : r.min;
        const double need = s->active.contains(name) ? thr * 0.8 : thr;
        if (value / limit >= need) now.insert(name);
    }
    if (now != s->active) {
        s->active = now;
        recompute();
    }
}

// Raw mode: a button is "pressed" while it is down; an axis while it is far enough from its resting position
// (a stick in either direction, a trigger pulled, a hat pushed). Reported by evdev name.
// Exception: BTN_TL2 / BTN_TR2. If a trigger axis moves along with the button, only the axis is reported (it keeps
// the analog travel), however fast or slow the pull was. A button with no axis is reported when it is let go.
void ControllerMonitor::evaluateRaw(Source *s)
{
    const double thr = m_store->analogThreshold();
    QSet<QString> now;
    QString pulled;           // the trigger axis that has moved the most, even if still short of the threshold
    double pulledDev = 0.05;  // less than this is noise
    for (auto it = s->rawAbs.cbegin(); it != s->rawAbs.cend(); ++it) {
        const QString n = codeNames().value(Code(EV_ABS, it.key()));
        if (n.isEmpty()) continue;
        const input_absinfo &a = it.value();
        const double dev = deflection(a, s->rawAbsValue.value(it.key(), a.value));
        if (s->rawReturning.contains(it.key())) {
            if (dev < thr * 0.5) s->rawReturning.remove(it.key());
            continue;
        }
        if (dev >= (s->active.contains(n) ? thr * 0.8 : thr)) now.insert(n);
        if (dev > pulledDev && restsAtMinimum(a)) { pulled = n; pulledDev = dev; }
    }

    bool triggerButtonDown = false;
    for (int code : std::as_const(s->rawKeys)) {
        const QString n = codeNames().value(Code(EV_KEY, code));
        if (n.isEmpty()) continue;
        if (isTriggerButton(code)) {
            triggerButtonDown = true;
            if (pulled.isEmpty()) s->rawHeldBack.insert(code);
        } else {
            now.insert(n);
        }
    }
    if (triggerButtonDown && !pulled.isEmpty()) {
        now.insert(pulled);
        s->rawHeldBack.clear();
    }

    // Held back buttons that were let go without any axis moving: a digital trigger. Press now, release just below.
    QSet<QString> tapped;
    for (int code : {BTN_TL2, BTN_TR2})
        if (!s->rawKeys.contains(code) && s->rawHeldBack.remove(code))
            tapped.insert(codeNames().value(Code(EV_KEY, code)));
    if (!tapped.isEmpty()) {
        s->active = now;
        s->active.unite(tapped);
        recompute();
        if (s->dead) return;
    }

    if (now != s->active) {
        s->active = now;
        recompute();
    }
}

void ControllerMonitor::onReadable(Source *s)
{
    if (s->dead) return;
    input_event ev[64];
    for (;;) {
        const ssize_t n = ::read(s->fd, ev, sizeof(ev));
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno != EAGAIN) s->notifier->setEnabled(false);   // device unplugged
            break;
        }
        if (n == 0) break;
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i) {
            const input_event &e = ev[i];
            if (e.type == EV_SYN) {
                if (e.code == SYN_REPORT) {
                    evaluate(s);
                    if (s->dead) return;   // a listener stopped us while handling that
                    if (!s->ref.isRaw) emit inspected();
                }
                continue;
            }
            if (e.type != EV_KEY && e.type != EV_ABS) continue;

            if (s->ref.isRaw) {       // raw capture: just remember the state, evaluateRaw() decides at SYN_REPORT
                if (e.type == EV_KEY) { if (e.value) s->rawKeys.insert(e.code); else s->rawKeys.remove(e.code); }
                else if (s->rawAbs.contains(e.code)) s->rawAbsValue[e.code] = e.value;
                continue;
            }
            if (s->ref.isVirtual) {   // already virtual codes, except for X / Y (see OUTPUT_CODES in the script)
                if (e.type == EV_KEY) {
                    const int code = e.code == BTN_NORTH ? BTN_WEST : e.code == BTN_WEST ? BTN_NORTH : e.code;
                    if (e.value) s->vkeys.insert(code); else s->vkeys.remove(code);
                } else {
                    s->vaxes[e.code] = e.value;
                }
                continue;
            }

            // Physical device: same translation as Mapper.translate() in the script
            const Code in(e.type, e.code);
            const auto dst = s->ref.table.constFind(in);
            if (dst == s->ref.table.cend()) continue;
            const int dtype = dst->first, dcode = dst->second;

            if (e.type == EV_KEY) {
                if (dtype == EV_KEY) {                                         // button -> button
                    if (e.value) s->vkeys.insert(dcode); else s->vkeys.remove(dcode);
                } else if (dcode == ABS_HAT0X || dcode == ABS_HAT0Y) {         // button -> one side of the d-pad
                    auto &held = s->hatHeld[dcode];
                    if (e.value) held[e.code] = s->ref.invert.contains(in) ? -1 : 1;
                    else held.remove(e.code);
                    int sum = 0;
                    for (int dir : std::as_const(held)) sum += dir;
                    s->vaxes[dcode] = qBound(-1, sum, 1);
                } else if (virtualRanges().contains(dcode)) {                  // button -> axis
                    const Range r = virtualRanges().value(dcode);
                    s->vaxes[dcode] = e.value ? r.max : r.min;
                }
                continue;
            }
            const auto src = s->srcAbs.constFind(e.code);
            if (src == s->srcAbs.cend()) continue;
            if (dtype == EV_KEY) {                                             // axis -> button
                const int pressed = e.value >= src->minimum + (src->maximum - src->minimum) / 2 ? 1 : 0;
                if (s->axisPressed.value(e.code, -1) == pressed) continue;
                s->axisPressed[e.code] = pressed;
                if (pressed) s->vkeys.insert(dcode); else s->vkeys.remove(dcode);
            } else if (virtualRanges().contains(dcode)) {                      // axis -> axis (normalized)
                const Range r = virtualRanges().value(dcode);
                double ratio = double(e.value - src->minimum) / double(src->maximum - src->minimum);
                if (s->ref.invert.contains(in)) ratio = 1.0 - ratio;
                s->vaxes[dcode] = qRound(r.min + ratio * (r.max - r.min));
            }
        }
    }
}

void ControllerMonitor::recompute()
{
    QSet<QString> all;
    for (const Source *s : std::as_const(m_sources)) all.unite(s->active);

    if (m_raw) {
        // Raw codes: presses first, then releases (both sorted, so the order is predictable). A listener may call
        // stop() from inside a signal; then there is nothing left to report.
        QStringList pressed, released;
        for (const QString &n : std::as_const(all)) if (!m_down.contains(n)) pressed << n;
        for (const QString &n : std::as_const(m_down)) if (!all.contains(n)) released << n;
        pressed.sort();
        released.sort();
        for (const QString &n : std::as_const(pressed)) {
            if (m_sources.isEmpty()) return;
            m_down.insert(n);
            emit rawPressed(n);
        }
        for (const QString &n : std::as_const(released)) {
            if (m_sources.isEmpty()) return;
            m_down.remove(n);
            emit rawReleased(n);
        }
        return;
    }

    // Keep the order of the controls stable so the signals come in a predictable order.
    for (const Control &c : controls()) {
        const QString name = QString::fromLatin1(c.name);
        const bool was = m_down.contains(name), is = all.contains(name);
        if (is && !was) { m_down.insert(name); emit controlPressed(name); }
        else if (!is && was) { m_down.remove(name); emit controlReleased(name); }
    }
}
