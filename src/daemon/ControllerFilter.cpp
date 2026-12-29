#include "daemon/ControllerFilter.h"

#include <linux/input.h>

namespace daemonns {

bool looksLikeController(const std::function<bool(int, int)> &has, const std::function<bool(int)> &prop)
{
    // Keyboards: any key of the main block. (Gamepads do declare keys like KEY_BACK or KEY_RECORD: those are fine.)
    for (int c = KEY_ESC; c <= KEY_SPACE; ++c)
        if (has(EV_KEY, c)) return false;
    // Mice
    if (has(EV_KEY, BTN_LEFT) || has(EV_REL, REL_X) || has(EV_REL, REL_Y)) return false;
    // Touchpads, touchscreens, tablets, motion sensors
    for (int c = BTN_TOOL_PEN; c <= BTN_TOOL_QUADTAP; ++c)
        if (has(EV_KEY, c)) return false;
    if (prop(INPUT_PROP_POINTER) || prop(INPUT_PROP_DIRECT) || prop(INPUT_PROP_ACCELEROMETER)) return false;

    for (int c = BTN_JOYSTICK; c <= BTN_THUMBR; ++c)
        if (has(EV_KEY, c)) return true;
    for (int c = BTN_DPAD_UP; c <= BTN_DPAD_RIGHT; ++c)
        if (has(EV_KEY, c)) return true;
    for (int c = BTN_TRIGGER_HAPPY1; c <= BTN_TRIGGER_HAPPY40; ++c)
        if (has(EV_KEY, c)) return true;
    for (int c = ABS_X; c <= ABS_HAT3Y; ++c)   // sticks, pedals, wheels, hats
        if (has(EV_ABS, c)) return true;
    return false;
}

}  // namespace daemonns
