#include "desktop/overlayplatform.h"
#include <QQuickWindow>
#include <QScreen>

namespace Lyrics {
namespace {
// Used when the build has no Wayland overlay backend; tests still drive the
// controller through capabilityFinished(), so keep plain window behavior.
class UnavailableOverlayProbe final : public OverlayPlatformProbe {
  public:
    using OverlayPlatformProbe::OverlayPlatformProbe;
    void start() override {
        QMetaObject::invokeMethod(
            this, [this] { emit finished(QStringLiteral("本构建未启用桌面歌词后端")); }, Qt::QueuedConnection);
    }
};
} // namespace

std::unique_ptr<OverlayPlatformProbe> createOverlayPlatformProbe(QObject *parent) {
    return std::make_unique<UnavailableOverlayProbe>(parent);
}

void attachOverlaySurface(QQuickWindow *window, QScreen *screen, bool clickThrough, const QPoint &placement) {
    window->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                     (clickThrough ? Qt::WindowTransparentForInput : Qt::WindowFlags()));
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
