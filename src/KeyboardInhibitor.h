#pragma once

class QWidget;

// Asks the Wayland compositor to stop handling its own keyboard shortcuts for our window
// (zwp_keyboard_shortcuts_inhibit_v1), so that a combination such as META + W reaches the application
// instead of opening whatever the desktop has bound to it. It lasts from acquire() until release().
//
// On KDE Plasma the global shortcuts are also suspended through D-Bus (org.kde.KGlobalAccel), in every build.
//
// The Wayland part is compiled in only when the Wayland client library, the protocol file and Qt's native Wayland interface are
// available at build time (see CMakeLists.txt); otherwise only the D-Bus request is made. On X11 CaptureField uses
// a keyboard grab instead.
namespace KeyboardInhibitor {
void acquire(QWidget *window);
void release();
// True once the compositor has confirmed that it is no longer handling its own shortcuts for us.
bool isActive();
}
