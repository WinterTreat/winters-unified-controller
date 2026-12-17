#pragma once
#include <QList>
#include <QStringList>

// Controles del mando virtual (perfil fijo tipo Xbox 360 de winters-unified-controller.py)
struct CodeLabel { const char *code; const char *label; };

inline const QList<CodeLabel> &profileTargets()
{
    static const QList<CodeLabel> v = {
        {"BTN_SOUTH", "A"},
        {"BTN_EAST", "B"},
        {"BTN_WEST", "X"},
        {"BTN_NORTH", "Y"},
        {"BTN_TL", "LB"},
        {"BTN_TR", "RB"},
        {"ABS_Z", "LT"},
        {"ABS_RZ", "RT"},
        {"BTN_SELECT", "Select"},
        {"BTN_START", "Start"},
        {"BTN_MODE", "Mode"},
        {"BTN_THUMBL", "Left stick click (L3)"},
        {"BTN_THUMBR", "Right stick click (R3)"},
        {"ABS_X", "Left stick: left / right"},
        {"ABS_Y", "Left stick: up / down"},
        {"ABS_RX", "Right stick: left / right"},
        {"ABS_RY", "Right stick: up / down"},
        {"ABS_HAT0X", "D-pad: Left/Right"},
        {"ABS_HAT0Y", "D-pad: Up/Down"},
    };

    return v;
}

// Groups of the mapping screen: a title and the virtual controls under it, in the order they are shown.
struct TargetGroup {
    const char *title;
    QList<const char *> codes;
};

inline const QList<TargetGroup> &profileGroups()
{
    static const QList<TargetGroup> v = {
        {"Face buttons", {"BTN_SOUTH", "BTN_EAST", "BTN_WEST", "BTN_NORTH"}},
        {"Center buttons", {"BTN_MODE", "BTN_START", "BTN_SELECT"}},
        {"D-pad", {"ABS_HAT0Y", "ABS_HAT0X"}},
        {"Bumpers and triggers", {"BTN_TL", "BTN_TR", "ABS_Z", "ABS_RZ"}},
        {"Left Stick", {"ABS_X", "ABS_Y", "BTN_THUMBL"}},
        {"Right Stick", {"ABS_RX", "ABS_RY", "BTN_THUMBR"}},
    };
    return v;
}

// Códigos físicos habituales (ya no se usa en el editor: el control físico se captura pulsándolo)
inline const QStringList &commonSources()
{
    static const QStringList v = {
        "BTN_SOUTH", "BTN_EAST", "BTN_NORTH", "BTN_WEST", "BTN_C", "BTN_Z",
        "BTN_TL", "BTN_TR", "BTN_TL2", "BTN_TR2",
        "BTN_SELECT", "BTN_START", "BTN_MODE", "BTN_THUMBL", "BTN_THUMBR",
        "BTN_DPAD_UP", "BTN_DPAD_DOWN", "BTN_DPAD_LEFT", "BTN_DPAD_RIGHT",
        "ABS_X", "ABS_Y", "ABS_Z", "ABS_RX", "ABS_RY", "ABS_RZ",
        "ABS_BRAKE", "ABS_GAS", "ABS_THROTTLE", "ABS_RUDDER",
        "ABS_HAT0X", "ABS_HAT0Y",
    };
    return v;
}
