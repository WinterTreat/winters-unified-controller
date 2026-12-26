#include "input/AutoMap.h"
#include "core/Profile.h"
#include "input/ControllerMonitor.h"
#include "input/InputProbe.h"
#include "input/SdlProbe.h"

#include <QSet>
#include <QVector>

#include <SDL3/SDL.h>

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

// evdev codes of a device, in the order SDL numbers them: position in the list = SDL's joystick index.
struct Layout {
    QVector<int> buttons;
    QVector<int> axes;
    QVector<int> hats;   // the X code of each hat (ABS_HAT0X...); Y is the next one
};

template <size_t N> bool bit(const unsigned long (&bits)[N], int i)
{
    const int w = 8 * sizeof(unsigned long);
    return (bits[i / w] >> (i % w)) & 1;
}

// Same rules as ConfigJoystick() and GuessIfAxesAreDigitalHat() in SDL's src/joystick/linux/SDL_sysjoystick.c.
bool readLayout(int fd, Layout *out)
{
    constexpr int w = 8 * sizeof(unsigned long);
    unsigned long keys[KEY_MAX / w + 1] = {};
    unsigned long abs[ABS_MAX / w + 1] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0 || ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs) < 0)
        return false;
    for (int i = BTN_JOYSTICK; i < KEY_MAX; ++i)
        if (bit(keys, i)) out->buttons << i;
    for (int i = 0; i < BTN_JOYSTICK; ++i)
        if (bit(keys, i)) out->buttons << i;

    QSet<int> hatAxes;
    for (int i = ABS_HAT0X; i <= ABS_HAT3Y; i += 2) {
        input_absinfo a[2] = {};
        bool has[2];
        for (int k = 0; k < 2; ++k) has[k] = bit(abs, i + k) && ioctl(fd, EVIOCGABS(i + k), &a[k]) >= 0;
        if (!has[0] && !has[1]) continue;
        bool narrow = true, plain = true;
        for (int k = 0; k < 2; ++k) {
            if (!has[k]) continue;
            narrow = narrow && a[k].minimum == -1 && a[k].maximum == 1;
            plain = plain && !a[k].fuzz && !a[k].flat && !a[k].resolution;
        }
        if (!narrow && !plain) continue;   // an analog control that uses the hat codes: SDL counts it as axes
        out->hats << i;
        hatAxes << i << i + 1;
    }
    for (int i = 0; i < ABS_MAX; ++i) {
        input_absinfo a{};
        if (!hatAxes.contains(i) && bit(abs, i) && ioctl(fd, EVIOCGABS(i), &a) >= 0) out->axes << i;
    }
    return true;
}

// Virtual control (dst) of the row the editor shows as `label` ("A", "B"...).
QString rowLabelled(const char *label)
{
    for (const CodeLabel &t : profileTargets())
        if (qstrcmp(t.label, label) == 0) return QString::fromLatin1(t.code);
    return {};
}

// The row for one of SDL's four face buttons. With Face::Printed it is chosen by what is printed on the physical
// button, not by where it is: on a Nintendo pad the bottom one is B. PlayStation symbols take the letter of the same position on an Xbox pad.
QString faceRow(SDL_Gamepad *pad, SDL_GamepadButton button, AutoMap::Face face)
{
    if (face == AutoMap::Face::Nintendo) {
        switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return rowLabelled("B");
        case SDL_GAMEPAD_BUTTON_EAST: return rowLabelled("A");
        case SDL_GAMEPAD_BUTTON_WEST: return rowLabelled("Y");
        default: return rowLabelled("X");
        }
    }
    switch (face == AutoMap::Face::Printed ? SDL_GetGamepadButtonLabel(pad, button) : SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN) {
    case SDL_GAMEPAD_BUTTON_LABEL_A: case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return rowLabelled("A");
    case SDL_GAMEPAD_BUTTON_LABEL_B: case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return rowLabelled("B");
    case SDL_GAMEPAD_BUTTON_LABEL_X: case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return rowLabelled("X");
    case SDL_GAMEPAD_BUTTON_LABEL_Y: case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return rowLabelled("Y");
    default: break;
    }
    switch (button) {   // Xbox positions (asked for, or the label is unknown)
    case SDL_GAMEPAD_BUTTON_SOUTH: return rowLabelled("A");
    case SDL_GAMEPAD_BUTTON_EAST: return rowLabelled("B");
    case SDL_GAMEPAD_BUTTON_WEST: return rowLabelled("X");
    default: return rowLabelled("Y");
    }
}

