#pragma once
#include <QList>
#include <QString>

// Detects the game controllers that are currently connected, using SDL3's joystick subsystem.
//
// SDL decides what is a controller (so keyboards, mice, touchpads, motion sensors, etc. are left
// out without name heuristics) and also notices hotplug. The name it reports is NOT used as is:
// SDL may replace it with its own friendly name ("Xbox 360 Controller"), while
// winters-unified-controller.py matches the exact kernel/evdev name. So for each device SDL finds, the
// real name is read from /sys/class/input/eventN/device/name, which is the same string evdev gives.
namespace SdlProbe {

struct Controller {
    QString name;        // exact evdev name: what goes into controllers.json
    QString path;        // /dev/input/eventN
    quint16 vendor = 0;
    quint16 product = 0;
};

// Connected controllers, without duplicate names and without `excludeName` (the virtual controller).
// On failure returns an empty list and, if `error` is not null, a description of the problem.
QList<Controller> connected(const QString &excludeName, QString *error = nullptr);

// Restarts SDL's joystick subsystem, so the next connected() enumerates everything from scratch (the same as
// restarting the application). SDL's own hotplug detection can miss controllers plugged in later.
void rescan();

}  // namespace SdlProbe
