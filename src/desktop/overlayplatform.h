#pragma once
#include <QObject>
#include <QPoint>
#include <QSize>
#include <QString>
#include <memory>
class QQuickWindow;
class QScreen;

namespace Lyrics {
// Platform overlay capability and native surface glue.
// Linux probes the compositor for zwlr_layer_shell_v1; Windows always supports a
// top-most tool window; a build without any backend reports why it is missing.
class OverlayPlatformProbe : public QObject {
    Q_OBJECT
  public:
    using QObject::QObject;
    ~OverlayPlatformProbe() override = default;
    virtual void start() = 0;
  signals:
    // Empty error means the desktop overlay is supported.
    void finished(const QString &error);
};
std::unique_ptr<OverlayPlatformProbe> createOverlayPlatformProbe(QObject *parent = nullptr);

// Applies the window flags and the native surface role for the current platform
// (Layer Shell surface on Wayland, top-most non-activating tool window on Windows)
// and the initial screen-relative placement.
void attachOverlaySurface(QQuickWindow *window, QScreen *screen, bool clickThrough, const QPoint &placement);
// Commits the logical size and screen-relative placement after creation or resize.
// Layer Shell sizes/margins are double-buffered, so callers still render a frame.
void commitOverlayGeometry(QQuickWindow *window, QScreen *screen, const QSize &size, const QPoint &placement);
// Moves an existing surface without changing its size (dragging, screen changes).
void moveOverlaySurface(QQuickWindow *window, QScreen *screen, const QPoint &placement);
} // namespace Lyrics
