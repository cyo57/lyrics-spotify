#include "artworkpalette.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Lyrics {
std::pair<QColor, QColor> ArtworkPalette::extract(const QImage &image) {
    const std::pair<QColor, QColor> neutral{QColor("#17202d"), QColor("#10151e")};
    if (image.isNull())
        return neutral;
    const QImage sample = image.scaled(48, 48, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    struct Bucket {
        double weight = 0;
        double red = 0;
        double green = 0;
        double blue = 0;
    };
    std::array<Bucket, 12> buckets{};
    for (int y = 0; y < sample.height(); ++y) {
        for (int x = 0; x < sample.width(); ++x) {
            const QColor c = sample.pixelColor(x, y);
            if (c.alphaF() < 0.1 || c.hsvSaturationF() < 0.12 || c.valueF() < 0.08)
                continue;
            const double weight = c.alphaF() * c.hsvSaturationF();
            auto &bucket = buckets[qBound(0, int(c.hsvHueF() * 12), 11)];
            bucket.weight += weight;
            bucket.red += c.redF() * weight;
            bucket.green += c.greenF() * weight;
            bucket.blue += c.blueF() * weight;
        }
    }
    const auto best = std::max_element(buckets.begin(), buckets.end(),
                                       [](const auto &a, const auto &b) { return a.weight < b.weight; });
    if (best->weight <= 0)
        return neutral;
    const auto color =
        QColor::fromRgbF(best->red / best->weight, best->green / best->weight, best->blue / best->weight);
    // Preserve a second actual cover hue instead of inventing a shifted dominant hue.
    // Ignore neighboring buckets and tiny accents so compression noise cannot own a region.
    const auto dominantIndex = std::distance(buckets.begin(), best);
    const Bucket *accent = nullptr;
    for (size_t i = 0; i < buckets.size(); ++i) {
        const auto separation = std::abs(static_cast<int>(i) - static_cast<int>(dominantIndex));
        if (std::min(separation, 12 - separation) < 2 || buckets[i].weight < best->weight * 0.12)
            continue;
        if (!accent || buckets[i].weight > accent->weight)
            accent = &buckets[i];
    }
    const auto secondary = accent ? QColor::fromRgbF(accent->red / accent->weight, accent->green / accent->weight,
                                                     accent->blue / accent->weight)
                                  : color;
    return {QColor::fromHsvF(color.hsvHueF(), qBound(0.18f, color.hsvSaturationF() * 0.6f, 0.5f), 0.23),
            QColor::fromHsvF(secondary.hsvHueF(), qBound(0.12f, secondary.hsvSaturationF() * 0.6f, 0.5f), 0.12)};
}
void ArtworkPalette::reset(const QUrl &source) {
    m_source = source;
    ++m_generation;
    const auto neutral = extract({});
    m_primary = neutral.first;
    m_secondary = neutral.second;
}
bool ArtworkPalette::accept(const QUrl &source, quint64 generation, const QImage &image) {
    if (source != m_source || generation != m_generation)
        return false;
    const auto palette = extract(image);
    m_primary = palette.first;
    m_secondary = palette.second;
    return true;
}
} // namespace Lyrics
