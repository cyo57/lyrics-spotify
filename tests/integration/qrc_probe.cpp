#include "providers/qqmusicprovider.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <algorithm>

// Decode a separately fetched raw QQ numeric response, emitting no lyric content.
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().size() != 4) {
        QTextStream(stderr) << "Usage: qrc_probe response-file song-mid numeric-id\n";
        return 2;
    }
    QFile file(app.arguments()[1]);
    if (!file.open(QIODevice::ReadOnly))
        return 2;
    const auto result = Lyrics::QqMusicProvider::decodeNumericLyrics(file.readAll(), app.arguments()[2]);
    QJsonObject evidence{{QStringLiteral("sourceId"), app.arguments()[2]},
                         {QStringLiteral("numericId"), app.arguments()[3]}};
    if (result.error)
        evidence.insert(QStringLiteral("error"), result.error->message);
    else {
        evidence.insert(QStringLiteral("format"), result.document.rawFormat);
        evidence.insert(QStringLiteral("timedGroups"), result.document.lines.size());
        evidence.insert(QStringLiteral("translatedGroups"),
                        std::count_if(result.document.lines.begin(), result.document.lines.end(),
                                      [](const auto &line) { return !line.translation.isEmpty(); }));
        evidence.insert(QStringLiteral("provenancePreserved"),
                        result.document.sourceId == app.arguments()[2] && result.document.source == Lyrics::Source::QQ);
    }
    QTextStream(stdout) << QJsonDocument(evidence).toJson(QJsonDocument::Compact) << '\n';
    return result.error || result.document.lines.isEmpty() ? 1 : 0;
}
