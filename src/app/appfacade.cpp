#include "appfacade.h"
#include "desktop/overlaycontroller.h"
#include "lyrics/lyricparser.h"
#include "media/timingpolicy.h"
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Lyrics {
int LyricListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_lines.size());
}
QVariant LyricListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_lines.size())
        return {};
    const auto &line = m_lines[index.row()];
    switch (role) {
    case Original:
        return line.original.join(u'\n');
    case Translation:
        return line.translation.join(u'\n');
    case StartMs:
        return line.startMs;
    case DocumentToken:
        return documentToken();
    default:
        return {};
    }
}
QHash<int, QByteArray> LyricListModel::roleNames() const {
    return {
        {Original, "original"}, {Translation, "translation"}, {StartMs, "startMs"}, {DocumentToken, "documentToken"}};
}
void LyricListModel::setDocument(const LyricDocument &document) {
    beginResetModel();
    ++m_generation;
    m_lines = document.lines;
    endResetModel();
}
AppFacade::AppFacade(PlayerSelector *selector, LyricsController *controller, QObject *parent)
    : QObject(parent), m_selector(selector), m_controller(controller) {
    QSettings settings;
    qRegisterMetaType<TransportRequest>();
    const auto controls = settings.value(QStringLiteral("view/showPlaybackControls"), true);
    if (controls.metaType() == QMetaType::fromType<bool>())
        m_showPlaybackControls = controls.toBool();
    else if (controls.metaType() == QMetaType::fromType<QString>() &&
             (controls.toString() == QStringLiteral("true") || controls.toString() == QStringLiteral("false")))
        m_showPlaybackControls = controls.toString() == QStringLiteral("true");
    // Preserve an explicit legacy single-line choice; dual-line now defaults to two originals.
    bool validMode = false;
    const int storedMode =
        settings
            .value(QStringLiteral("view/overlayMode"),
                   settings.value(QStringLiteral("view/overlayTwoLines"), true).toBool() ? CurrentAndNext : SingleLine)
            .toInt(&validMode);
    if (validMode && storedMode >= SingleLine && storedMode <= OriginalAndTranslation)
        m_overlayMode = static_cast<OverlayMode>(storedMode);
    m_desktop = projectDesktop();
    connect(&m_windowStyle, &LyricStyle::persistenceChanged, this, &AppFacade::stateChanged);
    connect(&m_desktopStyle, &LyricStyle::persistenceChanged, this, &AppFacade::stateChanged);
    connect(&m_desktopStyle, &LyricStyle::changed, this, [this] { tick(false, true, false); });
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, &AppFacade::fontFamiliesChanged);
    connect(selector, &PlayerSelector::selectedChanged, this, &AppFacade::setSnapshot);
    connect(selector, &PlayerSelector::playersChanged, this, &AppFacade::playerChanged);
    connect(controller, &LyricsController::statusChanged, this, &AppFacade::stateChanged);
    connect(controller, &LyricsController::candidatesChanged, this, &AppFacade::stateChanged);
    connect(controller, &LyricsController::persistenceChanged, this, &AppFacade::stateChanged);
    connect(controller, &LyricsController::advanceChanged, this, [this] {
        invalidateSeek();
        tick(false, true);
        emit advanceChanged();
    });
    connect(controller, &LyricsController::documentChanged, this, [this] {
        invalidateSeek();
        m_model.setDocument(m_controller->document());
        rebuildDesktopOriginals();
        tick(false, true);
        emit stateChanged();
        emit seekChanged();
        updatePlayerNotice();
    });
    connect(controller, &LyricsController::displayMetadataChanged, this, [this] {
        invalidateSeek();
        const QUrl nextArtwork = artwork();
        if (nextArtwork != m_displayedArtwork) {
            m_displayedArtwork = nextArtwork;
            resetArtworkPalette();
        }
        updatePlayerNotice();
        emit playerChanged();
        emit seekChanged();
    });
    m_tick.setInterval(TimingPolicy::displayIntervalMs);
    connect(&m_tick, &QTimer::timeout, this, [this] { tick(); });
    const QString manualService = settings.value(QStringLiteral("player/manualService")).toString();
    if (manualService.startsWith(QStringLiteral("org.mpris.MediaPlayer2.")))
        m_selector->selectManual(manualService);
}
void AppFacade::attachOverlay(OverlayController *overlay) {
    m_overlay = overlay;
    connect(overlay, &OverlayController::changed, this, &AppFacade::overlayChanged);
    emit overlayChanged();
}
void AppFacade::setSnapshot(const PlayerSnapshot &snapshot, bool calibrated) {
    // Blank metadata for an already displayed track is a transient detach, not
    // a new playback position: keep the retained lyric line frozen.
    const bool trackMetadataMissing = snapshot.metadata.title.trimmed().isEmpty() &&
                                      !m_controller->displayMetadata().title.trimmed().isEmpty();
    const bool timeline = !snapshot.uniqueOwner.isEmpty() && snapshot.state != PlaybackState::Stopped &&
                          !trackMetadataMissing;
    const bool transportIdentityChanged = m_snapshot.serviceName != snapshot.serviceName ||
                                          m_snapshot.uniqueOwner != snapshot.uniqueOwner ||
                                          m_snapshot.connectionGeneration != snapshot.connectionGeneration ||
                                          m_transportSelectionRevision != m_selector->selectionRevision();
    const bool changedTransport = transportIdentityChanged || m_snapshot.state != snapshot.state ||
                                  m_snapshot.canControl != snapshot.canControl ||
                                  m_snapshot.canPlay != snapshot.canPlay || m_snapshot.canPause != snapshot.canPause ||
                                  m_snapshot.canGoPrevious != snapshot.canGoPrevious ||
                                  m_snapshot.canGoNext != snapshot.canGoNext;
    if (transportIdentityChanged) {
        m_pendingTransport.reset();
        m_transportStatus.clear();
    }
    m_transportSelectionRevision = m_selector->selectionRevision();
    if (m_snapshot.uniqueOwner != snapshot.uniqueOwner ||
        m_snapshot.connectionGeneration != snapshot.connectionGeneration ||
        m_snapshot.trackEpoch != snapshot.trackEpoch || m_snapshot.trackId != snapshot.trackId ||
        (m_pendingSeek && (!snapshot.canControl || !snapshot.canSeek)))
        invalidateSeek();
    const auto predictedPosition = m_clock.positionMs();
    if (timeline)
        m_clock.update(snapshot, calibrated);
    else
        m_clock.freeze();
    const auto calibratedPosition = m_clock.positionMs();
    const bool correctedPosition = timeline && calibrated && predictedPosition && calibratedPosition &&
                                   qAbs(*predictedPosition - *calibratedPosition) > TimingPolicy::maximumDbusLatencyMs;
    const bool discontinuity = m_snapshot.uniqueOwner != snapshot.uniqueOwner ||
                               m_snapshot.connectionGeneration != snapshot.connectionGeneration ||
                               m_snapshot.trackEpoch != snapshot.trackEpoch ||
                               m_snapshot.clockGeneration != snapshot.clockGeneration ||
                               m_snapshot.trackId != snapshot.trackId || m_snapshot.state != snapshot.state ||
                               m_snapshot.rate != snapshot.rate || correctedPosition;
    m_snapshot = snapshot;
    m_controller->setPlayer(snapshot);
    if (timeline && snapshot.state == PlaybackState::Playing)
        m_tick.start();
    else
        m_tick.stop();
    tick(!discontinuity, discontinuity);
    updatePlayerNotice();
    emit playerChanged();
    emit seekChanged();
    if (changedTransport)
        emit transportChanged();
}
QString AppFacade::playerNotice() const {
    if (m_controller->previewing() || hasLiveTrack(m_snapshot))
        return {};
    if (m_controller->displayMetadata().title.trimmed().isEmpty())
        return {};
    if (m_snapshot.uniqueOwner.isEmpty() || m_snapshot.state == PlaybackState::Stopped)
        return QStringLiteral("播放器已关闭，继续显示上次歌词");
    return QStringLiteral("歌曲信息不完整，继续显示上次歌词");
}
void AppFacade::updatePlayerNotice() {
    const QString notice = playerNotice();
    if (notice == m_lastPlayerNotice)
        return;
    m_lastPlayerNotice = notice;
    emit playerNoticeChanged();
}
QString AppFacade::transportHint() const {
    if (m_snapshot.uniqueOwner.isEmpty())
        return QStringLiteral("请在设置中选择已连接的播放器");
    if (!m_snapshot.canControl)
        return QStringLiteral("当前播放器不支持播放控制");
    if (m_pendingTransport)
        return QStringLiteral("正在等待播放器响应");
    return {};
}
void AppFacade::requestTransport(TransportAction action) {
    if (m_pendingTransport)
        return;
    if (!supportsTransport(m_snapshot, action)) {
        m_transportStatus = transportHint().isEmpty() ? QStringLiteral("当前播放器不支持此操作") : transportHint();
        emit transportChanged();
        return;
    }
    const TransportRequest request{m_snapshot.uniqueOwner, m_snapshot.connectionGeneration,
                                   m_transportSelectionRevision, ++m_nextTransportId, action};
    m_pendingTransport = request;
    m_transportStatus.clear();
    emit transportChanged();
    emit transportRequested(request);
}
void AppFacade::completeTransport(const TransportRequest &request, bool success, const QString &message) {
    if (!m_pendingTransport || *m_pendingTransport != request ||
        request.selectionRevision != m_selector->selectionRevision() || request.uniqueOwner != m_snapshot.uniqueOwner ||
        request.connectionGeneration != m_snapshot.connectionGeneration)
        return;
    m_pendingTransport.reset();
    m_transportStatus = success ? QString() : message;
    emit transportChanged();
}
void AppFacade::setShowPlaybackControls(bool visible) {
    if (visible == m_showPlaybackControls && m_controlsPersistenceError.isEmpty())
        return;
    m_showPlaybackControls = visible;
    QSettings settings;
    settings.setValue(QStringLiteral("view/showPlaybackControls"), visible);
    settings.sync();
    m_controlsPersistenceError = settings.status() == QSettings::NoError
                                     ? QString()
                                     : QStringLiteral("播放控制显示设置未能保存，请检查配置目录权限");
    emit playbackControlsChanged();
    emit stateChanged();
}

