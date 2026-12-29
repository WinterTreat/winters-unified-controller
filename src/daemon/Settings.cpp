#include "daemon/Settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <libevdev/libevdev.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace daemonns {
namespace {

[[noreturn]] void fail(const QString &msg) { throw ConfigError(msg.toStdString()); }

// What counts as "on" in the on/off keys: not false, 0, empty or null.
bool truthy(const QJsonValue &v, bool fallback)
{
    switch (v.type()) {
    case QJsonValue::Undefined: return fallback;
    case QJsonValue::Null: return false;
    case QJsonValue::Bool: return v.toBool();
    case QJsonValue::Double: return v.toDouble() != 0;
    case QJsonValue::String: return !v.toString().isEmpty();
    case QJsonValue::Array: return !v.toArray().isEmpty();
    case QJsonValue::Object: return !v.toObject().isEmpty();
    }
    return fallback;
}

double number(const QJsonObject &o, const char *key, double fallback)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined()) return fallback;
    if (v.isBool()) return v.toBool() ? 1 : 0;
    if (!v.isDouble() || !std::isfinite(v.toDouble())) fail(QString("'%1' must be a number").arg(key));
    return v.toDouble();
}

// A number written as "0x1209", "4617" or 4617.
int usbId(const QJsonObject &o, const char *key, int fallback)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined()) return fallback;
    if (v.isDouble() && v.toDouble() == std::floor(v.toDouble()) && std::fabs(v.toDouble()) < 1e9)
        return int(v.toDouble());
    QString s = v.toString().trimmed().toLower();
    int base = 10;
    if (s.startsWith("0x")) base = 16;
    else if (s.startsWith("0o")) base = 8;
    else if (s.startsWith("0b")) base = 2;
    if (base != 10) s = s.mid(2);
    else if (s.size() > 1 && s.startsWith('0') && s.count('0') != s.size()) s.clear();
    bool ok = false;
    const int n = s.toInt(&ok, base);
    if (!ok) fail(QString("'%1' is not a number").arg(key));
    return n;
}

QJsonObject object(const QJsonValue &v, const char *what)
{
    if (!v.isObject()) fail(QString("%1 must be an object").arg(what));
    return v.toObject();
}

QString text(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (!v.isString()) fail(QString("'%1' is missing or is not a text").arg(key));
    return v.toString();
}

QJsonArray list(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) return {};
    if (!v.isArray()) fail(QString("'%1' must be a list").arg(key));
    return v.toArray();
}

QStringList splitPlus(const QString &s)
{
    QStringList out;
    for (const QString &p : s.split('+'))
        if (!p.trimmed().isEmpty()) out << p.trimmed().toUpper();
    return out;
}

Control parseControl(const QString &name)
{
    struct Alias { const char *alias, *code; int direction; };
    static const Alias aliases[] = {
        {"LT", "ABS_Z", 1}, {"RT", "ABS_RZ", 1}, {"LB", "BTN_TL", 0}, {"RB", "BTN_TR", 0},
        {"L3", "BTN_THUMBL", 0}, {"R3", "BTN_THUMBR", 0},
        {"START", "BTN_START", 0}, {"SELECT", "BTN_SELECT", 0}, {"GUIDE", "BTN_MODE", 0},
        {"SOUTH", "BTN_SOUTH", 0}, {"EAST", "BTN_EAST", 0}, {"NORTH", "BTN_NORTH", 0}, {"WEST", "BTN_WEST", 0},
        {"DPAD_UP", "ABS_HAT0Y", -1}, {"DPAD_DOWN", "ABS_HAT0Y", 1},
        {"DPAD_LEFT", "ABS_HAT0X", -1}, {"DPAD_RIGHT", "ABS_HAT0X", 1},
        {"LS_UP", "ABS_Y", -1}, {"LS_DOWN", "ABS_Y", 1}, {"LS_LEFT", "ABS_X", -1}, {"LS_RIGHT", "ABS_X", 1},
        {"RS_UP", "ABS_RY", -1}, {"RS_DOWN", "ABS_RY", 1}, {"RS_LEFT", "ABS_RX", -1}, {"RS_RIGHT", "ABS_RX", 1},
    };
    for (const Alias &a : aliases)
        if (name == QLatin1String(a.alias)) return {a.direction != 0, resolveCode(a.code).second, a.direction};
    for (const char *b : {"BTN_SOUTH", "BTN_EAST", "BTN_NORTH", "BTN_WEST", "BTN_TL", "BTN_TR",
                          "BTN_SELECT", "BTN_START", "BTN_MODE", "BTN_THUMBL", "BTN_THUMBR"})
        if (name == QLatin1String(b)) return {false, resolveCode(b).second, 0};
    fail(QString("unknown control in a combo: '%1' (see _shortcuts_help)").arg(name));
}

