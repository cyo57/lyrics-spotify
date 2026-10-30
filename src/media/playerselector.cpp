#include "playerselector.h"

namespace Lyrics {
void PlayerSelector::upsert(const PlayerSnapshot &snapshot, bool calibrated) {
    m_players[snapshot.serviceName] = snapshot;
    choose(calibrated, snapshot.serviceName);
    emit playersChanged();
}
void PlayerSelector::remove(const QString &service) {
    m_players.remove(service);
    choose(false);
    emit playersChanged();
}
void PlayerSelector::selectManual(const QString &service) {
    m_manual = service;
    choose(false);
    emit playersChanged();
}
void PlayerSelector::selectAutomatic() {
    m_manual.clear();
    choose(false);
    emit playersChanged();
}
std::optional<PlayerSnapshot> PlayerSelector::selected() const {
    const auto it = m_players.constFind(m_current);
    return it == m_players.cend() ? std::optional<PlayerSnapshot>() : *it;
}
QVector<PlayerSnapshot> PlayerSelector::players() const {
    QVector<PlayerSnapshot> list;
    for (const auto &player : m_players)
        list.append(player);
    return list;
}
void PlayerSelector::choose(bool calibrated, const QString &updatedService) {
    const QString old = m_current;
    if (!m_manual.isEmpty())
        m_current = m_manual;
    else {
        const auto active = selected();
        if (!active || active->state != PlaybackState::Playing) {
            QString playing;
            for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
                if (it->state == PlaybackState::Playing) {
                    playing = it.key();
                    break;
                }
            }
            if (!playing.isEmpty())
                m_current = playing;
            else if (!active)
                m_current = m_players.isEmpty() ? QString() : m_players.firstKey();
        }
    }
    if (old != m_current || updatedService == m_current || updatedService.isEmpty()) {
        PlayerSnapshot snapshot;
        if (const auto player = selected())
            snapshot = *player;
        if (m_selectedService != snapshot.serviceName || m_selectedOwner != snapshot.uniqueOwner ||
            m_selectedGeneration != snapshot.connectionGeneration) {
            m_selectedService = snapshot.serviceName;
            m_selectedOwner = snapshot.uniqueOwner;
            m_selectedGeneration = snapshot.connectionGeneration;
            ++m_selectionRevision;
        }
        // Switching players may use a last-reported anchor; immediately request fresh Position too.
        emit selectedChanged(snapshot, calibrated && updatedService == m_current);
    }
}
} // namespace Lyrics
