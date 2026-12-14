#pragma once
#include "media/playerselector.h"
#include <QObject>
#include <memory>

namespace Lyrics {
// Platform media integration: MPRIS over D-Bus on Linux, System Media Transport
// Controls on Windows. A backend owns player discovery and feeds every observed
// snapshot into the selector, so player selection stays platform independent.
// Seek/transport requests keep the generation fencing of the observation they
// were derived from; completion is always reported through the signals below.
class MediaSessionBackend : public QObject {
    Q_OBJECT
  public:
    using QObject::QObject;
    ~MediaSessionBackend() override = default;
    virtual void start() = 0;
    virtual void recalibrate() = 0;
    virtual void seekTo(const SeekRequest &request) = 0;
    virtual void sendTransport(const TransportRequest &request) = 0;
  signals:
    void seekFinished(const Lyrics::SeekRequest &request, bool success, const QString &message);
    void transportFinished(const Lyrics::TransportRequest &request, bool success, const QString &message);
};

// Returns the native backend for the current platform. Never null.
std::unique_ptr<MediaSessionBackend> createMediaSessionBackend(PlayerSelector *selector, QObject *parent = nullptr);
} // namespace Lyrics
