#pragma once
#include "domain/types.h"
#include <QMap>
#include <QObject>

namespace Lyrics {
class PlayerSelector : public QObject {
    Q_OBJECT
  public:
    explicit PlayerSelector(QObject *parent = nullptr) : QObject(parent) {}
    void upsert(const PlayerSnapshot &snapshot, bool calibrated = false);
    void remove(const QString &service);
    void selectManual(const QString &service);
    void selectAutomatic();
    std::optional<PlayerSnapshot> selected() const;
    QVector<PlayerSnapshot> players() const;
    quint64 selectionRevision() const {
        return m_selectionRevision;
    }
    QString manualService() const {
        return m_manual;
    }
  signals:
    void selectedChanged(const Lyrics::PlayerSnapshot &snapshot, bool calibrated);
    void playersChanged();

  private:
    void choose(bool calibrated, const QString &updatedService = {});
    QMap<QString, PlayerSnapshot> m_players;
    QString m_current;
    QString m_manual;
    QString m_selectedService;
    QString m_selectedOwner;
    quint64 m_selectedGeneration = 0;
    quint64 m_selectionRevision = 0;
};
} // namespace Lyrics
