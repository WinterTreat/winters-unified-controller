#pragma once
#include <QCoreApplication>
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
        {"BTN_THUMBL", QT_TRANSLATE_NOOP("Profile", "Left stick click (L3)")},
        {"BTN_THUMBR", QT_TRANSLATE_NOOP("Profile", "Right stick click (R3)")},
        {"ABS_X", QT_TRANSLATE_NOOP("Profile", "Left stick: left / right")},
        {"ABS_Y", QT_TRANSLATE_NOOP("Profile", "Left stick: up / down")},
        {"ABS_RX", QT_TRANSLATE_NOOP("Profile", "Right stick: left / right")},
        {"ABS_RY", QT_TRANSLATE_NOOP("Profile", "Right stick: up / down")},
        {"ABS_HAT0X", QT_TRANSLATE_NOOP("Profile", "D-pad: Left/Right")},
        {"ABS_HAT0Y", QT_TRANSLATE_NOOP("Profile", "D-pad: Up/Down")},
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
        {QT_TRANSLATE_NOOP("Profile", "Face buttons"), {"BTN_SOUTH", "BTN_EAST", "BTN_WEST", "BTN_NORTH"}},
        {QT_TRANSLATE_NOOP("Profile", "Center buttons"), {"BTN_MODE", "BTN_START", "BTN_SELECT"}},
        {QT_TRANSLATE_NOOP("Profile", "D-pad"), {"ABS_HAT0Y", "ABS_HAT0X"}},
        {QT_TRANSLATE_NOOP("Profile", "Bumpers and triggers"), {"BTN_TL", "BTN_TR", "ABS_Z", "ABS_RZ"}},
        {QT_TRANSLATE_NOOP("Profile", "Left Stick"), {"ABS_X", "ABS_Y", "BTN_THUMBL"}},
        {QT_TRANSLATE_NOOP("Profile", "Right Stick"), {"ABS_RX", "ABS_RY", "BTN_THUMBR"}},
    };
    return v;
}

// Text shown for a control / a group of the virtual controller, in the language of the interface.
inline QString targetLabel(const CodeLabel &t) { return QCoreApplication::translate("Profile", t.label); }
inline QString groupTitle(const TargetGroup &g) { return QCoreApplication::translate("Profile", g.title); }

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