QHash<QString, AutoMap::Binding> translate(SDL_Gamepad *pad, const Layout &layout, AutoMap::Face face)
{
    QHash<QString, AutoMap::Binding> rows;
    QHash<QString, AutoMap::Binding> dpad[2];   // [0] = left / up side, [1] = right / down side
    QSet<QString> used;

    auto code = [](int type, const QVector<int> &list, int index) {
        return index >= 0 && index < list.size() ? ControllerMonitor::codeName(type, list.at(index)) : QString();
    };
    auto put = [&](const QString &dst, const QString &src, bool invert) {
        if (dst.isEmpty() || src.isEmpty() || used.contains(src) || rows.contains(dst)) return;
        used.insert(src);
        rows.insert(dst, {src, invert});
    };

    int count = 0;
    SDL_GamepadBinding **bindings = SDL_GetGamepadBindings(pad, &count);
    for (int i = 0; bindings && i < count; ++i) {
        const SDL_GamepadBinding &b = *bindings[i];
        const bool fromAxis = b.input_type == SDL_GAMEPAD_BINDTYPE_AXIS;
        const bool fromButton = b.input_type == SDL_GAMEPAD_BINDTYPE_BUTTON;
        // A full axis goes from one end to the other; "inverted" when SDL reads it backwards.
        const bool fullAxis = fromAxis && qAbs(b.input.axis.axis_max - b.input.axis.axis_min) > 40000;
        const bool backwards = fromAxis && b.input.axis.axis_max < b.input.axis.axis_min;

        if (b.output_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
            const bool fullStick = qAbs(b.output.axis.axis_max - b.output.axis.axis_min) > 40000;
            const char *dst = nullptr;
            bool trigger = false;
            switch (b.output.axis.axis) {
            case SDL_GAMEPAD_AXIS_LEFTX: dst = "ABS_X"; break;
            case SDL_GAMEPAD_AXIS_LEFTY: dst = "ABS_Y"; break;
            case SDL_GAMEPAD_AXIS_RIGHTX: dst = "ABS_RX"; break;
            case SDL_GAMEPAD_AXIS_RIGHTY: dst = "ABS_RY"; break;
            case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: dst = "ABS_Z"; trigger = true; break;
            case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: dst = "ABS_RZ"; trigger = true; break;
            default: break;
            }
            if (!dst) continue;
            // Half axes (two triggers sharing one axis, a stick made of halves) cannot be written in the mapping.
            if (fullAxis && (trigger || fullStick))
                put(dst, code(EV_ABS, layout.axes, b.input.axis.axis), backwards);
            else if (fromButton && trigger)
                put(dst, code(EV_KEY, layout.buttons, b.input.button), false);
            continue;
        }
        if (b.output_type != SDL_GAMEPAD_BINDTYPE_BUTTON) continue;

        const SDL_GamepadButton out = b.output.button;
        if (out >= SDL_GAMEPAD_BUTTON_DPAD_UP && out <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            const bool vertical = out == SDL_GAMEPAD_BUTTON_DPAD_UP || out == SDL_GAMEPAD_BUTTON_DPAD_DOWN;
            const int side = out == SDL_GAMEPAD_BUTTON_DPAD_DOWN || out == SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
            const QString dst = vertical ? "ABS_HAT0Y" : "ABS_HAT0X";
            if (fromButton) {
                dpad[side].insert(dst, {code(EV_KEY, layout.buttons, b.input.button), false});
            } else if (fromAxis) {
                dpad[side].insert(dst, {code(EV_ABS, layout.axes, b.input.axis.axis), backwards == bool(side)});
            } else if (b.input_type == SDL_GAMEPAD_BINDTYPE_HAT && b.input.hat.hat < layout.hats.size()) {
                const int mask = b.input.hat.hat_mask;   // 1 up, 2 right, 4 down, 8 left
                const bool y = mask == SDL_HAT_UP || mask == SDL_HAT_DOWN;
                const int positive = mask == SDL_HAT_RIGHT || mask == SDL_HAT_DOWN;
                const int axis = layout.hats.at(b.input.hat.hat) + (y ? 1 : 0);
                dpad[side].insert(dst, {ControllerMonitor::codeName(EV_ABS, axis), positive != side});
            }
            continue;
        }

        QString dst;
        switch (out) {
        case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_EAST:
        case SDL_GAMEPAD_BUTTON_WEST: case SDL_GAMEPAD_BUTTON_NORTH: dst = faceRow(pad, out, face); break;
        case SDL_GAMEPAD_BUTTON_BACK: dst = "BTN_SELECT"; break;
        case SDL_GAMEPAD_BUTTON_GUIDE: dst = "BTN_MODE"; break;
        case SDL_GAMEPAD_BUTTON_START: dst = "BTN_START"; break;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: dst = "BTN_THUMBL"; break;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: dst = "BTN_THUMBR"; break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: dst = "BTN_TL"; break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: dst = "BTN_TR"; break;
        default: continue;   // paddles, touchpad...: the virtual controller has no such control
        }
        if (fromButton) put(dst, code(EV_KEY, layout.buttons, b.input.button), false);
        // The service reads an axis as a button from the middle of its range on, so only a whole one works.
        else if (fullAxis && !backwards) put(dst, code(EV_ABS, layout.axes, b.input.axis.axis), false);
    }
    SDL_free(bindings);

    for (const char *dst : {"ABS_HAT0Y", "ABS_HAT0X"}) {
        const AutoMap::Binding neg = dpad[0].value(dst), pos = dpad[1].value(dst);
        if (neg.src.startsWith("BTN_") && pos.src.startsWith("BTN_"))
            put(dst, neg.src + " / " + pos.src, false);
        else if (neg.src.startsWith("ABS_") && neg.src == pos.src && neg.invert == pos.invert)
            put(dst, neg.src, neg.invert);
    }
    return rows;
}

}  // namespace

