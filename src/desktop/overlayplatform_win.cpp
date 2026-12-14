#include "desktop/overlayplatform.h"
#include <QQuickWindow>
#include <QScreen>

namespace Lyrics {
namespace {
class WindowsOverlayProbe final : public OverlayPlatformProbe {
  public:
    using OverlayPlatformProbe::OverlayPlatformProbe;
    void start() override {
        // Win32 always provides a top-most transparent tool window; defer so the
        // constructing controller finishes wiring before any rebuild.
        QMetaObject::invokeMethod(
            this, [this] { emit finished(QString()); }, Qt::QueuedConnection);
    }
};
} // namespace

std::unique_ptr<OverlayPlatformProbe> createOverlayPlatformProbe(QObject *parent) {
    return std::make_unique<WindowsOverlayProbe>(parent);
}

void attachOverlaySurface(QQuickWindow *window, QScreen *screen, bool clickThrough, const QPoint &placement) {
    // Frameless, top-most and non-activating; Tool keeps the overlay out of the
    // taskbar. WindowTransparentForInput maps to WS_EX_TRANSPARENT and is the only
    // setting that makes clicks reach the desktop below.
    Qt::WindowFlags flags =
        Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus | Qt::Tool;
    if (clickThrough)
        flags |= Qt::WindowTransparentForInput;
    window->setFlags(flags);
    window->setScreen(screen);
    moveOverlaySurface(window, screen, placement);
}

void commitOverlayGeometry(QQuickWindow *window, QScreen *screen, const QSize &size, const QPoint &placement) {
    if (size.isValid())
        window->resize(size);
    moveOverlaySurface(window, screen, placement);
}

void moveOverlaySurface(QQuickWindow *window, QScreen *screen, const QPoint &placement) {
    window->setPosition(screen ? screen->geometry().topLeft() + placement : placement);
}
} // namespace Lyrics
