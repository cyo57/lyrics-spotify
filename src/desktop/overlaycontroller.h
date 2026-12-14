#pragma once
#include "desktop/overlayplatform.h"
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>
#include <memory>
#include <optional>

class QQmlEngine;

namespace Lyrics {
class AppFacade;
class OverlayController : public QObject {
    Q_OBJECT
  public:
    OverlayController(QQmlEngine *engine, AppFacade *backend, QObject *parent = nullptr);
    ~OverlayController() override;
    bool available() const {
        return m_available;
    }
    bool enabled() const {
        return m_enabled;
    }
    bool clickThrough() const {
        return m_clickThrough;
    }
    int xMargin() const {
        return m_x;
    }
    int yMargin() const {
        return m_y;
    }
    QString screenName() const {
        return m_screen;
    }
    QStringList screens() const;
    QString error() const {
        return m_error;
    }
    void setEnabled(bool enabled);
    void setClickThrough(bool enabled);
    void requestLock();
    void setPlacement(int x, int y);
    void beginDrag(const QPointF &localPosition);
    void updateDrag(const QPointF &localPosition);
    void endDrag();
    void setScreenName(const QString &name);
    QQuickWindow *window() const {
        return m_window;
    }
    void capabilityFinished(bool available);
  signals:
    void changed();

  private:
    void recreate();
    void closeWindow();
    void saveSettings();
    void applyPlacement(int x, int y, bool persist);
    void flushDrag();
    QQmlEngine *m_engine;
    AppFacade *m_backend;
    QPointer<QQuickWindow> m_window;
    bool m_available = false;
    bool m_enabled = false;
    bool m_clickThrough = true;
    bool m_dragging = false;
    QPointF m_dragOffset;
    QPoint m_dragSampleOrigin;
    std::optional<QPoint> m_pendingDrag;
    QTimer m_dragUpdate;
    int m_x = 32;
    int m_y = 32;
    QString m_screen;
    QString m_error;
    bool m_capabilityDecided = false;
    std::unique_ptr<OverlayPlatformProbe> m_probe;
};
} // namespace Lyrics
