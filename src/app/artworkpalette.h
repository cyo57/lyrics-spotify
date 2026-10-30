#pragma once
#include <QColor>
#include <QImage>
#include <QUrl>
#include <utility>

namespace Lyrics {
// Bounded extraction and request fencing are independent of the scene graph.
class ArtworkPalette {
  public:
    static std::pair<QColor, QColor> extract(const QImage &image);
    void reset(const QUrl &source);
    quint64 generation() const {
        return m_generation;
    }
    const QUrl &source() const {
        return m_source;
    }
    bool accept(const QUrl &source, quint64 generation, const QImage &image);
    QColor primary() const {
        return m_primary;
    }
    QColor secondary() const {
        return m_secondary;
    }

  private:
    QUrl m_source;
    quint64 m_generation = 0;
    QColor m_primary = QColor("#17202d");
    QColor m_secondary = QColor("#10151e");
};
} // namespace Lyrics
