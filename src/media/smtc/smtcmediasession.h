#pragma once
#include "media/mediasessionbackend.h"
#include <QThread>

namespace Lyrics {
class SmtcWorker;

// Windows System Media Transport Controls backend. The WinRT session manager and
// every event callback run on a dedicated multi-threaded apartment thread, so the
// GUI thread keeps Qt's single-threaded COM apartment for native dialogs and file
// pickers. Observations are marshalled back as ordinary Qt signals.
class SmtcMediaSession final : public MediaSessionBackend {
    Q_OBJECT
  public:
    explicit SmtcMediaSession(PlayerSelector *selector, QObject *parent = nullptr);
    ~SmtcMediaSession() override;
    void start() override;
    void recalibrate() override;
    void seekTo(const SeekRequest &request) override;
    void sendTransport(const TransportRequest &request) override;

  private:
    PlayerSelector *m_selector;
    SmtcWorker *m_worker = nullptr;
    QThread m_thread;
};
} // namespace Lyrics
