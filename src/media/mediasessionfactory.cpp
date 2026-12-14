#include "media/mediasessionbackend.h"
#if defined(Q_OS_WIN)
#include "media/smtc/smtcmediasession.h"
#else
#include "media/mpris/mprisclient.h"
#endif

namespace Lyrics {
std::unique_ptr<MediaSessionBackend> createMediaSessionBackend(PlayerSelector *selector, QObject *parent) {
#if defined(Q_OS_WIN)
    return std::make_unique<SmtcMediaSession>(selector, parent);
#else
    return std::make_unique<MprisClient>(selector, QDBusConnection::sessionBus(), parent);
#endif
}
} // namespace Lyrics