// The number of an ABS_ / BTN_ / KEY_ name, or -1.
int codeOf(int type, const std::string &name)
{
    // Extra names accepted in controllers.json that libevdev does not know.
    static const std::map<std::string, int> aliases = {
        {"BTN_MISC", 256}, {"BTN_MOUSE", 272}, {"BTN_JOYSTICK", 288}, {"BTN_GAMEPAD", 304}, {"BTN_DIGI", 320},
        {"BTN_WHEEL", 336}, {"BTN_TRIGGER_HAPPY", 704}, {"KEY_MIN_INTERESTING", 113}, {"KEY_HANGUEL", 122},
        {"KEY_SCREENLOCK", 152}, {"KEY_DIRECTION", 153}, {"KEY_DASHBOARD", 204}, {"KEY_BRIGHTNESS_ZERO", 244},
        {"KEY_WIMAX", 246}, {"KEY_SCREEN", 375}, {"KEY_ZOOM", 372}, {"KEY_BRIGHTNESS_TOGGLE", 431}};
    if (name.find('\0') != std::string::npos) return -1;
    const int code = libevdev_event_code_from_name(type, name.c_str());
    if (code >= 0 || type != EV_KEY) return code;
    const auto it = aliases.find(name);
    return it == aliases.end() ? -1 : it->second;
}

}  // namespace

const std::vector<int> &profileButtons()
{
    static const std::vector<int> v = {BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR,
                                       BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR};
    return v;
}

const std::map<int, AbsRange> &profileAxes()
{
    static const std::map<int, AbsRange> v = {
        {ABS_X, {-32768, 32767, 16, 128}},  {ABS_Y, {-32768, 32767, 16, 128}},
        {ABS_RX, {-32768, 32767, 16, 128}}, {ABS_RY, {-32768, 32767, 16, 128}},
        {ABS_Z, {0, 255, 0, 0}},            {ABS_RZ, {0, 255, 0, 0}},
        {ABS_HAT0X, {-1, 1, 0, 0}},         {ABS_HAT0Y, {-1, 1, 0, 0}},
    };
    return v;
}

Code resolveCode(const std::string &name)
{
    int type = -1;
    if (name.rfind("ABS_", 0) == 0) type = EV_ABS;
    else if (name.rfind("BTN_", 0) == 0 || name.rfind("KEY_", 0) == 0) type = EV_KEY;
    else throw ConfigError("only ABS_*, BTN_* and KEY_* codes are supported: " + name);
    const int code = codeOf(type, name);
    if (code < 0) throw ConfigError("unknown code: " + name);
    return {type, code};
}

int parseKey(const std::string &name)
{
    static const std::map<std::string, std::string> aliases = {
        {"META", "KEY_LEFTMETA"}, {"SUPER", "KEY_LEFTMETA"}, {"WIN", "KEY_LEFTMETA"},
        {"CTRL", "KEY_LEFTCTRL"}, {"CONTROL", "KEY_LEFTCTRL"}, {"ALT", "KEY_LEFTALT"}, {"SHIFT", "KEY_LEFTSHIFT"},
        {"ENTER", "KEY_ENTER"}, {"RETURN", "KEY_ENTER"}, {"ESC", "KEY_ESC"}, {"DEL", "KEY_DELETE"}};
    const auto it = aliases.find(name);
    const std::string full = it != aliases.end() ? it->second : name.rfind("KEY_", 0) == 0 ? name : "KEY_" + name;
    const int code = codeOf(EV_KEY, full);
    if (code < 0) throw ConfigError("unknown key: '" + name + "' (looked up " + full + ")");
    return code;
}