QString AppFacade::seekHint() const {
    if (m_controller->previewing())
        return QStringLiteral("预览模式不支持点击跳播");
    if (m_snapshot.uniqueOwner.isEmpty())
        return QStringLiteral("等待播放器连接");
    if (!m_controller->document().plainText.isEmpty() || m_controller->document().lines.isEmpty())
        return QStringLiteral("有时间标记的歌词才支持点击跳播");
    if (!m_snapshot.canControl || !m_snapshot.canSeek || !isSeekableTrackPath(m_snapshot.trackId))
        return QStringLiteral("当前播放器不支持歌词跳播");
    return {};
}
bool AppFacade::canSeek() const {
    return seekHint().isEmpty();
}
void AppFacade::invalidateSeek() {
    if (!m_pendingSeek && m_seekStatus.isEmpty())
        return;
    m_pendingSeek.reset();
    m_seekStatus.clear();
    emit seekChanged();
}
void AppFacade::seekLyric(int row, const QString &documentToken) {
    invalidateSeek();
    const auto &lines = m_controller->document().lines;
    if (documentToken != m_model.documentToken() || row < 0 || row >= lines.size()) {
        m_seekStatus = QStringLiteral("歌词已更新，请重新点击");
        emit seekChanged();
        return;
    }
    if (!canSeek()) {
        m_seekStatus = seekHint();
        emit seekChanged();
        return;
    }
    const qint64 start = lines[row].startMs;
    const qint64 adjustment = advanceMs();
    if (start < 0 || (adjustment < 0 && start > std::numeric_limits<qint64>::max() + adjustment)) {
        m_seekStatus = QStringLiteral("这句歌词的时间无效");
        emit seekChanged();
        return;
    }
    qint64 target = start <= adjustment ? 0 : start - adjustment;
    if (const auto duration = m_controller->displayMetadata().durationMs; duration && *duration > 0)
        target = qMin(target, *duration);
    if (target > std::numeric_limits<qint64>::max() / 1000) {
        m_seekStatus = QStringLiteral("这句歌词的时间无效");
        emit seekChanged();
        return;
    }
    SeekRequest request{m_snapshot.uniqueOwner,
                        m_snapshot.connectionGeneration,
                        m_snapshot.trackEpoch,
                        m_snapshot.clockGeneration,
                        ++m_nextSeekId,
                        m_snapshot.trackId,
                        target};
    m_pendingSeek = PendingSeek{request, documentToken, advanceMs()};
    m_seekStatus = QStringLiteral("正在跳转播放位置…");
    emit seekChanged();
    emit seekRequested(request);
}
void AppFacade::completeSeek(const SeekRequest &request, bool success, const QString &message) {
    if (!m_pendingSeek || m_pendingSeek->request != request ||
        m_pendingSeek->documentToken != m_model.documentToken() || m_pendingSeek->advanceMs != advanceMs() ||
        request.uniqueOwner != m_snapshot.uniqueOwner ||
        request.connectionGeneration != m_snapshot.connectionGeneration ||
        request.trackEpoch != m_snapshot.trackEpoch || request.trackId != m_snapshot.trackId)
        return;
    m_pendingSeek.reset();
    m_seekStatus = success ? QString() : (message.isEmpty() ? QStringLiteral("跳转失败，请重试") : message);
    emit seekChanged();
    if (success)
        emit seekSucceeded();
}
void AppFacade::tick(bool permitAdjacentProgress, bool forcePresentation, bool notifyWindow) {
    if (m_clock.observeGap()) {
        permitAdjacentProgress = false;
        forcePresentation = true;
        emit recalibrationRequested();
    }
    const int previousLine = m_activeLine;
    const bool previewing = m_controller->previewing();
    const auto position = previewing ? std::optional<qint64>() : m_clock.positionMs();
    const auto &displayMetadata = m_controller->displayMetadata();
    m_activeLine = position ? LyricParser::activeLine(m_controller->document(), *position, advanceMs()) : -1;
    if (displayMetadata.durationMs && position && *position >= *displayMetadata.durationMs)
        m_activeLine = -1;
    const QString original = activeOriginal();
    const QString next = nextOriginal();
    const QString translation = activeTranslation();
    const QString synchronization = syncStatus();
    const bool changed = m_activeLine != previousLine || original != m_lastOriginal || next != m_lastNextOriginal ||
                         translation != m_lastTranslation || synchronization != m_lastSyncStatus;
    auto desktop = projectDesktop();
    desktop.generation = m_desktop.generation + (forcePresentation ? 1 : 0);
    const bool presentationChanged = desktop != m_desktop;
    const bool adjacentProgress = permitAdjacentProgress && m_snapshot.state == PlaybackState::Playing &&
                                  desktop.generation == m_desktop.generation && desktop.originalRows &&
                                  m_desktop.originalRows && m_desktop.currentGroup >= 0 &&
                                  desktop.currentGroup > m_desktop.currentGroup &&
                                  desktop.currentGroup == m_desktop.previewGroup;
    m_desktop = std::move(desktop);
    const auto reveal = projectDesktopReveal(position);
    const bool revealChanged = reveal != m_reveal;
    m_reveal = reveal;
    if (changed) {
        m_lastOriginal = original;
        m_lastNextOriginal = next;
        m_lastTranslation = translation;
        m_lastSyncStatus = synchronization;
        emit displayChanged();
    }
    if (presentationChanged) {
        emit desktopPresentationChanged();
        emit overlayPresentationChanged(adjacentProgress);
    }
    if (revealChanged)
        emit desktopRevealChanged();
    if (notifyWindow && (changed || forcePresentation))
        emit windowPresentationChanged(permitAdjacentProgress && m_snapshot.state == PlaybackState::Playing &&
                                       previousLine >= 0 && m_activeLine == previousLine + 1);
    const qint64 displayedPosition = position.value_or(-1);
    if (displayedPosition != m_lastPosition) {
        m_lastPosition = displayedPosition;
        emit positionChanged();
    }
}
void AppFacade::invalidateSynchronization() {
    if (m_snapshot.uniqueOwner.isEmpty())
        return;
    m_clock.invalidate();
    tick(false, true);
    emit recalibrationRequested();
}
QString AppFacade::syncStatus() const {
    if (m_controller->previewing())
        return {};
    if (m_snapshot.uniqueOwner.isEmpty())
        return {};
    return m_clock.synchronized() ? QString() : QStringLiteral("播放器未提供可靠进度，同步不可用");
}
QString AppFacade::activeOriginal() const {
    const auto &lines = m_controller->document().lines;
    return m_activeLine >= 0 && m_activeLine < lines.size() ? lines[m_activeLine].original.join(u'\n') : QString();
}
QString AppFacade::activeTranslation() const {
    const auto &lines = m_controller->document().lines;
    return m_activeLine >= 0 && m_activeLine < lines.size() ? lines[m_activeLine].translation.join(u'\n') : QString();
}
QString AppFacade::nextOriginal() const {
    const int next = m_activeLine >= 0 && m_activeLine < m_nextOriginal.size() ? m_nextOriginal[m_activeLine] : -1;
    return next >= 0 ? m_originals[next] : QString();
}
void AppFacade::rebuildDesktopOriginals() {
    const auto &lines = m_controller->document().lines;
    m_originals.clear();
    m_previousOriginal.resize(lines.size());
    m_nextOriginal.resize(lines.size());
    int previous = -1;
    for (int i = 0; i < lines.size(); ++i) {
        QStringList fragments;
        for (const auto &fragment : lines[i].original)
            if (!fragment.trimmed().isEmpty())
                fragments.append(fragment);
        m_originals.append(fragments.join(u'\n'));
        m_previousOriginal[i] = previous;
        if (!m_originals[i].isEmpty())
            previous = i;
    }
    int next = -1;
    for (int i = static_cast<int>(lines.size()) - 1; i >= 0; --i) {
        m_nextOriginal[i] = next;
        if (!m_originals[i].isEmpty())
            next = i;
    }
}
AppFacade::DesktopPresentation AppFacade::projectDesktop() const {
    DesktopPresentation result;
    result.originalRows = m_overlayMode == CurrentAndNext ||
                          (m_overlayMode == OriginalAndTranslation &&
                           (!m_desktopStyle.translationVisible() || activeTranslation().trimmed().isEmpty()));
    if (m_activeLine < 0 || m_activeLine >= m_originals.size())
        return result;
    const auto flattened = [](QString text) { return text.replace(u'\n', QStringLiteral(" / ")); };
    result.currentGroup = m_originals[m_activeLine].isEmpty() ? -1 : m_activeLine;
    if (result.originalRows) {
        result.previewGroup = m_nextOriginal[m_activeLine];
        const int previous = m_previousOriginal[m_activeLine];
        if (result.currentGroup < 0 && previous >= 0 && result.previewGroup >= 0) {
            result.currentGroup = previous;
            result.retained = true;
            const auto &lines = m_controller->document().lines;
            result.dimmed = lines[result.previewGroup].startMs - lines[previous].startMs >= 8000;
        }
        if (result.previewGroup >= 0)
            result.secondText = flattened(m_originals[result.previewGroup]);
    } else if (m_overlayMode == OriginalAndTranslation) {
        result.secondText = flattened(activeTranslation());
    }
    if (result.currentGroup >= 0)
        result.currentText = flattened(m_originals[result.currentGroup]);
    return result;
}
AppFacade::DesktopReveal AppFacade::projectDesktopReveal(std::optional<qint64> position) const {
    DesktopReveal result;
    result.rate = std::isfinite(m_snapshot.rate) && m_snapshot.rate > 0 ? m_snapshot.rate : 1;
    const auto &lines = m_controller->document().lines;
    // A translation-only group has no projected original identity, but still owns its timing.
    const int group =
        !m_desktop.originalRows && !m_desktop.secondText.isEmpty() ? m_activeLine : m_desktop.currentGroup;
    if (!position || group < 0 || group >= lines.size())
        return result;
    result.playing = m_snapshot.state == PlaybackState::Playing;
    // Match the parser's bounded advance and overflow behavior for both position and track end.
    const qint64 advance = qBound<qint64>(-24 * 60 * 60 * 1000LL, advanceMs(), 24 * 60 * 60 * 1000LL);
    const auto adjusted = [advance](qint64 value) {
        if (advance < 0 && value < std::numeric_limits<qint64>::min() - advance)
            return std::numeric_limits<qint64>::min();
        return value > std::numeric_limits<qint64>::max() - qAbs(advance) ? value : value + advance;
    };
    const qint64 start = lines[group].startMs;
    std::optional<qint64> end;
    const auto considerEnd = [&end, start](qint64 candidate) {
        if (candidate > start && (!end || candidate < *end))
            end = candidate;
    };
    if (lines[group].endMs)
        considerEnd(*lines[group].endMs);
    // Raw groups include timed blanks: never use the nonblank preview as the reveal endpoint.
    if (group + 1 < lines.size())
        considerEnd(lines[group + 1].startMs);
    const auto displayDuration = m_controller->displayMetadata().durationMs;
    if (displayDuration)
        considerEnd(adjusted(*displayDuration));
    // Integer span keeps the exact endpoint on MSVC, where long double is double.
    qint64 span = 8000;
    if (end) {
        span = start < 0 && *end > std::numeric_limits<qint64>::max() + start ? std::numeric_limits<qint64>::max()
                                                                              : *end - start;
    }
    result.durationMs = span;
    if (m_desktop.retained) {
        result.progress = 1;
        return result;
    }
    const double duration = static_cast<double>(span);
    const double head = qMin(350.0, duration * .15);
    // Reserve two display samples in wall time, bounded to half the source span.
    // A shorter tail can fall entirely between ticks, losing the terminal glyphs.
    // Keep at least 35% of even a tiny span for motion; never extend source timing.
    const double sampleGuard = qMin(duration * .5, 2.0 * TimingPolicy::displayIntervalMs * result.rate);
    const double tail = qMax(qMin(450.0, duration * .15), sampleGuard);
    const double elapsed = static_cast<double>(adjusted(*position)) - static_cast<double>(start);
    result.progress = static_cast<qreal>(qBound(0.0, (elapsed - head) / (duration - head - tail), 1.0));
    return result;
}
void AppFacade::requestOverlayLock() {
    if (m_overlay)
        m_overlay->requestLock();
}
QVariantList AppFacade::players() const {
    QVariantList list{QVariantMap{{QStringLiteral("name"), QStringLiteral("自动选择播放器")},
                                  {QStringLiteral("service"), QString()}}};
    bool manualPresent = false;
    for (const auto &player : m_selector->players()) {
        manualPresent |= player.serviceName == m_selector->manualService();
        list.append(QVariantMap{{QStringLiteral("name"), playerDisplayName(player.serviceName)},
                                {QStringLiteral("service"), player.serviceName}});
    }
    if (!m_selector->manualService().isEmpty() && !manualPresent)
        list.append(QVariantMap{
            {QStringLiteral("name"), playerDisplayName(m_selector->manualService()) + QStringLiteral("（等待连接）")},
            {QStringLiteral("service"), m_selector->manualService()}});
    return list;
}
int AppFacade::selectedPlayerIndex() const {
    const auto choices = players();
    for (int i = 0; i < choices.size(); ++i)
        if (choices[i].toMap().value(QStringLiteral("service")).toString() == m_selector->manualService())
            return i;
    return 0;
}
QVariantList AppFacade::candidates() const {
    QVariantList list;
    for (const auto &candidate : m_controller->candidates()) {
        list.append(QVariantMap{{QStringLiteral("title"), candidate.metadata.title},
                                {QStringLiteral("artists"), candidate.metadata.artists.join(QStringLiteral(" / "))},
                                {QStringLiteral("album"), candidate.metadata.album.value_or(QString())},
                                {QStringLiteral("source"), sourceName(candidate.source)},
                                {QStringLiteral("duration"),
                                 candidate.metadata.durationMs
                                     ? QString::number(*candidate.metadata.durationMs / 1000) + QStringLiteral("s")
                                     : QString()}});
    }
    return list;
}
void AppFacade::selectPlayer(const QString &service) {
    if (!service.isEmpty() && !service.startsWith(QStringLiteral("org.mpris.MediaPlayer2."))) {
        // Windows SMTC services are opaque AUMIDs, so accept an existing session
        // instead of a fixed prefix; arbitrary strings stay rejected.
        const auto known = m_selector->players();
        const bool present = std::any_of(known.cbegin(), known.cend(),
                                         [&service](const auto &player) { return player.serviceName == service; });
        if (!present)
            return;
    }
    invalidateSeek();
    QSettings().setValue(QStringLiteral("player/manualService"), service);
    if (service.isEmpty())
        m_selector->selectAutomatic();
    else
        m_selector->selectManual(service);
}
void AppFacade::setOverlayTwoLines(bool value) {
    setOverlayMode(value ? CurrentAndNext : SingleLine);
}
void AppFacade::setOverlayMode(OverlayMode value) {
    if (value < SingleLine || value > OriginalAndTranslation || value == m_overlayMode)
        return;
    m_overlayMode = value;
    QSettings().setValue(QStringLiteral("view/overlayMode"), static_cast<int>(value));
    tick(false, true, false);
    emit styleChanged();
}
void AppFacade::setAdvanceMs(int value) {
    m_controller->setAdvance(value);
}
void AppFacade::importLrc(const QUrl &url) {
    if (url.isLocalFile()) {
        invalidateSeek();
        m_controller->importFile(url.toLocalFile());
    }
}
QStringList AppFacade::fontFamilies() const {
    return QFontDatabase::families();
}
void AppFacade::resetArtworkPalette() {
    m_artworkGrab.reset();
    m_artworkSampled = false;
    m_palette.reset(artwork());
    emit artworkPaletteChanged();
}
void AppFacade::sampleArtwork(QQuickItem *item) {
    if (!item || artwork().isEmpty() || m_artworkSampled || m_artworkGrab || !item->isVisible() || !item->window() ||
        !item->window()->isVisible())
        return;
    // Only a current undecorated Image is eligible; an old ready image must not
    // seed the new track before its source binding catches up.
    if (item->property("source").toUrl() != artwork())
        return;
    const QUrl source = artwork();
    const quint64 generation = m_palette.generation();
    m_artworkGrab = item->grabToImage(QSize(48, 48));
    if (!m_artworkGrab)
        return;
    const QWeakPointer<QQuickItemGrabResult> weak = m_artworkGrab;
    connect(m_artworkGrab.get(), &QQuickItemGrabResult::ready, this, [this, weak, source, generation] {
        const auto grab = weak.toStrongRef();
        if (!grab)
            return;
        if (m_palette.accept(source, generation, grab->image())) {
            // A capture invalidated while hidden may be retried on the next
            // visible/ready event; no timer continuously samples artwork.
            m_artworkSampled = !grab->image().isNull();
            emit artworkPaletteChanged();
        }
        if (m_artworkGrab == grab)
            m_artworkGrab.reset();
    });
}
bool AppFacade::overlayAvailable() const {
    return m_overlay && m_overlay->available();
}
bool AppFacade::overlayEnabled() const {
    return m_overlay && m_overlay->enabled();
}
void AppFacade::setOverlayEnabled(bool value) {
    if (m_overlay)
        m_overlay->setEnabled(value);
}
bool AppFacade::clickThrough() const {
    return m_overlay && m_overlay->clickThrough();
}
void AppFacade::setClickThrough(bool value) {
    if (m_overlay)
        m_overlay->setClickThrough(value);
}
int AppFacade::overlayX() const {
    return m_overlay ? m_overlay->xMargin() : 0;
}
int AppFacade::overlayY() const {
    return m_overlay ? m_overlay->yMargin() : 0;
}
void AppFacade::moveOverlay(int x, int y) {
    if (m_overlay)
        m_overlay->setPlacement(x, y);
}
void AppFacade::beginOverlayDrag(qreal x, qreal y) {
    if (m_overlay)
        m_overlay->beginDrag(QPointF(x, y));
}
void AppFacade::updateOverlayDrag(qreal x, qreal y) {
    if (m_overlay)
        m_overlay->updateDrag(QPointF(x, y));
}
void AppFacade::endOverlayDrag() {
    if (m_overlay)
        m_overlay->endDrag();
}
QStringList AppFacade::screens() const {
    return m_overlay ? m_overlay->screens() : QStringList();
}
QString AppFacade::screenName() const {
    return m_overlay ? m_overlay->screenName() : QString();
}
void AppFacade::setScreenName(const QString &name) {
    if (m_overlay)
        m_overlay->setScreenName(name);
}
QString AppFacade::overlayError() const {
    return m_overlay ? m_overlay->error() : QString();
}
void AppFacade::diagnostic() {
    PlayerSnapshot sample;
    sample.serviceName = QStringLiteral("org.mpris.MediaPlayer2.diagnostic");
    sample.uniqueOwner = QStringLiteral(":diagnostic");
    sample.connectionGeneration = sample.trackEpoch = 1;
    sample.metadata.title = QStringLiteral("窗口与同步诊断");
    sample.metadata.artists = {QStringLiteral("Synthetic fixture")};
    sample.metadata.durationMs = 60000;
    sample.state =
        qEnvironmentVariableIntValue("LYRIC_LINUX_DIAGNOSTIC_PAUSED") ? PlaybackState::Paused : PlaybackState::Playing;
    sample.positionMs = 0;
    setSnapshot(sample, true);
    m_controller->importDocument(LyricParser::parse(
        QStringLiteral("[00:00.00]桌面歌词诊断 / Desktop "
                       "lyrics\n[00:04.00]正常窗口与悬浮层共用时间轴\n[00:08.00]恢复控制位于主窗口\n[00:12.00]Pause, "
                       "seek and rate are tested separately"),
        QStringLiteral(
            "[00:00.00]Synthetic text only\n[00:04.00]One shared timeline\n[00:08.00]Controls remain accessible")));
}
} // namespace Lyrics
