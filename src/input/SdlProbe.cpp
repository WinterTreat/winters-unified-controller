#include "input/SdlProbe.h"
#include "input/InputProbe.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <SDL3/SDL.h>

namespace {

bool g_ready = false;
QString g_initError;

void shutdownSdl()
{
    if (g_ready) SDL_Quit();
    g_ready = false;
}

bool ensureInit()
{
    if (g_ready) return true;
    if (!g_initError.isEmpty()) return false;   // it already failed once: do not retry on every refresh

    // The Linux evdev backend is wanted on purpose: it gives /dev/input/eventN paths, which is where the
    // exact name comes from. With HIDAPI enabled, SDL would take PlayStation/Xbox/Switch pads through
    // /dev/hidrawN instead.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    // SDL must not hook SIGINT/SIGTERM: they would stop closing the application.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

    if (!SDL_Init(SDL_INIT_JOYSTICK)) {
        g_initError = QString::fromUtf8(SDL_GetError());
        return false;
    }
    g_ready = true;
    static bool registered = false;
    if (!registered) qAddPostRoutine(shutdownSdl);
    registered = true;
    return true;
}

// Exact name of an evdev node, as python-evdev reports it (InputDevice.name).
QString evdevName(const QString &devPath)
{
    const QString base = QFileInfo(devPath).fileName();   // eventN
    if (!base.startsWith(QLatin1String("event"))) return {};
    QFile f(QStringLiteral("/sys/class/input/%1/device/name").arg(base));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

}  // namespace

void SdlProbe::rescan()
{
    shutdownSdl();
    g_initError.clear();   // also retry if SDL could not start before
}

QList<SdlProbe::Controller> SdlProbe::connected(const QString &excludeName, QString *error)
{
    if (!ensureInit()) {
        if (error) *error = g_initError;
        return {};
    }

    SDL_UpdateJoysticks();   // processes hotplug (udev) so that the list is up to date
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);   // nobody reads SDL's event queue: do not let it grow

    QList<Controller> out;
    QSet<QString> seen;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int i = 0; ids && i < count; ++i) {
        Controller c;
        const char *path = SDL_GetJoystickPathForID(ids[i]);
        c.path = path ? QString::fromUtf8(path) : QString();
        c.name = evdevName(c.path);
        if (c.name.isEmpty()) {   // not an evdev node (or sysfs unavailable): SDL's own name is the best guess
            const char *n = SDL_GetJoystickNameForID(ids[i]);
            c.name = n ? QString::fromUtf8(n).trimmed() : QString();
        }
        if (c.name.isEmpty()) continue;
        if (InputProbe::normalize(c.name) == InputProbe::normalize(excludeName)) continue;
        if (seen.contains(InputProbe::normalize(c.name))) continue;
        seen.insert(InputProbe::normalize(c.name));
        c.vendor = SDL_GetJoystickVendorForID(ids[i]);
        c.product = SDL_GetJoystickProductForID(ids[i]);
        out.push_back(c);
    }
    SDL_free(ids);
    return out;
}
