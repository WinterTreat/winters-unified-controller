// controllers.json, parsed and validated as a whole. The file is untrusted input: this runs as root.
#pragma once
#include "daemon/Io.h"

#include <QByteArray>
#include <QJsonValue>
#include <QString>

#include <stdexcept>

namespace daemonns {

struct ConfigError : std::runtime_error { using std::runtime_error::runtime_error; };

constexpr qint64 kMaxConfigBytes = 1024 * 1024;

const std::vector<int> &profileButtons();
const std::map<int, AbsRange> &profileAxes();

Code resolveCode(const std::string &name);   // "BTN_SOUTH" -> (EV_KEY, code); throws ConfigError
int parseKey(const std::string &name);       // "META", "C", "KEY_F5" -> key code; throws ConfigError

struct Control {
    bool abs = false;
    int code = 0, direction = 0;
    bool operator<(const Control &o) const
    {
        return std::tie(abs, code, direction) < std::tie(o.abs, o.code, o.direction);
    }
};

struct Shortcut {
    std::set<Control> controls;
    std::vector<int> keys;
    bool hold = false;
    std::string label;
};

struct DeviceSpec {
    std::string name;
    std::map<Code, Code> table;       // physical -> virtual
    std::map<Code, std::string> names;
    std::set<Code> invert;
};

struct KeyboardConfig {
    std::string name;                 // of the virtual keyboard
    int vendor = 0x1209, product = 0x0002;
    double threshold = 0.5, tapSeconds = 0.03;
};

struct Settings {
    std::string virtualName;
    int vendor = 0x1209, product = 0x0001;
    double scanInterval = 1.0;
    bool grab = true, hide = true;
    KeyboardConfig keyboard;
    std::map<QString, DeviceSpec> specs;      // casefolded name -> enabled controllers
    std::map<QString, QByteArray> devices;    // as written, to detect changes
    std::vector<Shortcut> shortcuts;
    std::set<QString> watched;                // pause_apps, casefolded
    QByteArray keyboardKey;                   // changes when the virtual keyboard must be made again

    static Settings parse(const QByteArray &data);   // throws ConfigError
};

}  // namespace daemonns