Settings Settings::parse(const QByteArray &data)
{
    if (data.size() > kMaxConfigBytes) fail("the file is too large");
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError) fail(QString("%1 (at byte %2)").arg(pe.errorString()).arg(pe.offset));
    if (!doc.isObject()) fail("not a JSON object");
    const QJsonObject cfg = doc.object();
    Settings s;

    if (!cfg.value("devices").isArray()) fail("'devices' is missing or is not a list");
    const QJsonArray devices = cfg.value("devices").toArray();
    if (devices.size() > 64) fail("too many devices");
    for (const QJsonValue &v : devices) {
        const QJsonObject d = object(v, "each device");
        if (!truthy(d.value("enabled"), true)) continue;
        DeviceSpec spec;
        const QString name = text(d, "name");
        spec.name = name.toStdString();
        const QJsonValue mapping = d.value("mapping");
        const QJsonObject m = mapping.isUndefined() ? QJsonObject() : object(mapping, "'mapping'");
        for (auto it = m.begin(); it != m.end(); ++it) {
            const Code src = resolveCode(it.key().toStdString());
            const Code dst = resolveCode(it.value().toString().toStdString());
            const bool inProfile = dst.first == EV_ABS
                ? profileAxes().count(dst.second) > 0
                : std::count(profileButtons().begin(), profileButtons().end(), dst.second) > 0;
            if (!inProfile)
                fail(QString("%1: '%2' does not exist in the virtual controller profile").arg(name, it.value().toString()));
            spec.table[src] = dst;
            spec.names[src] = it.key().toStdString();
        }
        if (spec.table.empty()) fail(QString("%1: 'mapping' is empty or missing").arg(name));
        for (const QJsonValue &a : list(d, "invert_axes")) spec.invert.insert(resolveCode(a.toString().toStdString()));
        s.specs[name.toCaseFolded()] = spec;
        s.devices[name.toCaseFolded()] = QJsonDocument(d).toJson(QJsonDocument::Compact);
    }

    QJsonArray active;
    const QJsonArray shortcuts = list(cfg, "shortcuts");
    if (shortcuts.size() > 256) fail("too many shortcuts");
    for (const QJsonValue &v : shortcuts) {
        const QJsonObject d = object(v, "each shortcut");
        if (!truthy(d.value("enabled"), true)) continue;
        active.append(d);
        const QStringList combo = splitPlus(text(d, "combo")), keys = splitPlus(text(d, "keys"));
        if (combo.isEmpty() || keys.isEmpty()) fail("incomplete shortcut");
        if (combo.size() > 32 || keys.size() > 16) fail("shortcut with too many controls or keys");
        Shortcut sc;
        for (const QString &n : combo) sc.controls.insert(parseControl(n));
        for (const QString &n : keys) sc.keys.push_back(parseKey(n.toStdString()));
        sc.hold = truthy(d.value("hold"), false);
        sc.label = (combo.join(" + ") + " -> " + keys.join(" + ")).toStdString();
        s.shortcuts.push_back(sc);
    }

    for (const QJsonValue &a : list(cfg, "pause_apps")) {
        const QString app = a.toString().trimmed().toCaseFolded();
        if (!app.isEmpty()) s.watched.insert(app);
    }

    const QString name = cfg.value("virtual_name").toString();
    if (name.trimmed().isEmpty()) fail("'virtual_name' must be a non-empty text");
    s.virtualName = name.toStdString();
    s.vendor = usbId(cfg, "virtual_vendor", 0x1209);
    s.product = usbId(cfg, "virtual_product", 0x0001);
    if (s.vendor < 0 || s.vendor > 0xFFFF || s.product < 0 || s.product >= 0xFFFF)
        fail("'virtual_vendor' / 'virtual_product' out of range");
    s.scanInterval = std::clamp(number(cfg, "scan_interval", 1.0), 0.1, 3600.0);   // no busy loops
    s.grab = truthy(cfg.value("grab_physical"), true);
    s.hide = truthy(cfg.value("hide_physical"), true);

    const QJsonValue keyboardName = cfg.value("keyboard_name");
    s.keyboard.name = (keyboardName.isString() ? keyboardName.toString() : name + " Keyboard").toStdString();
    s.keyboard.vendor = s.vendor;
    s.keyboard.product = s.product + 1;
    s.keyboard.threshold = number(cfg, "analog_threshold", 0.5);
    s.keyboard.tapSeconds = std::clamp(number(cfg, "tap_ms", 30), 0.0, 10000.0) / 1000.0;

    s.keyboardKey = QJsonDocument(QJsonArray{active, s.keyboard.threshold, s.keyboard.tapSeconds,
                                             keyboardName, s.vendor, s.product})
                        .toJson(QJsonDocument::Compact);
    return s;
}

}  // namespace daemonns
