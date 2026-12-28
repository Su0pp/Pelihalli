#include "layer.h"

#include <QGuiApplication>
#include <QMargins>

#ifdef HAVE_LAYER_SHELL
#include <LayerShellQt/Window>
#include <cstring>
#include <wayland-client.h>
#endif

using namespace Qt::StringLiterals;

#ifdef HAVE_LAYER_SHELL
// Asks the compositor. Without the protocol the window would open as an ordinary one.
static bool offered()
{
    auto *wayland = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    wl_display *display = wayland ? wayland->display() : nullptr;
    if (!display)
        return false;
    // On a queue of its own, so nothing of Qt's is taken along
    wl_event_queue *queue = wl_display_create_queue(display);
    auto *wrapped = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapped), queue);
    wl_registry *registry = wl_display_get_registry(wrapped);
    wl_proxy_wrapper_destroy(wrapped);
    bool found = false;
    static const wl_registry_listener listener{
        [](void *data, wl_registry *, uint32_t, const char *name, uint32_t) { if (!std::strcmp(name, "zwlr_layer_shell_v1")) *static_cast<bool *>(data) = true; },
        [](void *, wl_registry *, uint32_t) {}
    };
    wl_registry_add_listener(registry, &listener, &found);
    wl_display_roundtrip_queue(display, queue);
    wl_registry_destroy(registry);
    wl_event_queue_destroy(queue);
    return found;
}
#endif

bool Layer::works()
{
#ifdef HAVE_LAYER_SHELL
    static const bool found = offered();
    return found;
#else
    return false;
#endif
}

#ifdef HAVE_LAYER_SHELL
static LayerShellQt::Window *onTop(QQuickWindow *window, const QString &name)
{
    using LayerShellQt::Window;
    Window *w = Window::get(window);
    w->setLayer(Window::LayerOverlay);
    w->setScope(name);
    w->setExclusiveZone(-1); // bars don't push it away
#ifdef LAYER_SHELL_ACTIVE_SCREEN
    w->setWantsToBeOnActiveScreen(true);
#else
    w->setScreenConfiguration(Window::ScreenFromCompositor);
#endif
    return w;
}
#endif

bool Layer::cover(QQuickWindow *window)
{
#ifdef HAVE_LAYER_SHELL
    if (!window || !works())
        return false;
    using LayerShellQt::Window;
    Window *w = onTop(window, u"pelihalli-overlay"_s);
    w->setAnchors(Window::Anchors(Window::AnchorLeft) | Window::AnchorRight | Window::AnchorTop | Window::AnchorBottom);
    w->setKeyboardInteractivity(Window::KeyboardInteractivityExclusive);
    return true;
#else
    Q_UNUSED(window)
    return false;
#endif
}

bool Layer::put(QQuickWindow *window, const QString &place, int margin)
{
#ifdef HAVE_LAYER_SHELL
    if (!window || !works())
        return false;
    using LayerShellQt::Window;
    Window *w = onTop(window, u"pelihalli-achievement"_s);
    w->setKeyboardInteractivity(Window::KeyboardInteractivityNone);
    // Without an edge above or below it's in the middle
    Window::Anchors edges = Window::AnchorLeft;
    if (place == "top"_L1)
        edges |= Window::AnchorTop;
    else if (place == "bottom"_L1)
        edges |= Window::AnchorBottom;
    w->setAnchors(edges);
    w->setMargins(QMargins(0, place == "top"_L1 ? margin : 0, 0, place == "bottom"_L1 ? margin : 0));
    return true;
#else
    Q_UNUSED(window) Q_UNUSED(place) Q_UNUSED(margin)
    return false;
#endif
}
