#include "matcher.h"
#include "textnormalizer.h"
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace Lyrics {
namespace {
const QRegularExpression &trailingLive() {
    static const QRegularExpression expression(
        QStringLiteral(
            R"((?:\s*[-–—]\s*(?:Live(?:\s+Version)?|现场(?:版)?|現場(?:版)?|演唱[会會]版)|\s+(?:Live\s+Version|现场版|現場版|演唱[会會]版))\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    return expression;
}
double similarity(const QString &left, const QString &right) {
    if (!left.isEmpty() && left == right)
        return 1;
    // Bound Unicode edit-distance work independently of provider string length.
    const auto fullA = left.toUcs4();
    const auto fullB = right.toUcs4();
    const auto a = fullA.mid(0, 256);
    const auto b = fullB.mid(0, 256);
    if (a.isEmpty() || b.isEmpty())
        return 0;
    QVector<int> previous(b.size() + 1), current(b.size() + 1);
    for (qsizetype j = 0; j <= b.size(); ++j)
        previous[j] = int(j);
    for (qsizetype i = 1; i <= a.size(); ++i) {
        current[0] = int(i);
        for (qsizetype j = 1; j <= b.size(); ++j)
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, previous[j - 1] + (a[i - 1] != b[j - 1])});
        previous.swap(current);
    }
    double score = 1.0 - double(previous.last()) / double(std::max(a.size(), b.size()));
    if (std::min(a.size(), b.size()) >= 3 && (left.contains(right) || right.contains(left)))
        score = std::max(score, 0.90);
    if (fullA.size() > 256 || fullB.size() > 256)
        score = std::min(score, 0.99); // Truncated fuzzy work cannot assert full equality.
    return score;
}
double metadataSimilarity(const QString &left, const QString &right, bool japanese) {
    double score = 0;
    for (const auto &a : TextNormalizer::comparisonVariants(left, japanese))
        for (const auto &b : TextNormalizer::comparisonVariants(right, japanese))
            score = std::max(score, similarity(a, b));
    return score;
}
bool metadataEquivalent(const QString &left, const QString &right, bool japanese) {
    const auto actual = TextNormalizer::comparisonVariants(right, japanese);
    for (const auto &expected : TextNormalizer::comparisonVariants(left, japanese))
        if (!expected.isEmpty() && actual.contains(expected))
            return true;
    return false;
}
QStringList artistCredits(const QStringList &artists, bool japanese) {
    Q_UNUSED(japanese)
    static const QRegularExpression separators(QStringLiteral(R"(\s+(?:feat\.?|ft\.?|featuring|&|/)\s+|[,，、;；／])"),
                                               QRegularExpression::CaseInsensitiveOption);
    QStringList credits;
    for (const auto &artist : artists)
        for (const auto &part : artist.split(separators, Qt::SkipEmptyParts)) {
            const auto credit = part.trimmed();
            if (!credit.isEmpty() && !credits.contains(credit))
                credits.append(credit);
        }
    return credits;
}
QSet<QString> labelTags(const QString &title, bool japanese) {
    const auto value = TextNormalizer::simplified(title, japanese).toCaseFolded();
    QSet<QString> tags;
    // Recording evidence is separate from structural base-title comparison.
    const std::pair<QString, QString> labels[] = {
        {QStringLiteral("live"), QStringLiteral(R"(\blive\b|现场|演唱会)")},
        {QStringLiteral("remix"), QStringLiteral(R"(\bremix(?:ed)?\b|混音)")},
        {QStringLiteral("acoustic"), QStringLiteral(R"(\bacoustic\b|不插电)")},
        {QStringLiteral("remaster"), QStringLiteral(R"(\bremaster(?:ed)?\b|重制)")},
        {QStringLiteral("instrumental"), QStringLiteral(R"(\binstrumental\b|伴奏|纯音乐)")},
        {QStringLiteral("karaoke"), QStringLiteral(R"(\bkaraoke\b|卡拉)")},
        {QStringLiteral("demo"), QStringLiteral(R"(\bdemo\b|小样)")},
        {QStringLiteral("cover"), QStringLiteral(R"(\bcover\b|翻唱)")},
        {QStringLiteral("radio-edit"), QStringLiteral(R"(\bradio\s+edit\b|电台版)")},
        {QStringLiteral("sped-up"), QStringLiteral(R"(\bsped\s+up\b)")},
        {QStringLiteral("slowed"), QStringLiteral(R"(\bslowed\b)")},
        {QStringLiteral("clean"), QStringLiteral(R"(\bclean\b)")},
        {QStringLiteral("explicit"), QStringLiteral(R"(\bexplicit\b)")}};
    for (const auto &[tag, pattern] : labels)
        if (QRegularExpression(pattern).match(value).hasMatch())
            tags.insert(tag);
    return tags;
}
QSet<QString> versionTags(const QString &title, bool japanese) {
    const auto value = title.normalized(QString::NormalizationForm_KC);
    static const QRegularExpression labels(
        QStringLiteral(R"(\([^()]{0,128}\)|\[[^\[\]]{0,128}\]|【[^【】]{0,128}】|\s+[-–—]\s+.{1,128}$)"));
    auto matches = labels.globalMatch(value);
    QSet<QString> tags;
    int handled = 0;
    while (matches.hasNext() && handled++ < 8)
        tags.unite(labelTags(matches.next().captured(), japanese));
    if (trailingLive().match(TextNormalizer::simplified(value, japanese)).hasMatch())
        tags.insert(QStringLiteral("live"));
    return tags;
}
QSet<QString> albumVersionTags(const std::optional<QString> &album, bool japanese) {
    if (!album)
        return {};
    const auto value = TextNormalizer::simplified(*album, japanese).normalized(QString::NormalizationForm_KC);
    auto tags = versionTags(value, japanese);
    // Explicit concert/recording labels in albums are evidence; a generic word in
    // an album name such as "Live Through This" is not a recording label.
    static const QRegularExpression live(
        QStringLiteral(R"(^\s*live(?:\s+(?:at|in|from)\b|\s*$)|现场版|现场录音|演唱会)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression remix(QStringLiteral(R"(\bremix(?:es|ed)?\b|混音)"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (live.match(value).hasMatch())
        tags.insert(QStringLiteral("live"));
    if (remix.match(value).hasMatch())
        tags.insert(QStringLiteral("remix"));
    return tags;
}
QString baseTitle(const QString &title, bool japanese) {
    auto value = title.normalized(QString::NormalizationForm_KC);
    static const QRegularExpression groups(QStringLiteral(R"(\([^()]{0,128}\)|\[[^\[\]]{0,128}\]|【[^【】]{0,128}】)"));
    static const QRegularExpression featured(QStringLiteral(R"(^\s*(?:feat\.?|ft\.?|featuring)\s)"),
                                             QRegularExpression::CaseInsensitiveOption);
    auto matches = groups.globalMatch(value);
    QString base;
    qsizetype start = 0;
    int handled = 0;
    const auto qualifier = [japanese](const QString &text) {
        const auto simple = TextNormalizer::simplified(text, japanese);
        static const QRegularExpression context(
            QStringLiteral(
                R"(^\s*(?:from\s+|(?:original\s+)?(?:motion\s+picture|film|movie|tv|video\s+game)\s+(?:soundtrack|theme)|soundtrack\b)|(?:电影|电视剧|动画|游戏|影视).*(?:主题曲|插曲|片头曲|片尾曲|原声|推广曲))"),
            QRegularExpression::CaseInsensitiveOption);
        return context.match(simple).hasMatch();
    };
    while (matches.hasNext() && handled++ < 8) {
        const auto match = matches.next();
        base += value.mid(start, match.capturedStart() - start);
        const auto inside = match.captured().mid(1, match.capturedLength() - 2);
        if (labelTags(inside, japanese).isEmpty() && !featured.match(inside).hasMatch() && !qualifier(inside))
            base += match.captured();
        start = match.capturedEnd();
    }
    base += value.mid(start);
    // Source titles also use a suffix outside parentheses, e.g. "Title - Live".
    static const QRegularExpression suffix(QStringLiteral(R"(\s+[-–—]\s+(.+)$)"));
    const auto tail = suffix.match(base);
    if (tail.hasMatch() && (!labelTags(tail.captured(1), japanese).isEmpty() || qualifier(tail.captured(1))))
        base.truncate(tail.capturedStart());
    static const QRegularExpression featuredSuffix(QStringLiteral(R"(\s+(?:feat\.?|ft\.?|featuring)\s+.+$)"),
                                                   QRegularExpression::CaseInsensitiveOption);
    const auto credit = featuredSuffix.match(base);
    if (credit.hasMatch())
        base.truncate(credit.capturedStart());
    const auto liveTail = trailingLive().match(base);
    if (liveTail.hasMatch())
        base.truncate(liveTail.capturedStart());
    return base.trimmed();
}
} // namespace
QVector<LyricCandidate> Matcher::rank(const TrackMetadata &track, QVector<LyricCandidate> candidates) {
    for (auto &candidate : candidates) {
        const bool japanese =
            TextNormalizer::japaneseMetadata(track) || TextNormalizer::japaneseMetadata(candidate.metadata);
        const double title = metadataSimilarity(baseTitle(track.title, japanese),
                                                baseTitle(candidate.metadata.title, japanese), japanese);
        const auto artists = artistCredits(track.artists, japanese);
        const auto candidateArtists = artistCredits(candidate.metadata.artists, japanese);
        const bool knownArtists = !artists.isEmpty() && !candidateArtists.isEmpty();
        const auto covered = [japanese](const QStringList &left, const QStringList &right) {
            return std::all_of(left.cbegin(), left.cend(), [&](const auto &credit) {
                return std::any_of(right.cbegin(), right.cend(),
                                   [&](const auto &other) { return metadataEquivalent(credit, other, japanese); });
            });
        };
        const bool exactArtists = knownArtists && artists.size() == candidateArtists.size() &&
                                  covered(artists, candidateArtists) && covered(candidateArtists, artists);
        const double lead = knownArtists ? metadataSimilarity(artists.first(), candidateArtists.first(), japanese) : 0;
        const bool subset = knownArtists && metadataEquivalent(artists.first(), candidateArtists.first(), japanese) &&
                            (covered(artists, candidateArtists) || covered(candidateArtists, artists));
        double featured = 0;
        if (artists.size() == 1 && candidateArtists.size() == 1)
            featured = 1;
        else if (artists.size() > 1 && candidateArtists.size() > 1) {
            for (qsizetype i = 1; i < artists.size(); ++i) {
                double best = 0;
                for (qsizetype j = 1; j < candidateArtists.size(); ++j)
                    best = std::max(best, metadataSimilarity(artists[i], candidateArtists[j], japanese));
                featured += best;
            }
            featured /= double(artists.size() - 1);
        }
        const double artist = exactArtists ? 1 : subset ? 0.90 : knownArtists ? (lead * 15 + featured * 10) / 25 : 0;
        const bool wrongArtist =
            knownArtists && !exactArtists && !subset &&
            (lead < 0.80 || (artists.size() > 1 && candidateArtists.size() > 1 && featured < 0.80));
        const auto expectedVersions = versionTags(track.title, japanese) | albumVersionTags(track.album, japanese);
        const auto actualVersions =
            versionTags(candidate.metadata.title, japanese) | albumVersionTags(candidate.metadata.album, japanese);
        const bool wrongVersion =
            !expectedVersions.isEmpty() && !actualVersions.isEmpty() && expectedVersions != actualVersions;
        const double version = !expectedVersions.isEmpty() && expectedVersions == actualVersions ? 1 : 0;
        double duration = 0;
        const bool knownDuration = track.durationMs && candidate.metadata.durationMs && *track.durationMs > 0 &&
                                   *candidate.metadata.durationMs > 0;
        if (knownDuration)
            duration = double(std::min(*track.durationMs, *candidate.metadata.durationMs)) /
                       double(std::max(*track.durationMs, *candidate.metadata.durationMs));
        const bool wrongDuration = knownDuration && qAbs(*track.durationMs - *candidate.metadata.durationMs) > 10000;
        const double album = track.album && candidate.metadata.album
                                 ? metadataSimilarity(*track.album, *candidate.metadata.album, japanese)
                                 : 0;
        candidate.score =
            std::clamp(title * 0.64 + artist * 0.16 + album * 0.05 + duration * 0.10 + version * 0.05, 0.0, 1.0);
        candidate.highConfidence = candidate.score >= PreferredScore && !wrongArtist && !wrongVersion;
        candidate.reasons.clear();
        candidate.reasons.append(QStringLiteral("title=%1").arg(title, 0, 'f', 3));
        candidate.reasons.append(QStringLiteral("artists=%1").arg(artist, 0, 'f', 3));
        if (exactArtists)
            candidate.reasons.append(QStringLiteral("artists-exact"));
        candidate.reasons.append(QStringLiteral("album=%1").arg(album, 0, 'f', 3));
        candidate.reasons.append(QStringLiteral("duration=%1").arg(duration, 0, 'f', 3));
        if (subset && !exactArtists)
            candidate.reasons.append(QStringLiteral("artists-subset"));
        if (wrongArtist)
            candidate.reasons.append(QStringLiteral("different-artists"));
        if (wrongVersion)
            candidate.reasons.append(QStringLiteral("different-version"));
        else if (version)
            candidate.reasons.append(QStringLiteral("version"));
        if (wrongDuration)
            candidate.reasons.append(QStringLiteral("different-duration"));
        if (actualVersions.contains(QStringLiteral("live")))
            candidate.reasons.append(QStringLiteral("live-version"));
        if (!versionTags(track.title, japanese).contains(QStringLiteral("live")) &&
            !actualVersions.contains(QStringLiteral("live")))
            candidate.reasons.append(QStringLiteral("prefer-non-live"));
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        const bool aNonLive = a.reasons.contains(QStringLiteral("prefer-non-live"));
        const bool bNonLive = b.reasons.contains(QStringLiteral("prefer-non-live"));
        if (aNonLive != bNonLive)
            return aNonLive;
        if (a.highConfidence != b.highConfidence)
            return a.highConfidence;
        if (a.score != b.score)
            return a.score > b.score;
        if (a.source != b.source)
            return a.source < b.source;
        return a.id < b.id;
    });
    return candidates;
}

bool Matcher::canAutoSelect(const QVector<LyricCandidate> &ranked) {
    return !ranked.isEmpty();
}
bool Matcher::samePreferenceTier(const LyricCandidate &left, const LyricCandidate &right) {
    return left.highConfidence == right.highConfidence && left.reasons.contains(QStringLiteral("prefer-non-live")) ==
                                                              right.reasons.contains(QStringLiteral("prefer-non-live"));
}
} // namespace Lyrics
