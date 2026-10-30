#include "overlaycontroller.h"
#include "app/appfacade.h"
#include <LayerShellQt/Window>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <wayland-client.h>

namespace Lyrics {
OverlayController::OverlayController(QQmlEngine *engine, AppFacade *backend, QObject *parent)
    : QObject(parent), m_engine(engine), m_backend(backend) {
    QSettings settings;
    m_enabled = settings.value(QStringLiteral("overlay/enabled"), false).toBool();
    m_clickThrough = settings.value(QStringLiteral("overlay/clickThrough"), true).toBool();
    // Click-through alone determines input and dragging; old lock preferences must not block recovery.
    settings.remove(QStringLiteral("overlay/locked"));
    m_screen = settings.value(QStringLiteral("overlay/screen")).toString();
    m_x = settings.value(QStringLiteral("overlay/x"), 32).toInt();
    m_y = settings.value(QStringLiteral("overlay/y"), 32).toInt();
    m_dragUpdate.setSingleShot(true);
    // Qt may flush a compressed last mouse event after a zero timer has already run.
    // Collect one short presentation frame of samples without debouncing a continuous drag.
    m_dragUpdate.setInterval(16);
    m_dragUpdate.setTimerType(Qt::PreciseTimer);
    connect(&m_dragUpdate, &QTimer::timeout, this, &OverlayController::flushDrag);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *removed) {
        if (m_window && m_window->screen() == removed) {
            m_screen.clear();
            QTimer::singleShot(0, this, &OverlayController::recreate);
        }
        emit changed();
    });
    connect(qApp, &QGuiApplication::screenAdded, this, [this] { emit changed(); });
    discoverCapability();
}
OverlayController::~OverlayController() {
    endDrag();
    closeWindow();
    delete m_notifier;
    if (m_sync)
        wl_callback_destroy(m_sync);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_display)
        wl_display_disconnect(m_display);
}
void OverlayController::discoverCapability() {
    if (QGuiApplication::platformName() != QStringLiteral("wayland")) {
        m_error = QStringLiteral("桌面歌词需要原生 Wayland 会话");
        return;
    }
    // A separate, owned registry probe stays asynchronous and uses no Qt private APIs.
    m_display = wl_display_connect(nullptr);
    if (!m_display) {
        m_error = QStringLiteral("无法连接 Wayland");
        return;
    }
    m_registry = wl_display_get_registry(m_display);
    static const wl_registry_listener registryListener{
        [](void *data, wl_registry *, uint32_t, const char *interface, uint32_t) {
            auto *self = static_cast<OverlayController *>(data);
            if (QString::fromLatin1(interface) == QStringLiteral("zwlr_layer_shell_v1"))
                self->m_advertised = true;
        },
        [](void *, wl_registry *, uint32_t) {}};
    wl_registry_add_listener(m_registry, &registryListener, this);
    m_sync = wl_display_sync(m_display);
    static const wl_callback_listener callbackListener{[](void *data, wl_callback *callback, uint32_t) {
        auto *self = static_cast<OverlayController *>(data);
        wl_callback_destroy(callback);
        self->m_sync = nullptr;
        self->capabilityFinished(self->m_advertised);
    }};
    wl_callback_add_listener(m_sync, &callbackListener, this);
    wl_display_flush(m_display);
    m_notifier = new QSocketNotifier(wl_display_get_fd(m_display), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, [this] {
        if (wl_display_dispatch(m_display) < 0) {
            m_notifier->setEnabled(false);
            capabilityFinished(false);
        } else
            wl_display_flush(m_display);
    });
}
void OverlayController::capabilityFinished(bool available) {
    m_available = available;
    m_error = available ? QString() : QStringLiteral("当前合成器未提供 Layer Shell，独立窗口仍可使用");
    if (m_enabled && m_available)
        recreate();
    if (!m_available)
        closeWindow();
    emit changed();
}
QStringList OverlayController::screens() const {
    QStringList list;
    for (auto *screen : QGuiApplication::screens())
        list.append(screen->name());
    return list;
}
void OverlayController::saveSettings() {
    QSettings settings;
    settings.setValue(QStringLiteral("overlay/enabled"), m_enabled);
    settings.setValue(QStringLiteral("overlay/clickThrough"), m_clickThrough);
    settings.setValue(QStringLiteral("overlay/screen"), m_screen);
    settings.setValue(QStringLiteral("overlay/x"), m_x);
    settings.setValue(QStringLiteral("overlay/y"), m_y);
}
void OverlayController::closeWindow() {
    endDrag();
    if (m_window) {
        m_window->hide();
        delete m_window;
        m_window = nullptr;
    }
}
void OverlayController::recreate() {
    closeWindow();
    if (!m_enabled || !m_available)
        return;
    QScreen *chosen = QGuiApplication::primaryScreen();
    for (auto *screen : QGuiApplication::screens())
        if (screen->name() == m_screen)
            chosen = screen;
    if (!chosen) {
        m_error = QStringLiteral("没有可用显示器");
        emit changed();
        return;
    }
    m_screen = chosen->name();
    QQmlComponent component(m_engine);
    component.loadFromModule(QStringLiteral("LyricLinux"), QStringLiteral("Overlay"));
    auto *object = component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(m_backend)}});
    auto *window = qobject_cast<QQuickWindow *>(object);
    if (!window) {
        delete object;
        m_error = component.errorString();
        emit changed();
        return;
    }
    m_window = window;
    window->setWidth(qMin(window->width(), chosen->geometry().width()));
    window->setHeight(qMin(window->height(), chosen->geometry().height()));
    window->setTitle(QStringLiteral("Lyric Linux Desktop"));
    window->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                     (m_clickThrough ? Qt::WindowTransparentForInput : Qt::WindowFlags()));
    window->setScreen(chosen);
    m_x = qBound(0, m_x, qMax(0, chosen->geometry().width() - window->width()));
    m_y = qBound(0, m_y, qMax(0, chosen->geometry().height() - window->height()));
    // Only this hidden QQuickWindow receives a layer surface role. Main stays xdg_toplevel.
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScreen(chosen);
    layer->setScope(QStringLiteral("lyric-linux"));
    // Active fullscreen windows can cover LayerTop; keep desktop lyrics in the overlay layer.
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setActivateOnShow(false);
    layer->setExclusiveZone(0);
    layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) |
                      LayerShellQt::Window::AnchorLeft);
    layer->setMargins(QMargins(m_x, m_y, 0, 0));
    layer->setDesiredSize(window->size());
    layer->setCloseOnDismissed(false);
    auto updateGeometry = [this, chosen] {
        if (!m_window)
            return;
        m_window->setWidth(qMin(700, chosen->geometry().width()));
        m_window->setHeight(qMin(m_window->height(), chosen->geometry().height()));
        LayerShellQt::Window::get(m_window)->setDesiredSize(m_window->size());
        setPlacement(m_x, m_y);
    };
    connect(chosen, &QScreen::geometryChanged, window, updateGeometry);
    connect(chosen, &QScreen::logicalDotsPerInchChanged, window, updateGeometry);
    connect(window, &QQuickWindow::widthChanged, window, updateGeometry);
    connect(window, &QQuickWindow::heightChanged, window, updateGeometry);
    window->show();
    saveSettings();
    emit changed();
}
void OverlayController::setEnabled(bool enabled) {
    m_enabled = enabled;
    recreate();
    saveSettings();
    emit changed();
}
void OverlayController::setClickThrough(bool enabled) {
    if (m_clickThrough == enabled)
        return;
    m_clickThrough = enabled;
    // Remap only the overlay to reliably apply the native input region on all compositors.
    recreate();
    saveSettings();
    emit changed();
}
void OverlayController::requestLock() {
    if (!m_window || !m_enabled || !m_available || m_clickThrough)
        return;
    const QPointer<QQuickWindow> requestedWindow = m_window;
    const QString requestedGeneration = m_backend->desktopGeneration();
    // The QML button executes on this root's stack. Remapping deletes that root,
    // so run after its event returns, and reject disabled/replaced/destroyed windows.
    QMetaObject::invokeMethod(
        this,
        [this, requestedWindow, requestedGeneration] {
            if (requestedWindow && requestedWindow == m_window && m_enabled && m_available && !m_clickThrough &&
                requestedGeneration == m_backend->desktopGeneration())
                setClickThrough(true);
        },
        Qt::QueuedConnection);
}
void OverlayController::setPlacement(int x, int y) {
    applyPlacement(x, y, !m_dragging);
}
void OverlayController::applyPlacement(int x, int y, bool persist) {
    const QPoint previous(m_x, m_y);
    m_x = qMax(0, x);
    m_y = qMax(0, y);
    if (m_window) {
        auto *screen = m_window->screen();
        if (screen) {
            m_x = qMin(m_x, qMax(0, screen->geometry().width() - m_window->width()));
            m_y = qMin(m_y, qMax(0, screen->geometry().height() - m_window->height()));
        }
        LayerShellQt::Window::get(m_window)->setMargins(QMargins(m_x, m_y, 0, 0));
        // Layer Shell margins are double-buffered. Commit a frame even if paused lyrics are unchanged.
        m_window->update();
    }
    if (persist)
        saveSettings();
    if (previous != QPoint(m_x, m_y))
        emit changed();
}
void OverlayController::beginDrag(const QPointF &localPosition) {
    if (m_clickThrough || !m_window)
        return;
    m_dragOffset = localPosition;
    m_dragging = true;
}
void OverlayController::updateDrag(const QPointF &localPosition) {
    if (!m_dragging || m_clickThrough || !m_window)
        return;
    // Qt can deliver the first and compressed last mouse events from one native batch
    // separately. They still share the surface origin from before that batch. Defer the
    // margin commit and retain one origin until queued pointer samples have been delivered.
    if (!m_pendingDrag)
        m_dragSampleOrigin = QPoint(m_x, m_y);
    m_pendingDrag = m_dragSampleOrigin +
                    QPoint(qRound(localPosition.x() - m_dragOffset.x()), qRound(localPosition.y() - m_dragOffset.y()));
    if (!m_dragUpdate.isActive())
        m_dragUpdate.start();
}
void OverlayController::flushDrag() {
    if (!m_pendingDrag)
        return;
    const QPoint placement = *m_pendingDrag;
    m_pendingDrag.reset();
    applyPlacement(placement.x(), placement.y(), false);
}
void OverlayController::endDrag() {
    if (!m_dragging)
        return;
    m_dragUpdate.stop();
    flushDrag();
    m_dragging = false;
    saveSettings();
}
void OverlayController::setScreenName(const QString &name) {
    m_screen = name;
    recreate();
    saveSettings();
    emit changed();
}
} // namespace Lyrics
