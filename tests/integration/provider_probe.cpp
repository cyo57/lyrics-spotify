#include "lyrics/matcher.h"
#include "providers/neteaseprovider.h"
#include "providers/qqmusicprovider.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <algorithm>
#include <memory>

using namespace Lyrics;

namespace {
class ProofTransport final : public ProviderTransport {
  public:
    NetworkProviderTransport network;
    QJsonArray requests;
    quint64 send(const ProviderRequest &request, Callback callback) override {
        return network.send(
            request, [this, url = request.network.url(), callback = std::move(callback)](ProviderResponse response) {
                QJsonObject evidence{{QStringLiteral("scheme"), url.scheme()},
                                     {QStringLiteral("host"), url.host()},
                                     {QStringLiteral("path"), url.path()}};
                if (response.httpStatus)
                    evidence.insert(QStringLiteral("httpStatus"), *response.httpStatus);
                const auto status = QJsonDocument::fromJson(response.body).object().value(QStringLiteral("code"));
                if (status.isDouble())
                    evidence.insert(QStringLiteral("providerCode"), status);
                if (response.error)
                    evidence.insert(QStringLiteral("errorCategory"), int(response.error->category));
                requests.append(evidence);
                callback(std::move(response));
            });
    }
    void cancel(quint64 token) override {
        network.cancel(token);
    }
};
} // namespace

// Opt-in live read-only verification. Writes IDs/status/counts; never lyric text.
int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    const auto arguments = application.arguments();
    if (arguments.size() != 4 || (arguments[1] != QStringLiteral("qq") && arguments[1] != QStringLiteral("netease"))) {
        QTextStream(stderr) << "Usage: provider_probe qq|netease title artist\n";
        return 2;
    }
    TrackMetadata track;
    track.title = arguments[2];
    track.artists = {arguments[3]};
    ProofTransport transport;
    std::unique_ptr<LyricsProvider> provider;
    if (arguments[1] == QStringLiteral("qq"))
        provider = std::make_unique<QqMusicProvider>(nullptr, &transport);
    else
        provider = std::make_unique<NeteaseProvider>(nullptr, &transport);
    const RequestContext context{QStringLiteral("live-proof"), 1, 1, 1, 1};
    LyricCandidate selected;
    QJsonObject evidence{{QStringLiteral("source"), arguments[1]},
                         {QStringLiteral("title"), track.title},
                         {QStringLiteral("artist"), track.artists[0]}};
    const auto writeEvidence = [&] {
        evidence.insert(QStringLiteral("requests"), transport.requests);
        QTextStream(stdout) << QJsonDocument(evidence).toJson(QJsonDocument::Compact) << '\n';
    };
    QObject::connect(provider.get(), &LyricsProvider::searchFinished, &application,
                     [&](const RequestContext &actual, const SearchResult &result) {
                         evidence.insert(QStringLiteral("searchContextPreserved"), actual == context);
                         evidence.insert(QStringLiteral("candidates"), result.candidates.size());
                         if (result.error) {
                             evidence.insert(QStringLiteral("searchError"), result.error->message);
                             writeEvidence();
                             application.exit(1);
                             return;
                         }
                         const auto ranked = Matcher::rank(track, result.candidates);
                         if (ranked.isEmpty()) {
                             evidence.insert(QStringLiteral("searchError"), QStringLiteral("No search candidates"));
                             writeEvidence();
                             application.exit(1);
                             return;
                         }
                         selected = ranked.first();
                         evidence.insert(QStringLiteral("automaticEligible"), selected.highConfidence);
                         evidence.insert(QStringLiteral("automaticDefaultSelected"), true);
                         evidence.insert(QStringLiteral("matchScore"), selected.score);
                         evidence.insert(QStringLiteral("selectedTitle"), selected.metadata.title);
                         evidence.insert(QStringLiteral("selectedArtists"),
                                         QJsonArray::fromStringList(selected.metadata.artists));
                         evidence.insert(QStringLiteral("matchReasons"), QJsonArray::fromStringList(selected.reasons));
                         evidence.insert(QStringLiteral("sourceId"), selected.id);
                         evidence.insert(QStringLiteral("secondaryId"), selected.secondaryId);
                         if (selected.metadata.durationMs)
                             evidence.insert(QStringLiteral("durationMs"), *selected.metadata.durationMs);
                         provider->fetch(selected, context);
                     });
    QObject::connect(
        provider.get(), &LyricsProvider::fetchFinished, &application,
        [&](const RequestContext &actual, const FetchResult &result) {
            evidence.insert(QStringLiteral("fetchContextPreserved"), actual == context);
            if (result.error)
                evidence.insert(QStringLiteral("fetchError"), result.error->message);
            else {
                evidence.insert(QStringLiteral("format"), result.document.rawFormat);
                evidence.insert(QStringLiteral("timedGroups"), result.document.lines.size());
                evidence.insert(QStringLiteral("translatedGroups"),
                                std::count_if(result.document.lines.begin(), result.document.lines.end(),
                                              [](const auto &line) { return !line.translation.isEmpty(); }));
                evidence.insert(QStringLiteral("provenancePreserved"),
                                result.document.source == selected.source && result.document.sourceId == selected.id);
            }
            writeEvidence();
            application.exit(result.error || result.document.lines.isEmpty() ? 1 : 0);
        });
    QTimer::singleShot(provider->operationTimeoutMs() * 2 + 1000, &application, [&] {
        evidence.insert(QStringLiteral("probeError"), QStringLiteral("Search/fetch deadline expired"));
        writeEvidence();
        application.exit(3);
    });
    provider->search(track, {}, context);
    return application.exec();
}
