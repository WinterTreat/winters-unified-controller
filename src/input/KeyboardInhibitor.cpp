#include "input/KeyboardInhibitor.h"

#include <QDBusConnection>
#include <QDBusMessage>

namespace {

// KDE Plasma: besides the Wayland protocol, ask KGlobalAccel itself to suspend the global shortcuts. It does not
// depend on how the app was built or on the compositor honouring the inhibitor. Elsewhere nobody owns the service
// and the call is simply ignored.
bool g_kdeBlocked = false;

void blockKdeShortcuts(bool block)
{
    if (block == g_kdeBlocked) return;
    g_kdeBlocked = block;
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.kglobalaccel"),
                                                      QStringLiteral("/kglobalaccel"),
                                                      QStringLiteral("org.kde.KGlobalAccel"),
                                                      QStringLiteral("blockGlobalShortcuts"));
    msg << block;
    msg.setAutoStartService(false);
    QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);
}

}  // namespace

#ifdef WINTERS_WAYLAND_INHIBIT

#include <QGuiApplication>
#include <QWidget>
#include <QWindow>
#include <QtGui/qguiapplication_platform.h>
#include <QtGui/qpa/qplatformwindow_p.h>   // QNativeInterface::Private::QWaylandWindow (needs Qt6::GuiPrivate)

#include <wayland-client.h>
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"

namespace {

zwp_keyboard_shortcuts_inhibit_manager_v1 *g_manager = nullptr;
zwp_keyboard_shortcuts_inhibitor_v1 *g_inhibitor = nullptr;
bool g_triedBind = false;

// The compositor reports whether the inhibition is active; nothing to do with it, but a listener must exist.
bool g_active = false;
void onActive(void *, zwp_keyboard_shortcuts_inhibitor_v1 *) { g_active = true; }
void onInactive(void *, zwp_keyboard_shortcuts_inhibitor_v1 *) { g_active = false; }
const zwp_keyboard_shortcuts_inhibitor_v1_listener kInhibitorListener = {onActive, onInactive};

struct BindState { zwp_keyboard_shortcuts_inhibit_manager_v1 *manager = nullptr; };

void onGlobal(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    auto *st = static_cast<BindState *>(data);
    if (qstrcmp(interface, zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name) == 0 && !st->manager)
        st->manager = static_cast<zwp_keyboard_shortcuts_inhibit_manager_v1 *>(
            wl_registry_bind(registry, name, &zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1));
    Q_UNUSED(version);
}
void onGlobalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener kRegistryListener = {onGlobal, onGlobalRemove};

// Binds the manager through a private event queue, so Qt's own event handling is not disturbed.
bool bindManager(wl_display *display)
{
    if (g_manager) return true;
    if (g_triedBind) return false;
    g_triedBind = true;

    wl_event_queue *queue = wl_display_create_queue(display);
    if (!queue) return false;
    auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wl_registry *registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);

    BindState st;
    wl_registry_add_listener(registry, &kRegistryListener, &st);
    wl_display_roundtrip_queue(display, queue);   // announces the globals; the manager gets bound in onGlobal

    if (st.manager)   // from now on its (and its inhibitors') events go to Qt's normal queue
        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(st.manager), nullptr);
    wl_registry_destroy(registry);
    wl_event_queue_destroy(queue);

    g_manager = st.manager;
    if (!g_manager) qWarning("The compositor does not support zwp_keyboard_shortcuts_inhibit_v1");
    return g_manager != nullptr;
}

}  // namespace

void KeyboardInhibitor::release()
{
    blockKdeShortcuts(false);
    if (!g_inhibitor) return;
    zwp_keyboard_shortcuts_inhibitor_v1_destroy(g_inhibitor);
    g_inhibitor = nullptr;
    g_active = false;
    if (auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
        if (app->display()) wl_display_flush(app->display());
}

void KeyboardInhibitor::acquire(QWidget *widget)
{
    blockKdeShortcuts(true);
    if (g_inhibitor || !widget) return;
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    QWindow *handle = widget->windowHandle();
    if (!app || !handle) return;   // not running on Wayland
    auto *win = handle->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    wl_display *display = app->display();
    wl_seat *seat = app->lastInputSeat();
    wl_surface *surface = win ? win->surface() : nullptr;
    if (!display || !seat || !surface) return;
    if (!bindManager(display)) return;

    g_inhibitor = zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(g_manager, surface, seat);
    if (!g_inhibitor) return;
    zwp_keyboard_shortcuts_inhibitor_v1_add_listener(g_inhibitor, &kInhibitorListener, nullptr);
    wl_display_flush(display);   // the request must reach the compositor before the first key is pressed
}

bool KeyboardInhibitor::isActive() { return g_active; }

#else   // built without Wayland support: only the KDE request

void KeyboardInhibitor::acquire(QWidget *) { blockKdeShortcuts(true); }
void KeyboardInhibitor::release() { blockKdeShortcuts(false); }
bool KeyboardInhibitor::isActive() { return false; }

#endif
