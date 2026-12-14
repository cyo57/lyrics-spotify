#include "media/smtc/smtcmediasession.h"
#include <QSignalSpy>
#include <QTest>

// Guards the Windows backend's request fencing. These paths reject before any
// WinRT call, so they run without a media session on the machine.
class WinMediaTest final : public QObject {
    Q_OBJECT

  private slots:
    void rejectsStaleSeekRequests();
    void rejectsUnsupportedTransports();
    void acceptsMatchingTransportCapability();
};

namespace {
Lyrics::PlayerSnapshot snapshot() {
    Lyrics::PlayerSnapshot value;
    value.serviceName = QStringLiteral("Tencent.QQMusic_8wekyb3d8bbwe!QQMusic");
    value.uniqueOwner = value.serviceName + QStringLiteral("#1");
    value.connectionGeneration = 2;
    value.trackEpoch = 3;
    value.clockGeneration = 4;
    value.trackId = QStringLiteral("/org/lyriclinux/smtc/0123456789ab");
    value.state = Lyrics::PlaybackState::Playing;
    value.canControl = true;
    value.canSeek = true;
    value.canPlay = false;
    value.canPause = true;
    value.canGoPrevious = true;
    value.canGoNext = true;
    return value;
}
} // namespace

void WinMediaTest::rejectsStaleSeekRequests() {
    Lyrics::PlayerSelector selector;
    selector.upsert(snapshot(), true);
    Lyrics::SmtcMediaSession backend(&selector);
    QSignalSpy finished(&backend, &Lyrics::MediaSessionBackend::seekFinished);

    Lyrics::SeekRequest request;
    request.uniqueOwner = selector.selected()->uniqueOwner;
    request.connectionGeneration = 2;
    request.trackEpoch = 2; // stale
    request.clockGeneration = 4;
    request.requestId = 1;
    request.trackId = selector.selected()->trackId;
    request.positionMs = 42000;
    backend.seekTo(request);

    QCOMPARE(finished.count(), 1);
    const auto arguments = finished.takeFirst();
    QCOMPARE(arguments.at(0).value<Lyrics::SeekRequest>(), request);
    QCOMPARE(arguments.at(1).toBool(), false);
    QVERIFY(!arguments.at(2).toString().isEmpty());
}

void WinMediaTest::rejectsUnsupportedTransports() {
    Lyrics::PlayerSelector selector;
    selector.upsert(snapshot(), true);
    Lyrics::SmtcMediaSession backend(&selector);
    QSignalSpy finished(&backend, &Lyrics::MediaSessionBackend::transportFinished);

    Lyrics::TransportRequest request;
    request.uniqueOwner = selector.selected()->uniqueOwner;
    request.connectionGeneration = 2;
    request.selectionRevision = selector.selectionRevision();
    request.requestId = 1;
    request.action = Lyrics::TransportAction::Play; // snapshot only allows pause
    backend.sendTransport(request);

    QCOMPARE(finished.count(), 1);
    const auto arguments = finished.takeFirst();
    QCOMPARE(arguments.at(0).value<Lyrics::TransportRequest>(), request);
    QCOMPARE(arguments.at(1).toBool(), false);
}

void WinMediaTest::acceptsMatchingTransportCapability() {
    Lyrics::PlayerSelector selector;
    selector.upsert(snapshot(), true);
    Lyrics::SmtcMediaSession backend(&selector);
    QSignalSpy finished(&backend, &Lyrics::MediaSessionBackend::transportFinished);

    Lyrics::TransportRequest request;
    request.uniqueOwner = selector.selected()->uniqueOwner;
    request.connectionGeneration = 2;
    request.selectionRevision = selector.selectionRevision();
    request.requestId = 1;
    request.action = Lyrics::TransportAction::Pause;
    backend.sendTransport(request);

    // The request reaches the worker thread; without a live session it can only
    // fail there, but it must never be rejected by the local fencing check.
    QTRY_COMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(1).toBool(), false);
    QVERIFY(finished.at(0).at(2).toString().contains(QStringLiteral("播放器")));
}

QTEST_GUILESS_MAIN(WinMediaTest)
#include "test_winmedia.moc"
