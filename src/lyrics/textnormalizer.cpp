#include "textnormalizer.h"
#include <QDebug>
#include <QRegularExpression>
#if defined(LYRIC_WITH_OPENCC)
#include <QCoreApplication>
#include <QFileInfo>
#include <opencc/SimpleConverter.hpp>
#endif
#include <map>
#include <memory>

namespace Lyrics {
namespace {
#if defined(LYRIC_WITH_OPENCC)
QString configLocation(const std::string &config) {
#if defined(Q_OS_WIN)
    // Packaged Windows builds ship the OpenCC dictionaries next to the executable;
    // the library default would point at the build machine's install prefix.
    const QString bundled =
        QCoreApplication::applicationDirPath() + QStringLiteral("/opencc/") + QString::fromStdString(config);
    if (QFileInfo::exists(bundled))
        return bundled;
#endif
    return QString::fromStdString(config);
}
QString converted(const QString &value, const std::string &config) {
    try {
        thread_local std::map<std::string, std::unique_ptr<opencc::SimpleConverter>> converters;
        auto &converter = converters[config];
        if (!converter)
            converter = std::make_unique<opencc::SimpleConverter>(configLocation(config).toStdString());
        return QString::fromStdString(converter->Convert(value.toStdString()));
    } catch (const std::exception &error) {
        thread_local QStringList reported;
        const auto name = QString::fromStdString(config);
        if (!reported.contains(name)) {
            qWarning("OpenCC conversion unavailable: %s", error.what());
            reported.append(name);
        }
        return value;
    }
}
#else
// Builds without OpenCC (currently optional on Windows) keep original text.
QString converted(const QString &value, const std::string &) {
    return value;
}
#endif
QString comparisonKey(const QString &value) {
    auto normalized = value.normalized(QString::NormalizationForm_KC).toCaseFolded();
    static const QRegularExpression nonAlphanumeric(QStringLiteral("[^\\p{L}\\p{N}]+"));
    normalized.remove(nonAlphanumeric);
    return normalized;
}
} // namespace
bool TextNormalizer::hasJapaneseKana(const QString &value) {
    static const QRegularExpression kana(QStringLiteral("[\\x{3041}-\\x{3096}\\x{309D}-\\x{309F}\\x{30A1}-\\x{30FA}"
                                                        "\\x{30FD}-\\x{30FF}\\x{31F0}-\\x{31FF}\\x{FF66}-\\x{FF9F}]"));
    return kana.match(value).hasMatch();
}
bool TextNormalizer::japaneseMetadata(const TrackMetadata &metadata) {
    return hasJapaneseKana(metadata.title) || hasJapaneseKana(metadata.artists.join(QLatin1Char(' '))) ||
           (metadata.album && hasJapaneseKana(*metadata.album));
}
QString TextNormalizer::simplified(const QString &value, bool japanese) {
    if (japanese || hasJapaneseKana(value))
        return value;
    return converted(value, "t2s.json");
}
QString TextNormalizer::comparison(const QString &value, bool japanese) {
    return comparisonKey(simplified(value, japanese));
}
QStringList TextNormalizer::comparisonVariants(const QString &value, bool japanese) {
    QStringList variants{comparisonKey(value)};
    if (!japanese && !hasJapaneseKana(value))
        for (const auto &config : {"t2s.json", "tw2sp.json", "hk2sp.json"}) {
            const auto key = comparisonKey(converted(value, config));
            if (!variants.contains(key))
                variants.append(key);
        }
    return variants;
}
QString TextNormalizer::searchQuery(const TrackMetadata &track, const QString &keyword) {
    if (!keyword.trimmed().isEmpty())
        return simplified(keyword.trimmed());
    return simplified((track.title + QLatin1Char(' ') + track.artists.join(QLatin1Char(' '))).trimmed(),
                      japaneseMetadata(track));
}
QString TextNormalizer::titleQuery(const TrackMetadata &track) {
    return simplified(track.title.trimmed(), japaneseMetadata(track));
}
} // namespace Lyrics
