#pragma once
#include <QHash>
#include <QString>

// Fills the mapping of a physical controller from what SDL3 knows about it (its gamepad mapping database and, for
// controllers that are not in it, what the kernel driver declares).
//
// SDL describes each control by joystick index ("button 3", "axis 4", "hat 0"). Those indices are translated back to
// the evdev codes of this particular device, so it does not matter whether its triggers are ABS_Z / ABS_RZ,
// ABS_BRAKE / ABS_GAS or anything else.
namespace AutoMap {

struct Binding {
    QString src;           // evdev code; "NEG / POS" for a d-pad direction pair made of two buttons
    bool invert = false;   // goes into "invert_axes"
};

enum class Status { Ok, NotConnected, NoPermission, NotRecognized, Failed };

struct Result {
    Status status = Status::Failed;
    QHash<QString, Binding> rows;   // virtual control (MapRow::dst) -> physical control
    QString error;                  // technical detail when status is Failed
};

// Where A, B, X and Y go. Printed: by the letter SDL says is on each button. Xbox / Nintendo: by position, for
// controllers whose letters SDL gets wrong (Xbox: A at the bottom; Nintendo: A on the right).
enum class Face { Printed, Xbox, Nintendo };

// `deviceName` is the exact evdev name, as listed by SdlProbe.
Result forDevice(const QString &deviceName, Face face = Face::Printed);

}  // namespace AutoMap
