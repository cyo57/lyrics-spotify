#include "lyricparser.h"
#include <QRegularExpression>
#include <algorithm>
#include <limits>

namespace Lyrics {
namespace {
QVector<LyricLineGroup> parseGroups(QString text, const QString &format, QStringList &diagnostics, bool &malformed) {
    text.remove(QChar::ByteOrderMark);
    QVector<LyricLineGroup> groups;
    static const QRegularExpression offsetRx(QStringLiteral(R"(\[offset:([+-]?\d+)\])"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression timestampRx(QStringLiteral(R"(\[(\d{1,6}):(\d{2})(?:[.:](\d{1,3}))?\])"));
    static const QRegularExpression lineRx(QStringLiteral(R"(^\[(\d+),(\d+)\](.*)$)"));
    static const QRegularExpression wordRx(QStringLiteral(R"(\(\d+,\d+(?:,\d+)?\))"));
    static const QRegularExpression tagsRx(QStringLiteral(R"(^\[[a-z]+:.*\]$)"),
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression timingAttempt(QStringLiteral(R"(\[\d)"));
    qint64 offset = 0;
    const auto offsetMatch = offsetRx.match(text);
    if (offsetMatch.hasMatch())
        offset = offsetMatch.captured(1).toLongLong();
    // Extremely large offsets are malformed input, not a reason to overflow the timeline.
    if (offset < -24 * 60 * 60 * 1000LL || offset > 24 * 60 * 60 * 1000LL) {
        diagnostics.append(QStringLiteral("Ignored invalid offset"));
        offset = 0;
    }
    for (const auto &raw : text.split(u'\n')) {
        const QString line = raw.trimmed();
        if (format.compare(QStringLiteral("yrc"), Qt::CaseInsensitive) == 0 ||
            format.compare(QStringLiteral("qrc"), Qt::CaseInsensitive) == 0) {
            const auto match = lineRx.match(line);
            if (!match.hasMatch()) {
                if (timingAttempt.match(line).hasMatch())
                    malformed = true;
                continue;
            }
            bool startOk = false, lengthOk = false;
            const qint64 start = match.captured(1).toLongLong(&startOk);
            const qint64 length = match.captured(2).toLongLong(&lengthOk);
            if (!startOk || !lengthOk || start > 30 * 24 * 60 * 60 * 1000LL || length > 30 * 24 * 60 * 60 * 1000LL) {
                malformed = true;
                continue;
            }
            QString content = match.captured(3);
            content.remove(wordRx);
            groups.append(
                {std::max<qint64>(0, start - offset), std::max<qint64>(0, start + length - offset), {content}, {}});
            continue;
        }
        auto matches = timestampRx.globalMatch(line);
        QVector<qint64> times;
        QString content = line;
        while (matches.hasNext()) {
            const auto match = matches.next();
            const int seconds = match.captured(2).toInt();
            if (seconds >= 60) {
                malformed = true;
                continue;
            }
            QString fraction = match.captured(3);
            fraction = fraction.leftJustified(3, u'0');
            const qint64 time = match.captured(1).toLongLong() * 60000 + seconds * 1000 + fraction.toInt();
            times.append(std::max<qint64>(0, time - offset));
        }
        content.remove(timestampRx);
        if (timingAttempt.match(content).hasMatch())
            malformed = true;
        if (tagsRx.match(line).hasMatch())
            continue;
        for (qint64 time : times)
            groups.append({time, {}, {content}, {}});
    }
    if (malformed)
        diagnostics.append(QStringLiteral("Malformed timing entries were discarded"));
    std::stable_sort(groups.begin(), groups.end(), [](const auto &a, const auto &b) { return a.startMs < b.startMs; });
    QVector<LyricLineGroup> grouped;
    for (const auto &line : groups) {
        if (!grouped.isEmpty() && grouped.last().startMs == line.startMs) {
            grouped.last().original.append(line.original);
            if (line.endMs)
                grouped.last().endMs = std::max(grouped.last().endMs.value_or(0), *line.endMs);
        } else
            grouped.append(line);
    }
    return grouped;
}
} // namespace

LyricDocument LyricParser::parse(const QString &original, const QString &translation, const QString &format) {
    LyricDocument document;
    document.rawOriginal = original;
    document.rawTranslation = translation;
    document.rawFormat = format;
    document.lines = parseGroups(original, format, document.diagnostics, document.timingMalformed);
    if (document.lines.isEmpty() && !document.timingMalformed)
        document.plainText = original.trimmed();
    QStringList translationDiagnostics;
    static const QRegularExpression wordTimedTranslation(QStringLiteral(R"(^\[\d+,\d+\])"),
                                                         QRegularExpression::MultilineOption);
    const QString translationFormat =
        wordTimedTranslation.match(translation).hasMatch() ? QStringLiteral("qrc") : QStringLiteral("lrc");
    bool malformedTranslation = false;
    const auto translated = parseGroups(translation, translationFormat, translationDiagnostics, malformedTranslation);
    document.diagnostics.append(translationDiagnostics);
    QSet<int> used;
    // Reserve exact timestamps across the entire document before approximate
    // matching, so an earlier line cannot consume a later line's exact translation.
    QHash<qint64, int> exact;
    for (int i = 0; i < translated.size(); ++i)
        exact.insert(translated[i].startMs, i);
    for (auto &line : document.lines) {
        const auto match = exact.constFind(line.startMs);
        if (match != exact.cend()) {
            line.translation = translated[*match].original;
            used.insert(*match);
        }
    }
    for (auto &line : document.lines) {
        if (!line.translation.isEmpty())
            continue;
        int nearest = -1;
        qint64 difference = 101;
        const auto first = std::lower_bound(translated.cbegin(), translated.cend(), line.startMs - 100,
                                            [](const auto &group, qint64 time) { return group.startMs < time; });
        for (auto entry = first; entry != translated.cend() && entry->startMs <= line.startMs + 100; ++entry) {
            const int i = static_cast<int>(std::distance(translated.cbegin(), entry));
            const auto candidateDifference = qAbs(translated[i].startMs - line.startMs);
            if (!used.contains(i) && candidateDifference < difference) {
                nearest = i;
                difference = candidateDifference;
            }
        }
        if (nearest >= 0) {
            line.translation = translated[nearest].original;
            used.insert(nearest);
        }
    }
    return document;
}

int LyricParser::activeLine(const LyricDocument &document, qint64 positionMs, qint64 advanceMs) {
    const qint64 safeAdvance = std::clamp<qint64>(advanceMs, -24 * 60 * 60 * 1000LL, 24 * 60 * 60 * 1000LL);
    const qint64 time =
        positionMs > std::numeric_limits<qint64>::max() - qAbs(safeAdvance) ? positionMs : positionMs + safeAdvance;
    const auto next = std::upper_bound(document.lines.begin(), document.lines.end(), time,
                                       [](qint64 value, const auto &line) { return value < line.startMs; });
    if (next == document.lines.begin())
        return -1;
    const auto active = std::prev(next);
    if (active->endMs && time >= *active->endMs)
        return -1;
    return static_cast<int>(std::distance(document.lines.begin(), active));
}
} // namespace Lyrics
