#pragma once
#include "providerpolicy.h"
#include "types.h"
#include <QObject>

namespace Lyrics {
// Implementations must return the unchanged request context on every completion.
// Methods never block the GUI thread. Cancellation is advisory; callers still validate context.
class LyricsProvider : public QObject {
    Q_OBJECT
  public:
    using QObject::QObject;
    virtual Source source() const = 0;
    virtual int operationTimeoutMs() const {
        return ProviderPolicy{}.operationTimeoutMs();
    }
    virtual void search(const TrackMetadata &track, const QString &keyword, const RequestContext &context) = 0;
    virtual void fetch(const LyricCandidate &candidate, const RequestContext &context) = 0;
    virtual void cancelAll() = 0;
  signals:
    void searchFinished(const Lyrics::RequestContext &context, const Lyrics::SearchResult &result);
    void fetchFinished(const Lyrics::RequestContext &context, const Lyrics::FetchResult &result);
};
} // namespace Lyrics
