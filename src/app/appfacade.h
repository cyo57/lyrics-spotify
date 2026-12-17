#pragma once
#include "artworkpalette.h"
#include "lyrics/lyricscontroller.h"
#include "lyricstyle.h"
#include "media/playbackclock.h"
#include "media/playerselector.h"
#include <QAbstractListModel>
#include <QColor>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace Lyrics {
class OverlayController;
class LyricListModel : public QAbstractListModel {
    Q_OBJECT
  public:
    enum Role { Original = Qt::UserRole + 1, Translation, StartMs, DocumentToken };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setDocument(const LyricDocument &document);
    QString documentToken() const {
        return QString::number(m_generation);
    }

  private:
    QVector<LyricLineGroup> m_lines;
    quint64 m_generation = 0;
};

class AppFacade : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the application")
    Q_PROPERTY(QString title READ title NOTIFY playerChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY playerChanged)
    Q_PROPERTY(QUrl artwork READ artwork NOTIFY playerChanged)
    Q_PROPERTY(bool playerAvailable READ playerAvailable NOTIFY playerChanged)
    Q_PROPERTY(bool previewing READ previewing NOTIFY playerChanged)
    Q_PROPERTY(QString playerNotice READ playerNotice NOTIFY playerNoticeChanged)
    Q_PROPERTY(QString status READ status NOTIFY stateChanged)
    Q_PROPERTY(QString persistenceStatus READ persistenceStatus NOTIFY stateChanged)
    Q_PROPERTY(QString syncStatus READ syncStatus NOTIFY displayChanged)
    Q_PROPERTY(QVariantList players READ players NOTIFY playerChanged)
    Q_PROPERTY(bool playbackPlaying READ playbackPlaying NOTIFY transportChanged)
    Q_PROPERTY(bool canPlayPause READ canPlayPause NOTIFY transportChanged)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY transportChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY transportChanged)
    Q_PROPERTY(bool transportPending READ transportPending NOTIFY transportChanged)
    Q_PROPERTY(QString transportStatus READ transportStatus NOTIFY transportChanged)
    Q_PROPERTY(QString transportHint READ transportHint NOTIFY transportChanged)
    Q_PROPERTY(bool showPlaybackControls READ showPlaybackControls WRITE setShowPlaybackControls NOTIFY
                   playbackControlsChanged)
    Q_PROPERTY(int selectedPlayerIndex READ selectedPlayerIndex NOTIFY playerChanged)
    Q_PROPERTY(QVariantList candidates READ candidates NOTIFY stateChanged)
    Q_PROPERTY(QAbstractItemModel *lyrics READ lyrics CONSTANT)
    Q_PROPERTY(QString plainText READ plainText NOTIFY stateChanged)
    Q_PROPERTY(bool canSeek READ canSeek NOTIFY seekChanged)
    Q_PROPERTY(QString seekHint READ seekHint NOTIFY seekChanged)
    Q_PROPERTY(QString seekStatus READ seekStatus NOTIFY seekChanged)
    Q_PROPERTY(int activeLine READ activeLine NOTIFY displayChanged)
    Q_PROPERTY(QString activeOriginal READ activeOriginal NOTIFY displayChanged)
    Q_PROPERTY(QString nextOriginal READ nextOriginal NOTIFY displayChanged)
    Q_PROPERTY(QString activeTranslation READ activeTranslation NOTIFY displayChanged)
    Q_PROPERTY(QString desktopCurrentText READ desktopCurrentText NOTIFY desktopPresentationChanged)
    Q_PROPERTY(QString desktopSecondText READ desktopSecondText NOTIFY desktopPresentationChanged)
    Q_PROPERTY(int desktopCurrentGroup READ desktopCurrentGroup NOTIFY desktopPresentationChanged)
    Q_PROPERTY(int desktopPreviewGroup READ desktopPreviewGroup NOTIFY desktopPresentationChanged)
    Q_PROPERTY(QString desktopGeneration READ desktopGeneration NOTIFY desktopPresentationChanged)
    Q_PROPERTY(bool desktopOriginalRows READ desktopOriginalRows NOTIFY desktopPresentationChanged)
    Q_PROPERTY(bool desktopRetained READ desktopRetained NOTIFY desktopPresentationChanged)
    Q_PROPERTY(bool desktopDimmed READ desktopDimmed NOTIFY desktopPresentationChanged)
    Q_PROPERTY(qreal desktopRevealProgress READ desktopRevealProgress NOTIFY desktopRevealChanged)
    Q_PROPERTY(qint64 desktopRevealDurationMs READ desktopRevealDurationMs NOTIFY desktopRevealChanged)
    Q_PROPERTY(bool desktopRevealPlaying READ desktopRevealPlaying NOTIFY desktopRevealChanged)
    Q_PROPERTY(qreal desktopRevealRate READ desktopRevealRate NOTIFY desktopRevealChanged)
    Q_PROPERTY(bool overlayTwoLines READ overlayTwoLines WRITE setOverlayTwoLines NOTIFY styleChanged)
    Q_PROPERTY(OverlayMode overlayMode READ overlayMode WRITE setOverlayMode NOTIFY styleChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(int advanceMs READ advanceMs WRITE setAdvanceMs NOTIFY advanceChanged)
    Q_PROPERTY(Lyrics::LyricStyle *windowStyle READ windowStyle CONSTANT)
    Q_PROPERTY(Lyrics::LyricStyle *desktopStyle READ desktopStyle CONSTANT)
    Q_PROPERTY(QStringList fontFamilies READ fontFamilies NOTIFY fontFamiliesChanged)
    Q_PROPERTY(QColor artworkColor READ artworkColor NOTIFY artworkPaletteChanged)
    Q_PROPERTY(QColor artworkSecondaryColor READ artworkSecondaryColor NOTIFY artworkPaletteChanged)
    Q_PROPERTY(bool overlayAvailable READ overlayAvailable NOTIFY overlayChanged)
    Q_PROPERTY(bool overlayEnabled READ overlayEnabled WRITE setOverlayEnabled NOTIFY overlayChanged)
    Q_PROPERTY(bool clickThrough READ clickThrough WRITE setClickThrough NOTIFY overlayChanged)
    Q_PROPERTY(int overlayX READ overlayX NOTIFY overlayChanged)
    Q_PROPERTY(int overlayY READ overlayY NOTIFY overlayChanged)
    Q_PROPERTY(QStringList screens READ screens NOTIFY overlayChanged)
    Q_PROPERTY(QString screenName READ screenName WRITE setScreenName NOTIFY overlayChanged)
    Q_PROPERTY(QString overlayError READ overlayError NOTIFY overlayChanged)
  public:
    enum OverlayMode { SingleLine, CurrentAndNext, OriginalAndTranslation };
    Q_ENUM(OverlayMode)
    AppFacade(PlayerSelector *selector, LyricsController *controller, QObject *parent = nullptr);
    void attachOverlay(OverlayController *overlay);
    void setSnapshot(const PlayerSnapshot &snapshot, bool calibrated);
    void diagnostic();
    bool playbackPlaying() const {
        return m_snapshot.state == PlaybackState::Playing;
    }
    bool canPlayPause() const {
        return supportsTransport(m_snapshot, playbackPlaying() ? TransportAction::Pause : TransportAction::Play);
    }
    bool canGoPrevious() const {
        return supportsTransport(m_snapshot, TransportAction::Previous);
    }
    bool canGoNext() const {
        return supportsTransport(m_snapshot, TransportAction::Next);
    }
    bool transportPending() const {
        return m_pendingTransport.has_value();
    }
    QString transportStatus() const {
        return m_transportStatus;
    }
    QString transportHint() const;
    bool showPlaybackControls() const {
        return m_showPlaybackControls;
    }
    void setShowPlaybackControls(bool visible);
    Q_INVOKABLE void previousTrack() {
        requestTransport(TransportAction::Previous);
    }
    Q_INVOKABLE void togglePlayback() {
        requestTransport(playbackPlaying() ? TransportAction::Pause : TransportAction::Play);
    }
    Q_INVOKABLE void nextTrack() {
        requestTransport(TransportAction::Next);
    }
    void completeTransport(const Lyrics::TransportRequest &request, bool success, const QString &message);
    void invalidateSynchronization();
    QString title() const {
        return m_controller->displayMetadata().title;
    }
    QString artist() const {
        return m_controller->displayMetadata().artists.join(QStringLiteral(" / "));
    }
    QUrl artwork() const {
        return m_controller->displayMetadata().artUrl;
    }
    bool playerAvailable() const {
        return hasLiveTrack(m_snapshot) && !m_controller->previewing();
    }
    bool previewing() const {
        return m_controller->previewing();
    }
    QString playerNotice() const;
    QString status() const {
        return m_controller->status();
    }
    QString persistenceStatus() const {
        if (!m_controlsPersistenceError.isEmpty())
            return m_controlsPersistenceError;
        if (!m_windowStyle.persistenceError().isEmpty())
            return m_windowStyle.persistenceError();
        if (!m_desktopStyle.persistenceError().isEmpty())
            return m_desktopStyle.persistenceError();
        return m_controller->persistenceStatus();
    }
    QString syncStatus() const;
    QVariantList players() const;
    int selectedPlayerIndex() const;
    QVariantList candidates() const;
    QAbstractItemModel *lyrics() {
        return &m_model;
    }
    QString plainText() const {
        return m_controller->document().plainText;
    }
    bool canSeek() const;
    QString seekHint() const;
    QString seekStatus() const {
        return m_seekStatus;
    }
    void completeSeek(const SeekRequest &request, bool success, const QString &message);
    int activeLine() const {
        return m_activeLine;
    }
    QString activeOriginal() const;
    QString nextOriginal() const;
    QString activeTranslation() const;
    QString desktopCurrentText() const {
        return m_desktop.currentText;
    }
    QString desktopSecondText() const {
        return m_desktop.secondText;
    }
    int desktopCurrentGroup() const {
        return m_desktop.currentGroup;
    }
    int desktopPreviewGroup() const {
        return m_desktop.previewGroup;
    }
    QString desktopGeneration() const {
        return QString::number(m_desktop.generation);
    }
    bool desktopOriginalRows() const {
        return m_desktop.originalRows;
    }
    bool desktopRetained() const {
        return m_desktop.retained;
    }
    bool desktopDimmed() const {
        return m_desktop.dimmed;
    }
    qreal desktopRevealProgress() const {
        return m_reveal.progress;
    }
    qint64 desktopRevealDurationMs() const {
        return m_reveal.durationMs;
    }
    bool desktopRevealPlaying() const {
        return m_reveal.playing;
    }
    qreal desktopRevealRate() const {
        return m_reveal.rate;
    }
    bool overlayTwoLines() const {
        return m_overlayMode != SingleLine;
    }
    void setOverlayTwoLines(bool value);
    OverlayMode overlayMode() const {
        return m_overlayMode;
    }
    void setOverlayMode(OverlayMode value);
    qint64 position() const {
        return m_clock.positionMs().value_or(-1);
    }
    int advanceMs() const {
        return m_controller->advanceMs();
    }
    void setAdvanceMs(int value);
    LyricStyle *windowStyle() {
        return &m_windowStyle;
    }
    LyricStyle *desktopStyle() {
        return &m_desktopStyle;
    }
    QStringList fontFamilies() const;
    QColor artworkColor() const {
        return m_palette.primary();
    }
    QColor artworkSecondaryColor() const {
        return m_palette.secondary();
    }
    Q_INVOKABLE void sampleArtwork(QQuickItem *item);
    Q_INVOKABLE void resetArtworkPalette();
    bool overlayAvailable() const;
    bool overlayEnabled() const;
    void setOverlayEnabled(bool value);
    bool clickThrough() const;
    void setClickThrough(bool value);
    int overlayX() const;
    int overlayY() const;
    QStringList screens() const;
    QString screenName() const;
    void setScreenName(const QString &name);
    QString overlayError() const;
    Q_INVOKABLE void selectPlayer(const QString &service);
    Q_INVOKABLE void search(const QString &keyword) {
        invalidateSeek();
        m_controller->manualSearch(keyword);
    }
    Q_INVOKABLE void retry() {
        invalidateSeek();
        m_controller->retry();
    }
    Q_INVOKABLE void chooseCandidate(int index) {
        invalidateSeek();
        m_controller->chooseCandidate(index);
    }
    Q_INVOKABLE void moveOverlay(int x, int y);
    Q_INVOKABLE void beginOverlayDrag(qreal x, qreal y);
    Q_INVOKABLE void updateOverlayDrag(qreal x, qreal y);
    Q_INVOKABLE void endOverlayDrag();
    Q_INVOKABLE void requestOverlayLock();
    Q_INVOKABLE void importLrc(const QUrl &url);
    Q_INVOKABLE void seekLyric(int row, const QString &documentToken);
    Q_INVOKABLE void resetBinding() {
        invalidateSeek();
        m_controller->resetBinding();
    }
    Q_INVOKABLE void clearCache() {
        m_controller->clearCache();
    }
  signals:
    void playerChanged();
    void playerNoticeChanged();
    void transportChanged();
    void playbackControlsChanged();
    void transportRequested(const Lyrics::TransportRequest &request);
    void fontFamiliesChanged();
    void artworkPaletteChanged();
    void stateChanged();
    void displayChanged();
    void desktopPresentationChanged();
    void desktopRevealChanged();
    void windowPresentationChanged(bool continuousProgress);
    // One atomic presentation event; false also cancels handoffs when identical text is reloaded.
    void overlayPresentationChanged(bool adjacentProgress);
    void styleChanged();
    void overlayChanged();
    void positionChanged();
    void advanceChanged();
    void recalibrationRequested();
    void seekRequested(const Lyrics::SeekRequest &request);
    void seekChanged();
    void seekSucceeded();

  private:
    struct DesktopPresentation {
        QString currentText;
        QString secondText;
        int currentGroup = -1;
        int previewGroup = -1;
        quint64 generation = 0;
        bool originalRows = true;
        bool retained = false;
        bool dimmed = false;
        bool operator==(const DesktopPresentation &) const = default;
    };
    struct DesktopReveal {
        qreal progress = 0;
        qint64 durationMs = 0;
        bool playing = false;
        qreal rate = 1;
        bool operator==(const DesktopReveal &) const = default;
    };
    void rebuildDesktopOriginals();
    DesktopPresentation projectDesktop() const;
    DesktopReveal projectDesktopReveal(std::optional<qint64> position) const;
    void tick(bool permitAdjacentProgress = true, bool forcePresentation = false, bool notifyWindow = true);
    void updatePlayerNotice();
    void invalidateSeek();
    void requestTransport(TransportAction action);
    QUrl m_displayedArtwork;
    QString m_lastPlayerNotice;
    std::optional<TransportRequest> m_pendingTransport;
    quint64 m_nextTransportId = 0;
    quint64 m_transportSelectionRevision = 0;
    QString m_transportStatus;
    bool m_showPlaybackControls = true;
    QString m_controlsPersistenceError;
    PlayerSelector *m_selector;
    LyricsController *m_controller;
    OverlayController *m_overlay = nullptr;
    PlayerSnapshot m_snapshot;
    PlaybackClock m_clock;
    LyricListModel m_model;
    QTimer m_tick;
    int m_activeLine = -1;
    DesktopPresentation m_desktop;
    DesktopReveal m_reveal;
    QVector<QString> m_originals;
    QVector<int> m_previousOriginal;
    QVector<int> m_nextOriginal;
    OverlayMode m_overlayMode = CurrentAndNext;
    LyricStyle m_windowStyle{QStringLiteral("window"), this};
    LyricStyle m_desktopStyle{QStringLiteral("desktop"), this};
    ArtworkPalette m_palette;
    QSharedPointer<QQuickItemGrabResult> m_artworkGrab;
    bool m_artworkSampled = false;
    QString m_lastOriginal;
    QString m_lastNextOriginal;
    QString m_lastTranslation;
    QString m_lastSyncStatus;
    qint64 m_lastPosition = -1;
    struct PendingSeek {
        SeekRequest request;
        QString documentToken;
        int advanceMs = 0;
    };
    std::optional<PendingSeek> m_pendingSeek;
    quint64 m_nextSeekId = 0;
    QString m_seekStatus;
};
} // namespace Lyrics
