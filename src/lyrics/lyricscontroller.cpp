#include "lyricscontroller.h"
#include "matcher.h"
#include <QSet>
#include <QTimer>
#include <algorithm>

namespace Lyrics {
namespace {
int documentQuality(const LyricDocument &document) {
    if (document.instrumental)
        return 1;
    const bool timed = std::any_of(document.lines.cbegin(), document.lines.cend(), [](const auto &line) {
        return std::any_of(line.original.cbegin(), line.original.cend(),
                           [](const auto &text) { return !text.trimmed().isEmpty(); });
    });
    if (timed)
        return 3;
    return document.plainText.trimmed().isEmpty() ? 0 : 2;
}
bool hasTranslation(const LyricDocument &document) {
    return std::any_of(document.lines.cbegin(), document.lines.cend(), [](const auto &line) {
        return std::any_of(line.translation.cbegin(), line.translation.cend(),
                           [](const auto &text) { return !text.trimmed().isEmpty(); });
    });
}
} // namespace
LyricsController::LyricsController(const QVector<LyricsProvider *> &providers, LyricsStore *store, QObject *parent)
    : QObject(parent), m_providers(providers), m_store(store) {
    for (auto *provider : providers) {
        connect(provider, &LyricsProvider::searchFinished, this, &LyricsController::receiveSearch);
        connect(provider, &LyricsProvider::fetchFinished, this, &LyricsController::receiveFetch);
    }
    if (store) {
        connect(store, &LyricsStore::resolved, this, &LyricsController::receiveLookup);
        connect(store, &LyricsStore::completed, this, &LyricsController::receiveWrite);
    }
}
RequestContext LyricsController::context() const {
    return {m_player.uniqueOwner, m_player.connectionGeneration, m_player.trackEpoch, m_revision, 0};
}
bool LyricsController::sameOperation(const RequestContext &context) const {
    auto expected = this->context();
    expected.requestId = context.requestId;
    return expected == context;
}
LyricsProvider *LyricsController::provider(Source source) const {
    for (auto *provider : m_providers)
        if (provider->source() == source)
            return provider;
    return nullptr;
}
void LyricsController::setStatus(const QString &status) {
    if (m_status != status) {
        m_status = status;
        emit statusChanged();
    }
}
void LyricsController::setPersistenceStatus(const QString &status) {
    if (m_persistenceStatus != status) {
        m_persistenceStatus = status;
        emit persistenceChanged();
    }
}
void LyricsController::invalidate() {
    ++m_revision;
    m_searches.clear();
    m_fetch.reset();
    m_lookup.reset();
    m_writes.clear();
    m_latestAdvance.reset();
    m_bestAutomatic.reset();
    m_defaultCandidate.reset();
    m_qualityAnchor.reset();
    m_appliedAutomatic.reset();
    m_qualityChecks = 0;
    m_refreshingCache = false;
    m_lastAdvanceRequest = 0;
    m_fetchErrors.clear();
    for (auto *provider : m_providers)
        provider->cancelAll();
}
void LyricsController::setPlayer(const PlayerSnapshot &snapshot) {
    const auto previous = m_player;
    const bool changed = previous.uniqueOwner != snapshot.uniqueOwner ||
                         previous.connectionGeneration != snapshot.connectionGeneration ||
                         previous.trackEpoch != snapshot.trackEpoch;
    const bool stopped = snapshot.state == PlaybackState::Stopped;
    const bool resumedFromStop = previous.state == PlaybackState::Stopped && !stopped;
    m_player = snapshot;
    if (!changed && !resumedFromStop && !stopped) {
        const bool stableId = !snapshot.trackId.isEmpty() && snapshot.trackId == previous.trackId &&
                              !snapshot.trackId.endsWith(QStringLiteral("/NoTrack"));
        if (m_store && stableId && recordingKey(previous.metadata) != recordingKey(snapshot.metadata) &&
            isMetadataEnrichment(previous.metadata, snapshot.metadata))
            m_store->aliasMetadata(previous.metadata, snapshot.metadata, writeContext(StorageOperation::MetadataAlias));
        return;
    }
    invalidate();
    m_document = {};
    m_candidates.clear();
    m_selectedCandidate.reset();
    m_reference.clear();
    m_advance = 0;
    m_manual = false;
    emit documentChanged();
    emit candidatesChanged();
    emit advanceChanged();
    setPersistenceStatus({});
    if (snapshot.uniqueOwner.isEmpty())
        setStatus(QStringLiteral("等待播放器"));
    else if (stopped)
        setStatus(QStringLiteral("播放器已停止"));
    else if (snapshot.metadata.title.trimmed().isEmpty())
        setStatus(QStringLiteral("歌曲信息不完整"));
    else
        lookup();
}
void LyricsController::lookup() {
    if (!m_store) {
        search({}, false);
        return;
    }
    auto request = context();
    request.requestId = ++m_request;
    m_lookup = request;
    setStatus(QStringLiteral("正在读取本地歌词"));
    m_store->resolve(m_player.metadata, request);
}
void LyricsController::receiveLookup(const RequestContext &context, const LookupResult &result) {
    if (!sameOperation(context) || !m_lookup || context != *m_lookup)
        return;
    m_lookup.reset();
    m_manual = result.binding;
    m_selectedCandidate = result.candidate;
    m_reference = result.reference;
    m_advance = static_cast<int>(qBound<qint64>(-30000LL, result.advanceMs, 30000LL));
    emit advanceChanged();
    if (result.error)
        setPersistenceStatus(QStringLiteral("本地存储读取失败：") + result.error->message);
    if (result.document) {
        acceptDocument(*result.document, result.reference, m_advance);
        if (!result.binding && !result.automaticPolicyCurrent)
            search({}, false, true);
        return;
    }
    if (result.binding) {
        if (result.candidate)
            fetch(*result.candidate, true);
        else
            setStatus(QStringLiteral("已绑定歌词暂不可用，请重新导入或重置绑定"));
        return;
    }
    search({}, false);
}
RequestContext LyricsController::writeContext(StorageOperation operation) {
    auto request = context();
    request.requestId = ++m_request;
    m_writes[request.requestId] = operation;
    return request;
}
void LyricsController::receiveWrite(const RequestContext &context, const WriteResult &result) {
    if (!sameOperation(context) || !m_writes.contains(context.requestId))
        return;
    const auto operation = m_writes.take(context.requestId);
    if (operation != result.operation)
        return;
    if (operation == StorageOperation::Advance && m_latestAdvance != context.requestId)
        return;
    if (!result.success) {
        setPersistenceStatus(QStringLiteral("未保存：") +
                             (result.error ? result.error->message : QStringLiteral("存储操作失败")));
        if (operation == StorageOperation::Import)
            setStatus(QStringLiteral("导入失败，原歌词仍可使用"));
        return;
    }
    switch (operation) {
    case StorageOperation::Import:
        if (result.document) {
            m_reference = result.reference;
            acceptDocument(*result.document, result.reference, static_cast<int>(result.advanceMs));
        }
        setPersistenceStatus(QStringLiteral("本地歌词已保存"));
        break;
    case StorageOperation::Bind:
        if (result.reference == m_reference && !m_latestAdvance) {
            m_advance = static_cast<int>(result.advanceMs);
            emit advanceChanged();
        }
        setPersistenceStatus(QStringLiteral("歌词选择已保存"));
        break;
    case StorageOperation::Advance:
        m_latestAdvance.reset();
        if (result.reference == m_reference) {
            m_advance = static_cast<int>(result.advanceMs);
            emit advanceChanged();
        }
        setPersistenceStatus(QStringLiteral("时间调整已保存"));
        break;
    case StorageOperation::ResetBinding:
        setPersistenceStatus(QStringLiteral("绑定已重置"));
        invalidate();
        m_manual = false;
        m_reference.clear();
        m_selectedCandidate.reset();
        m_document = {};
        emit documentChanged();
        m_advance = 0;
        emit advanceChanged();
        lookup();
        break;
    case StorageOperation::ClearCache:
        setPersistenceStatus(QStringLiteral("下载缓存已清理，绑定与导入保留"));
        break;
    case StorageOperation::Download:
        if (result.error)
            setPersistenceStatus(QStringLiteral("歌词已缓存，但时间调整读取失败：") + result.error->message);
        if (!result.error && result.reference == m_reference && !m_latestAdvance &&
            context.requestId > m_lastAdvanceRequest) {
            m_advance = static_cast<int>(qBound<qint64>(-30000LL, result.advanceMs, 30000LL));
            emit advanceChanged();
        }
        break;
    case StorageOperation::MetadataAlias:
        break;
    }
}
void LyricsController::retry() {
    if (m_manual && m_selectedCandidate) {
        const auto selected = *m_selectedCandidate;
        invalidate();
        fetch(selected, true);
    } else {
        invalidate();
        lookup();
    }
}
void LyricsController::manualSearch(const QString &keyword) {
    search(keyword, true);
}
void LyricsController::search(const QString &keyword, bool manual, bool refreshCache) {
    if (m_player.uniqueOwner.isEmpty() || m_player.metadata.title.trimmed().isEmpty())
        return;
    invalidate();
    m_refreshingCache = refreshCache;
    m_manualSearch = manual;
    m_searchErrors = 0;
    m_errors.clear();
    m_candidates.clear();
    emit candidatesChanged();
    setStatus(QStringLiteral("正在搜索歌词"));
    QVector<RequestContext> requests;
    for (auto *provider : m_providers) {
        auto request = context();
        request.requestId = ++m_request;
        requests.append(request);
        m_searches.insert(request.requestId, provider->source());
    }
    if (requests.isEmpty()) {
        setStatus(QStringLiteral("没有可用歌词源，可导入本地 LRC"));
        return;
    }
    for (int i = 0; i < m_providers.size(); ++i) {
        m_providers[i]->search(m_player.metadata, keyword, requests[i]);
        const auto request = requests[i];
        auto *source = m_providers[i];
        QTimer::singleShot(source->operationTimeoutMs(), this, [this, source, request] {
            if (!sameOperation(request) || !m_searches.remove(request.requestId))
                return;
            ++m_searchErrors;
            m_errors.append(sourceName(source->source()) + QStringLiteral(": 歌词源请求超时"));
            source->cancelAll();
            if (m_searches.isEmpty())
                finishSearch();
        });
    }
}
void LyricsController::receiveSearch(const RequestContext &context, const SearchResult &result) {
    if (!sameOperation(context) || !m_searches.contains(context.requestId))
        return;
    const Source expectedSource = m_searches.take(context.requestId);
    if (result.error) {
        ++m_searchErrors;
        m_errors.append(sourceName(expectedSource) + QStringLiteral(": ") + result.error->message);
    } else
        for (const auto &candidate : result.candidates)
            if (candidate.source == expectedSource)
                m_candidates.append(candidate);
    if (m_searches.isEmpty())
        finishSearch();
}
void LyricsController::finishSearch() {
    m_candidates = Matcher::rank(m_player.metadata, m_candidates);
    QSet<QString> seen;
    QVector<LyricCandidate> unique;
    for (const auto &candidate : m_candidates) {
        const auto identity = QString::number(int(candidate.source)) + QLatin1Char(':') + candidate.id;
        if (!seen.contains(identity)) {
            seen.insert(identity);
            unique.append(candidate);
        }
    }
    m_candidates = unique;
    emit candidatesChanged();
    if (m_candidates.isEmpty()) {
        if (m_refreshingCache && documentQuality(m_document))
            setStatus(m_searchErrors
                          ? QStringLiteral("歌词刷新失败，继续使用缓存：") + m_errors.join(QStringLiteral("；"))
                          : QStringLiteral("没有新的搜索结果，继续使用缓存"));
        else
            setStatus(m_searchErrors ? QStringLiteral("歌词源请求失败，可重试：") + m_errors.join(QStringLiteral("；"))
                                     : QStringLiteral("没有搜索结果，可手动搜索"));
    } else if (!m_manualSearch && Matcher::canAutoSelect(m_candidates)) {
        m_fetchIndex = 0;
        fetch(m_candidates[m_fetchIndex], false);
    } else
        setStatus(QStringLiteral("请选择匹配的歌曲"));
}
void LyricsController::fetch(const LyricCandidate &candidate, bool manual) {
    auto *source = provider(candidate.source);
    m_manual = manual;
    if (!manual && !m_defaultCandidate) {
        m_defaultCandidate = candidate;
        if (!m_refreshingCache || !documentQuality(m_document))
            m_selectedCandidate = candidate;
    }
    m_fetchCandidate = candidate;
    auto request = context();
    request.requestId = ++m_request;
    m_fetch = request;
    setStatus(QStringLiteral("正在获取歌词 · ") + sourceName(candidate.source));
    if (!source) {
        FetchResult failure;
        failure.error = ProviderError{ErrorCategory::Transport, QStringLiteral("该歌词源不可用"), {}};
        QTimer::singleShot(0, this, [this, request, failure] { receiveFetch(request, failure); });
        return;
    }
    source->fetch(candidate, request);
    QTimer::singleShot(source->operationTimeoutMs(), this, [this, source, request] {
        if (m_fetch && *m_fetch == request && sameOperation(request)) {
            m_fetch.reset(); // Cancellation may synchronously emit a Canceled completion.
            source->cancelAll();
            m_fetch = request;
            FetchResult failure;
            failure.error = ProviderError{ErrorCategory::Timeout, QStringLiteral("请求超时"), {}};
            receiveFetch(request, failure);
        }
    });
}
void LyricsController::acceptDocument(const LyricDocument &document, const QString &reference, int advance) {
    m_document = document;
    m_reference = reference;
    m_advance = qBound(-30000, advance, 30000);
    emit documentChanged();
    emit advanceChanged();
    if (document.instrumental)
        setStatus(QStringLiteral("纯音乐"));
    else if (!document.lines.isEmpty())
        setStatus(QStringLiteral("歌词源 · ") + sourceName(document.source));
    else if (!document.plainText.isEmpty())
        setStatus(QStringLiteral("只有文本歌词，未同步"));
    else
        setStatus(QStringLiteral("没有可用歌词"));
}
void LyricsController::receiveFetch(const RequestContext &context, const FetchResult &result) {
    if (!sameOperation(context) || !m_fetch || context != *m_fetch || !m_fetchCandidate)
        return;
    m_fetch.reset();
    const auto selected = *m_fetchCandidate;
    auto selectedDocument = result.document;
    if (!m_manual) {
        if (result.error)
            m_fetchErrors.append(sourceName(selected.source) + QStringLiteral(": ") + result.error->message);
        else {
            const int quality = documentQuality(selectedDocument);
            if (quality < 3)
                selectedDocument.lines.clear();
            const int previous = m_bestAutomatic ? documentQuality(m_bestAutomatic->document) : 0;
            const bool betterTranslation = quality == 3 && previous == 3 && hasTranslation(selectedDocument) &&
                                           !hasTranslation(m_bestAutomatic->document);
            if (quality > previous || betterTranslation) {
                m_bestAutomatic = DocumentChoice{selectedDocument, selected, m_fetchIndex};
                if (quality == 3) {
                    if (!m_qualityAnchor)
                        m_qualityAnchor = selected;
                    applyAutomatic(); // Display first useful timed content before optional checks.
                }
            }
        }
        advanceAutomatic();
        return;
    }
    if (result.error) {
        setStatus(QStringLiteral("已绑定歌词暂不可用，可重试或重置绑定：") + result.error->message);
        return;
    }
    m_selectedCandidate = selected;
    const QString reference = LyricsStore::providerReference(selected);
    acceptDocument(selectedDocument, reference, m_advance);
    const bool hasContent =
        !selectedDocument.lines.isEmpty() || !selectedDocument.plainText.isEmpty() || selectedDocument.instrumental;
    if (m_store && hasContent)
        m_store->saveDownload(m_player.metadata, selected, selectedDocument, writeContext(StorageOperation::Download),
                              false);
}
void LyricsController::advanceAutomatic() {
    while (++m_fetchIndex < m_candidates.size()) {
        const auto &next = m_candidates[m_fetchIndex];
        if (m_bestAutomatic && m_bestAutomatic->candidate.reasons.contains(QStringLiteral("prefer-non-live")) &&
            !next.reasons.contains(QStringLiteral("prefer-non-live")))
            break; // Any useful non-Live content outranks the Live recording tier.
        if (m_qualityAnchor) {
            if (m_qualityChecks >= Matcher::MaximumQualityRefinements)
                break;
            if (!Matcher::samePreferenceTier(*m_qualityAnchor, next) ||
                qAbs(m_qualityAnchor->score - next.score) > Matcher::NearScoreBand + 1e-9)
                continue;
            ++m_qualityChecks;
        }
        fetch(m_candidates[m_fetchIndex], false);
        return;
    }
    finishAutomatic();
}
void LyricsController::applyAutomatic() {
    if (!m_bestAutomatic || m_appliedAutomatic == m_bestAutomatic->index)
        return;
    m_appliedAutomatic = m_bestAutomatic->index;
    const auto &choice = *m_bestAutomatic;
    m_selectedCandidate = choice.candidate;
    const auto reference = LyricsStore::providerReference(choice.candidate);
    const int advance = reference == m_reference ? m_advance : 0;
    acceptDocument(choice.document, reference, advance);
    m_refreshingCache = false;
    if (m_store)
        m_store->saveDownload(m_player.metadata, choice.candidate, choice.document,
                              writeContext(StorageOperation::Download), true);
}
void LyricsController::finishAutomatic() {
    if (m_bestAutomatic) {
        applyAutomatic();
        if (documentQuality(m_bestAutomatic->document) == 3)
            setStatus(QStringLiteral("歌词源 · ") + sourceName(m_bestAutomatic->document.source));
        else if (m_bestAutomatic->document.instrumental)
            setStatus(QStringLiteral("纯音乐"));
        else
            setStatus(QStringLiteral("只有文本歌词，未同步"));
        return;
    }
    if (m_refreshingCache && documentQuality(m_document)) {
        setStatus(m_fetchErrors.isEmpty()
                      ? QStringLiteral("没有新的可用歌词，继续使用缓存")
                      : QStringLiteral("歌词刷新失败，继续使用缓存：") + m_fetchErrors.join(QStringLiteral("；")));
    } else {
        m_selectedCandidate = m_defaultCandidate;
        if (m_reference.isEmpty() && m_defaultCandidate)
            m_reference = LyricsStore::providerReference(*m_defaultCandidate);
        setStatus(m_fetchErrors.isEmpty()
                      ? QStringLiteral("已自动选择歌曲，但没有可用歌词")
                      : QStringLiteral("获取歌词失败，可重试：") + m_fetchErrors.join(QStringLiteral("；")));
    }
}
void LyricsController::chooseCandidate(int index) {
    if (index < 0 || index >= m_candidates.size())
        return;
    const auto candidate = m_candidates[index];
    invalidate();
    m_reference = LyricsStore::providerReference(candidate);
    m_selectedCandidate = candidate;
    m_advance = 0;
    emit advanceChanged();
    if (m_store) {
        setPersistenceStatus(QStringLiteral("正在保存歌词选择"));
        m_store->bind(m_player.metadata, candidate, writeContext(StorageOperation::Bind));
    }
    fetch(candidate, true);
}
void LyricsController::importDocument(const LyricDocument &document) {
    invalidate();
    m_manual = true;
    m_selectedCandidate.reset();
    acceptDocument(document, QStringLiteral("local:memory"), 0);
}
void LyricsController::importFile(const QString &path) {
    if (!m_store || m_player.uniqueOwner.isEmpty() || m_player.metadata.title.trimmed().isEmpty()) {
        setPersistenceStatus(QStringLiteral("请先选择有效歌曲再导入"));
        return;
    }
    invalidate();
    m_manual = true;
    m_selectedCandidate.reset();
    setStatus(QStringLiteral("正在导入本地歌词"));
    setPersistenceStatus(QStringLiteral("正在保存本地歌词"));
    m_store->importFile(m_player.metadata, path, writeContext(StorageOperation::Import));
}
void LyricsController::setAdvance(int milliseconds) {
    m_advance = qBound(-30000, milliseconds, 30000);
    emit advanceChanged();
    if (m_store && !m_reference.isEmpty() && m_reference != QStringLiteral("local:memory")) {
        setPersistenceStatus(QStringLiteral("正在保存时间调整"));
        const auto request = writeContext(StorageOperation::Advance);
        m_latestAdvance = request.requestId;
        m_lastAdvanceRequest = request.requestId;
        m_store->setAdvance(m_player.metadata, m_reference, m_advance, request);
    }
}
void LyricsController::resetBinding() {
    if (!m_store || m_player.uniqueOwner.isEmpty())
        return;
    invalidate();
    setPersistenceStatus(QStringLiteral("正在重置绑定"));
    m_store->resetBinding(m_player.metadata, writeContext(StorageOperation::ResetBinding));
}
void LyricsController::clearCache() {
    if (!m_store)
        return;
    setPersistenceStatus(QStringLiteral("正在清理下载缓存"));
    m_store->clearCache(writeContext(StorageOperation::ClearCache));
}
} // namespace Lyrics