AutoMap::Result AutoMap::forDevice(const QString &deviceName, Face face)
{
    Result result;
    QString path;
    for (const SdlProbe::Controller &c : SdlProbe::connected(QString(), &result.error))
        if (InputProbe::normalize(c.name) == InputProbe::normalize(deviceName)) path = c.path;
    if (!result.error.isEmpty()) return result;
    if (path.isEmpty()) { result.status = Status::NotConnected; return result; }

    const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { result.status = Status::NoPermission; return result; }
    Layout layout;
    const bool read = readLayout(fd, &layout);
    ::close(fd);
    if (!read || !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        result.error = read ? QString::fromUtf8(SDL_GetError()) : path;
        return result;
    }

    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    SDL_JoystickID id = 0;
    for (int i = 0; ids && i < count; ++i)
        if (path == QString::fromUtf8(SDL_GetJoystickPathForID(ids[i]))) id = ids[i];
    SDL_free(ids);

    result.status = Status::NotRecognized;
    if (id && SDL_IsGamepad(id)) {
        if (SDL_Gamepad *pad = SDL_OpenGamepad(id)) {
            SDL_Joystick *joy = SDL_GetGamepadJoystick(pad);
            // If SDL numbers the device differently than readLayout(), every index would point somewhere else.
            if (SDL_GetNumJoystickButtons(joy) != layout.buttons.size()
                || SDL_GetNumJoystickAxes(joy) != layout.axes.size()
                || SDL_GetNumJoystickHats(joy) != layout.hats.size()) {
                result.status = Status::Failed;
                result.error = QStringLiteral("unexpected joystick layout");
            } else {
                result.rows = translate(pad, layout, face);
                if (!result.rows.isEmpty()) result.status = Status::Ok;
            }
            SDL_CloseGamepad(pad);
        } else {
            result.status = Status::Failed;
            result.error = QString::fromUtf8(SDL_GetError());
        }
    }
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    return result;
}
