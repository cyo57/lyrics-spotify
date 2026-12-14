#include "desktop/overlayplatform.h"
#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <wayland-client.h>

namespace Lyrics {
namespace {
class WaylandOverlayProbe final : public OverlayPlatformProbe {
  public:
    using OverlayPlatformProbe::OverlayPlatformProbe;
    ~WaylandOverlayProbe() override {
        delete m_notifier;
        if (m_sync)
            wl_callback_destroy(m_sync);
        if (m_registry)
            wl_registry_destroy(m_registry);
        if (m_display)
            wl_display_disconnect(m_display);
    }
    void start() override {
        if (QGuiApplication::platformName() != QStringLiteral("wayland")) {
            // Defer so the constructing controller finishes wiring before any rebuild.
            QMetaObject::invokeMethod(
                this, [this] { emit finished(QStringLiteral("桌面歌词需要原生 Wayland 会话")); }, Qt::QueuedConnection);
            return;
        }
        // A separate, owned registry probe stays asynchronous and uses no Qt private APIs.
        m_display = wl_display_connect(nullptr);
        if (!m_display) {
            QMetaObject::invokeMethod(
                this, [this] { emit finished(QStringLiteral("无法连接 Wayland")); }, Qt::QueuedConnection);
            return;
        }
        m_registry = wl_display_get_registry(m_display);
        static const wl_registry_listener registryListener{
            [](void *data, wl_registry *, uint32_t, const char *interface, uint32_t) {
                if (QString::fromLatin1(interface) == QStringLiteral("zwlr_layer_shell_v1"))
                    static_cast<WaylandOverlayProbe *>(data)->m_advertised = true;
            },
            [](void *, wl_registry *, uint32_t) {}};
        wl_registry_add_listener(m_registry, &registryListener, this);
        m_sync = wl_display_sync(m_display);
        static const wl_callback_listener callbackListener{[](void *data, wl_callback *callback, uint32_t) {
            auto *self = static_cast<WaylandOverlayProbe *>(data);
            wl_callback_destroy(callback);
            self->m_sync = nullptr;
            emit self->finished(self->m_advertised
                                    ? QString()
                                    : QStringLiteral("当前合成器未提供 Layer Shell，独立窗口仍可使用"));
        }};
        wl_callback_add_listener(m_sync, &callbackListener, this);
        wl_display_flush(m_display);
        m_notifier = new QSocketNotifier(wl_display_get_fd(m_display), QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, [this] {
            if (wl_display_dispatch(m_display) < 0) {
                m_notifier->setEnabled(false);
                emit finished(QStringLiteral("当前合成器未提供 Layer Shell，独立窗口仍可使用"));
            } else
                wl_display_flush(m_display);
        });
    }

  private:
    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_callback *m_sync = nullptr;
    QSocketNotifier *m_notifier = nullptr;
    bool m_advertised = false;
};
} // namespace

std::unique_ptr<OverlayPlatformProbe> createOverlayPlatformProbe(QObject *parent) {
    return std::make_unique<WaylandOverlayProbe>(parent);
}

void attachOverlaySurface(QQuickWindow *window, QScreen *screen, bool clickThrough, const QPoint &placement) {
    window->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                     (clickThrough ? Qt::WindowTransparentForInput : Qt::WindowFlags()));
    window->setScreen(screen);
    // Only this hidden QQuickWindow receives a layer surface role. Main stays xdg_toplevel.
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScreen(screen);
    layer->setScope(QStringLiteral("lyric-linux"));
    // Active fullscreen windows can cover LayerTop; keep desktop lyrics in the overlay layer.
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setActivateOnShow(false);
    layer->setExclusiveZone(0);
    layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                      LayerShellQt::Window::AnchorLeft);
    layer->setMargins(QMargins(placement.x(), placement.y(), 0, 0));
    layer->setDesiredSize(window->size());
    layer->setCloseOnDismissed(false);
}

void commitOverlayGeometry(QQuickWindow *window, QScreen *, const QSize &size, const QPoint &placement) {
    auto *layer = LayerShellQt::Window::get(window);
    layer->setDesiredSize(size);
    layer->setMargins(QMargins(placement.x(), placement.y(), 0, 0));
}

void moveOverlaySurface(QQuickWindow *window, QScreen *, const QPoint &placement) {
    LayerShellQt::Window::get(window)->setMargins(QMargins(placement.x(), placement.y(), 0, 0));
}
} // namespace Lyrics
