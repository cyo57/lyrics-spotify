#include "media/mpris/mprisclient.h"
#include "media/playbackclock.h"
#include "media/timingpolicy.h"
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QSignalSpy>
#include <QTimer>
#include <QtTest>
#include <limits>

using namespace Lyrics;
namespace {
const QString objectPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString playerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");
class VirtualPlayer : public QDBusVirtualObject {
  public:
    QString title = QStringLiteral("Synthetic A");
    QString track = QStringLiteral("/track/a");
    QString state = QStringLiteral("Playing");
    qint64 positionUs = 1000000;
    double rate = 1;
    bool unknownPosition = false;
    bool delayedPosition = false;
    bool delayedAll = false;
    int failedAllRequests = 0;
    int allRequests = 0;
    bool canControl = true;
    bool canSeek = true;
    bool includeCapabilities = true;
    QStringList omittedCapabilities;
    bool delayedSeekReply = false;
    bool rejectSeek = false;
    bool ignoreSeek = false;
    bool sendSeeked = true;
    bool delayedSeeked = false;
    QVector<qint64> pendingSeeked;
    int playbackCommands = 0;
    bool acceptTransport = false;
    bool rejectTransport = false;
    bool delayedTransport = false;
    QStringList transportMethods;
    QVariantMap capabilityOverrides;
    struct PendingTransport {
        QDBusMessage call;
        QDBusConnection connection;
    };
    QVector<PendingTransport> pendingTransport;
    void flushTransport() {
        const auto requests = pendingTransport;
        pendingTransport.clear();
        for (const auto &request : requests)
            request.connection.send(request.call.createReply());
    }
    struct SeekCall {
        QDBusMessage call;
        QDBusConnection connection;
        QString track;
        qint64 position;
    };
    QVector<SeekCall> seekCalls;
    QVector<SeekCall> pendingSeeks;
    struct Pending {
        QDBusMessage call;
        QDBusConnection connection;
        qint64 position;
    };
    QVector<Pending> pending;
    struct PendingAll {
        QDBusMessage call;
        QDBusConnection connection;
        QVariantMap properties;
    };
    QVector<PendingAll> pendingAll;
    QString introspect(const QString &) const override {
        return QStringLiteral("<interface name=\"org.mpris.MediaPlayer2.Player\"><signal name=\"Seeked\"><arg "
                              "type=\"x\"/></signal></interface>");
    }
    QVariantMap metadata() const {
        QVariantMap result{{QStringLiteral("xesam:title"), title},
                           {QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Synthetic Artist")}},
                           {QStringLiteral("mpris:length"), QVariant::fromValue<qlonglong>(200000000)}};
        if (!track.isEmpty())
            result.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(track)));
        return result;
    }
    QVariantMap properties() const {
        QVariantMap result{{QStringLiteral("Metadata"), metadata()},
                           {QStringLiteral("PlaybackStatus"), state},
                           {QStringLiteral("Rate"), rate}};
        if (includeCapabilities) {
            result.insert(QStringLiteral("CanControl"), canControl);
            result.insert(QStringLiteral("CanSeek"), canSeek);
            for (const auto &key : {"CanPlay", "CanPause", "CanGoPrevious", "CanGoNext"})
                result.insert(QString::fromLatin1(key), true);
        }
        for (auto it = capabilityOverrides.cbegin(); it != capabilityOverrides.cend(); ++it)
            result.insert(it.key(), it.value());
        for (const auto &capability : omittedCapabilities)
            result.remove(capability);
        return result;
    }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        if (message.interface() == playerInterface) {
            if (message.member() != QStringLiteral("SetPosition")) {
                ++playbackCommands;
                transportMethods.append(message.member());
                if (acceptTransport && !rejectTransport) {
                    if (delayedTransport)
                        pendingTransport.append({message, connection});
                    else
                        connection.send(message.createReply());
                    return true;
                }
                connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.NotSupported"),
                                                         QStringLiteral("Only SetPosition is supported")));
                return true;
            }
            const auto args = message.arguments();
            const SeekCall request{message, connection, args.value(0).value<QDBusObjectPath>().path(),
                                   args.value(1).toLongLong()};
            seekCalls.append(request);
            if (rejectSeek) {
                connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"),
                                                         QStringLiteral("Seek rejected")));
                return true;
            }
            if (!ignoreSeek && request.track == track) {
                positionUs = request.position;
                if (sendSeeked) {
                    if (delayedSeeked)
                        pendingSeeked.append(positionUs);
                    else
                        seek(connection, positionUs);
                }
            }
            if (delayedSeekReply)
                pendingSeeks.append(request);
            else
                connection.send(message.createReply());
            return true;
        }
        if (message.member() == QStringLiteral("GetAll")) {
            ++allRequests;
            if (failedAllRequests > 0) {
                --failedAllRequests;
                connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"),
                                                         QStringLiteral("Player still initializing")));
            } else if (delayedAll)
                pendingAll.append({message, connection, properties()});
            else
                connection.send(message.createReply(QVariant::fromValue(properties())));
            return true;
        }
        if (message.member() == QStringLiteral("Get")) {
            if (unknownPosition)
                connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty"),
                                                         QStringLiteral("Position unavailable")));
            else if (delayedPosition)
                pending.append({message, connection, positionUs});
            else
                connection.send(
                    message.createReply(QVariant::fromValue(QDBusVariant(QVariant::fromValue<qlonglong>(positionUs)))));
            return true;
        }
        return false;
    }
    void flushSeek(int index = 0) {
        const auto request = pendingSeeks.takeAt(index);
        request.connection.send(request.call.createReply());
    }
    void flush() {
        const auto requests = pending;
        pending.clear();
        for (const auto &request : requests)
            request.connection.send(request.call.createReply(
                QVariant::fromValue(QDBusVariant(QVariant::fromValue<qlonglong>(request.position)))));
    }
    void flushAll() {
        const auto requests = pendingAll;
        pendingAll.clear();
        for (const auto &request : requests)
            request.connection.send(request.call.createReply(QVariant::fromValue(request.properties)));
    }
    void changed(const QDBusConnection &bus, QVariantMap changed, QStringList invalidated = {}) {
        auto message = QDBusMessage::createSignal(objectPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
        message << playerInterface << changed << invalidated;
        bus.send(message);
    }
    void seek(const QDBusConnection &bus, qint64 position) {
        positionUs = position;
        auto message = QDBusMessage::createSignal(objectPath, playerInterface, QStringLiteral("Seeked"));
        message << QVariant::fromValue<qlonglong>(position);
        bus.send(message);
    }
};
} // namespace

SeekRequest requestFor(const PlayerSnapshot &snapshot, qint64 positionMs, quint64 requestId = 1) {
    return {snapshot.uniqueOwner,
            snapshot.connectionGeneration,
            snapshot.trackEpoch,
            snapshot.clockGeneration,
            requestId,
            snapshot.trackId,
            positionMs};
}

class MprisTests : public QObject {
    Q_OBJECT
  private slots:
    void localAudioWithoutTitle() {
        const QString name = QStringLiteral("local-audio");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        const auto url = QUrl::fromLocalFile(QStringLiteral("/Music/歌手-歌名-和声伴奏-1key.mp3"));
        QVariantMap metadata{{QStringLiteral("xesam:url"), QString::fromLatin1(url.toEncoded())},
                             {QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(fake.track))},
                             {QStringLiteral("mpris:length"), qlonglong(282175556)}};
        fake.capabilityOverrides.insert(QStringLiteral("Metadata"), metadata);
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.vlc"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        const auto &snapshot = connection.snapshot();
        QVERIFY(hasLiveTrack(snapshot));
        QCOMPARE(snapshot.metadata.title, QStringLiteral("歌名"));
        QCOMPARE(snapshot.metadata.artists, QStringList{QStringLiteral("歌手")});
        QCOMPARE(snapshot.metadata.sourceUrl, url);
        QCOMPARE(snapshot.metadata.durationMs.value(), 282175);
        QCOMPARE(snapshot.trackId, fake.track);

        const auto update = [&] { fake.changed(bus, {{QStringLiteral("Metadata"), metadata}}); };
        metadata.insert(QStringLiteral("xesam:title"), QStringLiteral("Tagged title"));
        update();
        QTRY_COMPARE(snapshot.metadata.title, QStringLiteral("Tagged title"));
        QVERIFY(snapshot.metadata.artists.isEmpty());

        metadata.insert(QStringLiteral("xesam:title"), QStringLiteral("  "));
        metadata.insert(QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Tagged artist")});
        metadata.insert(QStringLiteral("xesam:url"), QStringLiteral("file:///Music/Part.2-A.flac"));
        update();
        QTRY_COMPARE(snapshot.metadata.title, QStringLiteral("Part.2-A"));
        QCOMPARE(snapshot.metadata.artists, QStringList{QStringLiteral("Tagged artist")});

        metadata.remove(QStringLiteral("xesam:artist"));
        metadata.insert(QStringLiteral("xesam:url"), QStringLiteral("https://example.org/private.mp3"));
        update();
        QTRY_COMPARE(snapshot.metadata.sourceUrl.scheme(), QStringLiteral("https"));
        QVERIFY(!hasLiveTrack(snapshot));
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void seekWithoutPlayerRejectsWithTypedRequest() {
        PlayerSelector selector;
        MprisClient client(&selector);
        QSignalSpy finished(&client, &MprisClient::seekFinished);
        const SeekRequest request{QStringLiteral(":absent-player"), 1, 1, 1, 1, QStringLiteral("/track/a"), 15000};
        client.seekTo(request);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.first().first().value<SeekRequest>(), request);
        QVERIFY(!finished.first().at(1).toBool());
        QVERIFY(!finished.first().at(2).toString().isEmpty());
        QSignalSpy transport(&client, &MprisClient::transportFinished);
        client.sendTransport({QStringLiteral(":absent-player"), 1, 0, 1, TransportAction::Play});
        QCOMPARE(transport.size(), 1);
        QVERIFY(!transport.first().at(1).toBool());
    }
    void transportCapabilitiesAreStrictAndInvalidateImmediately() {
        const QString name = QStringLiteral("transport-capabilities");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.acceptTransport = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.transport"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().canPlay && connection.snapshot().canPause &&
                    connection.snapshot().canGoNext && connection.snapshot().canGoPrevious);
        const QList<QPair<QString, TransportAction>> actions{
            {QStringLiteral("CanPlay"), TransportAction::Play},
            {QStringLiteral("CanPause"), TransportAction::Pause},
            {QStringLiteral("CanGoPrevious"), TransportAction::Previous},
            {QStringLiteral("CanGoNext"), TransportAction::Next}};
        quint64 id = 0;
        for (const auto &[key, action] : actions) {
            fake.changed(bus, {{QStringLiteral("Rate"), 1.2}});
            QTRY_COMPARE(connection.snapshot().rate, 1.2);
            QVERIFY(supportsTransport(connection.snapshot(), action));
            fake.delayedAll = true;
            fake.changed(bus, {}, {key});
            QTRY_VERIFY(!supportsTransport(connection.snapshot(), action));
            QTRY_VERIFY(!fake.pendingAll.isEmpty());
            connection.sendTransport({bus.baseService(), 1, 1, ++id, action});
            QTest::qWait(10);
            QCOMPARE(fake.playbackCommands, 0);
            fake.delayedAll = false;
            fake.flushAll();
            QTRY_VERIFY(supportsTransport(connection.snapshot(), action));
            fake.changed(bus, {{key, QStringLiteral("true")}});
            QTRY_VERIFY(!supportsTransport(connection.snapshot(), action));
            fake.changed(bus, {{key, true}});
            QTRY_VERIFY(supportsTransport(connection.snapshot(), action));
            fake.omittedCapabilities = {key};
            fake.changed(bus, {}, {QStringLiteral("Volume")});
            QTRY_VERIFY(!supportsTransport(connection.snapshot(), action));
            fake.omittedCapabilities.clear();
            fake.changed(bus, {}, {QStringLiteral("Volume")});
            QTRY_VERIFY(supportsTransport(connection.snapshot(), action));
        }
        fake.changed(bus, {{QStringLiteral("CanControl"), false}});
        QTRY_VERIFY(!connection.snapshot().canControl);
        for (const auto &[key, action] : actions) {
            Q_UNUSED(key);
            connection.sendTransport({bus.baseService(), 1, 1, ++id, action});
        }
        QTest::qWait(30);
        QCOMPARE(fake.playbackCommands, 0);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void transportUsesExplicitMethodsAndOnlyObservedState() {
        const QString name = QStringLiteral("transport-methods");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.state = QStringLiteral("Paused");
        fake.acceptTransport = true;
        fake.delayedTransport = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.transport"),
                                   bus.baseService(), 1);
        QSignalSpy finished(&connection, &MprisConnection::transportFinished);
        connection.start();
        QTRY_VERIFY(connection.snapshot().canPlay);
        connection.sendTransport({bus.baseService(), 1, 1, 1, TransportAction::Play});
        QTRY_COMPARE(fake.transportMethods, QStringList{QStringLiteral("Play")});
        QCOMPARE(connection.snapshot().state, PlaybackState::Paused);
        connection.sendTransport({bus.baseService(), 1, 1, 2, TransportAction::Next});
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.last().at(1).toBool());
        QCOMPARE(fake.transportMethods.size(), 1);
        // No PropertiesChanged signal: post-acknowledgement GetAll must discover the new state.
        fake.state = QStringLiteral("Playing");
        fake.flushTransport();
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(finished.last().at(1).toBool());
        QTRY_COMPARE(connection.snapshot().state, PlaybackState::Playing);
        quint64 id = 2;
        for (auto action : {TransportAction::Pause, TransportAction::Previous, TransportAction::Next}) {
            connection.sendTransport({bus.baseService(), 1, 1, ++id, action});
            QTRY_VERIFY(!fake.pendingTransport.isEmpty());
            if (action == TransportAction::Next) {
                fake.track = QStringLiteral("/track/next");
                fake.title = QStringLiteral("Synthetic next");
                fake.changed(bus, {{QStringLiteral("Metadata"), fake.metadata()}});
                QTRY_COMPARE(connection.snapshot().trackId, fake.track);
            }
            const int before = finished.size();
            fake.flushTransport();
            QTRY_COMPARE(finished.size(), before + 1);
            QVERIFY(finished.last().at(1).toBool());
        }
        QCOMPARE(fake.transportMethods, QStringList({QStringLiteral("Play"), QStringLiteral("Pause"),
                                                     QStringLiteral("Previous"), QStringLiteral("Next")}));
        QCOMPARE(connection.snapshot().state, PlaybackState::Playing); // Ack of Pause alone changes nothing.
        fake.rejectTransport = true;
        connection.sendTransport({bus.baseService(), 1, 1, ++id, TransportAction::Pause});
        QTRY_COMPARE(finished.size(), 6);
        QVERIFY(!finished.last().at(1).toBool());
        fake.rejectTransport = false;
        connection.sendTransport({bus.baseService(), 1, 1, ++id, TransportAction::Pause});
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 7, TimingPolicy::transportMethodTimeoutMs + 1200);
        QVERIFY(!finished.last().at(1).toBool());
        const int calls = fake.playbackCommands;
        fake.flushTransport();
        QTest::qWait(50);
        QCOMPARE(finished.size(), 7);
        QCOMPARE(fake.playbackCommands, calls); // No retry after an ambiguous timeout.
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void transportAcknowledgementRetiresOverlappingReads() {
        const QString name = QStringLiteral("transport-overlap");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.state = QStringLiteral("Paused");
        fake.acceptTransport = true;
        fake.delayedTransport = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.overlap"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        QCOMPARE(*connection.snapshot().positionMs, 1000);
        connection.sendTransport({bus.baseService(), 1, 1, 1, TransportAction::Play});
        QTRY_COMPARE(fake.pendingTransport.size(), 1);
        fake.positionUs = 4000000;
        fake.delayedPosition = true;
        connection.requestPosition(true); // Started AFTER invocation but BEFORE acknowledgement.
        QTRY_COMPARE(fake.pending.size(), 1);
        fake.delayedAll = true;
        fake.changed(bus, {}, {QStringLiteral("Volume")});
        QTRY_COMPARE(fake.pendingAll.size(), 1);
        QSignalSpy finished(&connection, &MprisConnection::transportFinished);
        fake.positionUs = 9000000;
        fake.flushTransport();
        QTRY_COMPARE(finished.size(), 1);
        // Keep the acknowledgement's GetAll delayed, proving the Position fence independently.
        fake.flush();
        QTRY_COMPARE(fake.pending.size(), 1); // The retired read schedules a fresh position sample.
        QCOMPARE(*connection.snapshot().positionMs, 1000);
        fake.delayedPosition = false;
        fake.flush();
        QTRY_COMPARE(*connection.snapshot().positionMs, 9000);
        fake.state = QStringLiteral("Playing");
        fake.delayedAll = false;
        fake.flushAll(); // Old Paused GetAll must be discarded and refreshed after acknowledgement.
        QTRY_COMPARE(connection.snapshot().state, PlaybackState::Playing);
        QCOMPARE(*connection.snapshot().positionMs, 9000);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void transportRoutesOnlyCurrentSelectionAndFencesAbaAndRestart() {
        auto aBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("transport-route-a"));
        auto bBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("transport-route-b"));
        const QString aName = QStringLiteral("org.mpris.MediaPlayer2.transportA");
        const QString bName = QStringLiteral("org.mpris.MediaPlayer2.transportB");
        VirtualPlayer a, b;
        a.state = b.state = QStringLiteral("Paused");
        a.acceptTransport = b.acceptTransport = true;
        a.delayedTransport = true;
        QVERIFY(aBus.registerVirtualObject(objectPath, &a));
        QVERIFY(bBus.registerVirtualObject(objectPath, &b));
        QVERIFY(aBus.registerService(aName));
        QVERIFY(bBus.registerService(bName));
        PlayerSelector selector;
        MprisClient client(&selector);
        QSignalSpy finished(&client, &MprisClient::transportFinished);
        client.start();
        QTRY_COMPARE(selector.players().size(), 2);
        selector.selectManual(aName);
        const auto first = *selector.selected();
        const TransportRequest old{first.uniqueOwner, first.connectionGeneration, selector.selectionRevision(), 1,
                                   TransportAction::Next};
        client.sendTransport(old);
        QTRY_COMPARE(a.transportMethods.size(), 1);
        selector.selectManual(bName);
        const quint64 bRevision = selector.selectionRevision();
        const auto other = *selector.selected();
        client.sendTransport({other.uniqueOwner, other.connectionGeneration, bRevision, 2, TransportAction::Play});
        QTRY_COMPARE(b.transportMethods, QStringList{QStringLiteral("Play")});
        QTRY_VERIFY(!finished.isEmpty());
        selector.selectManual(aName);
        QVERIFY(selector.selectionRevision() > bRevision);
        const int beforeStale = a.playbackCommands;
        client.sendTransport(old);
        QTest::qWait(20);
        QCOMPARE(a.playbackCommands, beforeStale);
        a.delayedTransport = false;
        client.sendTransport({first.uniqueOwner, first.connectionGeneration, selector.selectionRevision(), 3,
                              TransportAction::Previous});
        QTRY_COMPARE(a.transportMethods.size(), 2);
        QTRY_VERIFY(finished.last().first().value<TransportRequest>().requestId == 3);
        const int beforeLate = finished.size();
        a.flushTransport();
        QTest::qWait(30);
        QCOMPARE(finished.size(), beforeLate);
        const quint64 revision = selector.selectionRevision();
        a.changed(aBus, {{QStringLiteral("Rate"), 1.5}});
        QTRY_COMPARE(selector.selected()->rate, 1.5);
        QCOMPARE(selector.selectionRevision(), revision); // Position/rate/track updates are not selections.
        a.delayedTransport = true;
        client.sendTransport({first.uniqueOwner, first.connectionGeneration, revision, 4, TransportAction::Next});
        QTRY_COMPARE(a.pendingTransport.size(), 1);
        QVERIFY(aBus.unregisterService(aName));
        QTRY_VERIFY(!selector.selected());
        auto restartBus =
            QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("transport-route-restart"));
        VirtualPlayer restarted;
        restarted.acceptTransport = true;
        QVERIFY(restartBus.registerVirtualObject(objectPath, &restarted));
        QVERIFY(restartBus.registerService(aName));
        QTRY_VERIFY(selector.selected() && selector.selected()->uniqueOwner == restartBus.baseService());
        const auto current = *selector.selected();
        client.sendTransport({current.uniqueOwner, current.connectionGeneration, selector.selectionRevision(), 5,
                              TransportAction::Pause});
        QTRY_COMPARE(restarted.transportMethods, QStringList{QStringLiteral("Pause")});
        QTRY_VERIFY(finished.last().first().value<TransportRequest>().requestId == 5);
        const int afterRestart = finished.size();
        a.flushTransport();
        QTest::qWait(30);
        QCOMPARE(finished.size(), afterRestart);
        restartBus.unregisterService(aName);
        bBus.unregisterService(bName);
        aBus.unregisterObject(objectPath);
        bBus.unregisterObject(objectPath);
        restartBus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("transport-route-a"));
        QDBusConnection::disconnectFromBus(QStringLiteral("transport-route-b"));
        QDBusConnection::disconnectFromBus(QStringLiteral("transport-route-restart"));
    }
    void fullCapabilitySnapshotClearsOmissionsWhileDeltasPreserveValues_data() {
        QTest::addColumn<QStringList>("missing");
        QTest::newRow("control") << QStringList{QStringLiteral("CanControl")};
        QTest::newRow("seek") << QStringList{QStringLiteral("CanSeek")};
        QTest::newRow("both") << QStringList{QStringLiteral("CanControl"), QStringLiteral("CanSeek")};
    }
    void fullCapabilitySnapshotClearsOmissionsWhileDeltasPreserveValues() {
        QFETCH(QStringList, missing);
        const QString name = QStringLiteral("omitted-capabilities-") + missing.join(u'-');
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.state = QStringLiteral("Paused");
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().canControl && connection.snapshot().canSeek);
        // An unrelated local delta does not revoke explicitly advertised abilities.
        fake.rate = 1.5;
        fake.changed(bus, {{QStringLiteral("Rate"), fake.rate}});
        QTRY_COMPARE(connection.snapshot().rate, fake.rate);
        QVERIFY(connection.snapshot().canControl && connection.snapshot().canSeek);
        fake.omittedCapabilities = missing;
        fake.changed(bus, {}, {QStringLiteral("Volume")});
        QTRY_VERIFY(fake.allRequests >= 2);
        QTRY_COMPARE(connection.snapshot().canControl, !missing.contains(QStringLiteral("CanControl")));
        QTRY_COMPARE(connection.snapshot().canSeek, !missing.contains(QStringLiteral("CanSeek")));
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(1).toBool());
        QVERIFY(fake.seekCalls.isEmpty());
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void capabilitiesAreExplicitAndInvalidationDisablesSeeking() {
        const QString name = QStringLiteral("capability-fixture");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.includeCapabilities = false;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        QVERIFY(!connection.snapshot().canControl);
        QVERIFY(!connection.snapshot().canSeek);
        fake.changed(bus, {{QStringLiteral("CanControl"), true}, {QStringLiteral("CanSeek"), true}});
        QTRY_VERIFY(connection.snapshot().canControl && connection.snapshot().canSeek);
        fake.changed(bus, {{QStringLiteral("CanSeek"), QStringLiteral("true")}});
        QTRY_VERIFY(!connection.snapshot().canSeek);
        fake.changed(bus, {{QStringLiteral("CanSeek"), true}});
        QTRY_VERIFY(connection.snapshot().canSeek);
        fake.delayedAll = true;
        fake.changed(bus, {}, {QStringLiteral("CanControl"), QStringLiteral("CanSeek")});
        QTRY_VERIFY(!connection.snapshot().canControl && !connection.snapshot().canSeek);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(1).toBool());
        QVERIFY(fake.seekCalls.isEmpty());
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void seekRejectsUnsafeRequests_data() {
        QTest::addColumn<QString>("condition");
        for (const QString &condition :
             {QStringLiteral("control"), QStringLiteral("seek"), QStringLiteral("missing"), QStringLiteral("notrack"),
              QStringLiteral("path"), QStringLiteral("owner"), QStringLiteral("connection"), QStringLiteral("track"),
              QStringLiteral("clock"), QStringLiteral("request"), QStringLiteral("negative"),
              QStringLiteral("overflow")})
            QTest::newRow(qPrintable(condition)) << condition;
    }
    void seekRejectsUnsafeRequests() {
        QFETCH(QString, condition);
        const QString name = QStringLiteral("unsafe-seek-") + condition;
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        if (condition == QStringLiteral("control"))
            fake.canControl = false;
        if (condition == QStringLiteral("seek"))
            fake.canSeek = false;
        if (condition == QStringLiteral("missing"))
            fake.track.clear();
        if (condition == QStringLiteral("notrack"))
            fake.track = QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack");
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        auto request = requestFor(connection.snapshot(), 15000);
        if (condition == QStringLiteral("path")) {
            fake.track = QStringLiteral("/track/invalid-path");
            fake.changed(bus, {{QStringLiteral("Metadata"), QVariantMap{{QStringLiteral("mpris:trackid"), fake.track},
                                                                        {QStringLiteral("xesam:title"), fake.title}}}});
            QTRY_COMPARE(connection.snapshot().trackId, fake.track);
            request = requestFor(connection.snapshot(), 15000);
        } else if (condition == QStringLiteral("owner"))
            request.uniqueOwner += QStringLiteral(".stale");
        else if (condition == QStringLiteral("connection"))
            ++request.connectionGeneration;
        else if (condition == QStringLiteral("track"))
            ++request.trackEpoch;
        else if (condition == QStringLiteral("clock"))
            ++request.clockGeneration;
        else if (condition == QStringLiteral("request"))
            request.requestId = 0;
        else if (condition == QStringLiteral("negative"))
            request.positionMs = -1;
        else if (condition == QStringLiteral("overflow"))
            request.positionMs = std::numeric_limits<qint64>::max();
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(request);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.first().first().value<SeekRequest>(), request);
        QVERIFY(!finished.first().at(1).toBool());
        QVERIFY(!finished.first().at(2).toString().isEmpty());
        QTest::qWait(20);
        QVERIFY(fake.seekCalls.isEmpty());
        QCOMPARE(fake.playbackCommands, 0);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void setPositionPreservesPauseAndUsesTrackAndMicroseconds_data() {
        QTest::addColumn<qint64>("target");
        QTest::addColumn<qint64>("expected");
        QTest::addColumn<QString>("trackId");
        QTest::newRow("exact") << qint64(15345) << qint64(15345000) << QStringLiteral("/track/a");
        QTest::newRow("duration-clamp") << qint64(250000) << qint64(200000000) << QStringLiteral("/track/a");
        QTest::newRow("root-object-path") << qint64(15345) << qint64(15345000) << QStringLiteral("/");
        QTest::newRow("non-reserved-notrack") << qint64(15345) << qint64(15345000) << QStringLiteral("/foo/NoTrack");
    }
    void setPositionPreservesPauseAndUsesTrackAndMicroseconds() {
        QFETCH(qint64, target);
        QFETCH(qint64, expected);
        QFETCH(QString, trackId);
        const QString name = QStringLiteral("paused-position-fixture");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.track = trackId;
        fake.state = QStringLiteral("Paused");
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 4);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        const auto request = requestFor(connection.snapshot(), target);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(request);
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().at(1).toBool());
        QCOMPARE(fake.seekCalls.size(), 1);
        QCOMPARE(fake.seekCalls.first().track, request.trackId);
        QCOMPARE(fake.seekCalls.first().position, expected);
        QCOMPARE(connection.snapshot().positionMs.value(), expected / 1000);
        QVERIFY(connection.snapshot().state == PlaybackState::Paused);
        QCOMPARE(fake.state, QStringLiteral("Paused"));
        QCOMPARE(fake.playbackCommands, 0);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void seekedBeforeDelayedAcknowledgementNeedsBoth() {
        const QString name = QStringLiteral("seek-delayed-ack");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.delayedSeekReply = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QTRY_COMPARE(connection.snapshot().positionMs.value(), 15000);
        QCOMPARE(finished.size(), 0);
        QTRY_COMPARE(fake.pendingSeeks.size(), 1);
        fake.flushSeek();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().at(1).toBool());
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void missingSeekedUsesFreshCalibrationAndRejectsPreCommandRead() {
        const QString name = QStringLiteral("seek-fresh-read");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.sendSeeked = false;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        fake.delayedPosition = true;
        connection.requestPosition();
        QTRY_COMPARE(fake.pending.size(), 1);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QTRY_COMPARE(fake.seekCalls.size(), 1);
        QCOMPARE(finished.size(), 0);
        QCOMPARE(connection.snapshot().positionMs.value(), 1000);
        fake.delayedPosition = false;
        fake.flush();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().at(1).toBool());
        QCOMPARE(connection.snapshot().positionMs.value(), 15000);
        QVERIFY(connection.snapshot().positionSampleTimeMs);
        QVERIFY(connection.snapshot().positionUncertaintyMs);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void supersededSeekedCannotCancelOrConfirmTheNewestRequest() {
        const QString name = QStringLiteral("superseded-seeked");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.delayedSeekReply = true;
        fake.delayedSeeked = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QTRY_COMPARE(fake.pendingSeeks.size(), 1);
        connection.seekTo(requestFor(connection.snapshot(), 30000, 2));
        QTRY_COMPARE(fake.pendingSeeks.size(), 2);
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(1).toBool());
        fake.seek(bus, fake.pendingSeeked.first()); // Delayed signal for the superseded command.
        QTRY_COMPARE(connection.snapshot().positionMs.value(), 15000);
        fake.flushSeek();
        QTest::qWait(30);
        QCOMPARE(finished.size(), 1);
        fake.seek(bus, fake.pendingSeeked.last());
        QTRY_COMPARE(connection.snapshot().positionMs.value(), 30000);
        QCOMPARE(finished.size(), 1); // Current position alone still needs the current acknowledgement.
        fake.flushSeek();
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(finished.last().at(1).toBool());
        QCOMPARE(finished.last().first().value<SeekRequest>().requestId, quint64(2));
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void acknowledgedWithoutUsablePositionDoesNotClaimSuccess_data() {
        QTest::addColumn<bool>("unknown");
        QTest::newRow("ignored-command") << false;
        QTest::newRow("missing-position") << true;
    }
    void acknowledgedWithoutUsablePositionDoesNotClaimSuccess() {
        QFETCH(bool, unknown);
        const QString name = QStringLiteral("unconfirmed-seek");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.sendSeeked = false;
        fake.ignoreSeek = !unknown;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        fake.unknownPosition = unknown;
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QTRY_COMPARE(fake.seekCalls.size(), 1);
        QTest::qWait(100);
        QCOMPARE(finished.size(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, TimingPolicy::seekConfirmationTimeoutMs + 1000);
        QVERIFY(!finished.first().at(1).toBool());
        QVERIFY(!finished.first().at(2).toString().isEmpty());
        if (!unknown)
            QCOMPARE(connection.snapshot().positionMs.value(), 1000);
        else
            QVERIFY(!connection.snapshot().positionMs);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void rejectedAndTimedOutMethodsDoNotClaimSuccess_data() {
        QTest::addColumn<bool>("timeout");
        QTest::newRow("rejected") << false;
        QTest::newRow("timeout") << true;
    }
    void rejectedAndTimedOutMethodsDoNotClaimSuccess() {
        QFETCH(bool, timeout);
        const QString name = QStringLiteral("failed-seek-method");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.rejectSeek = !timeout;
        fake.delayedSeekReply = timeout;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        connection.seekTo(requestFor(connection.snapshot(), 15000));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, TimingPolicy::seekMethodTimeoutMs + 1000);
        QVERIFY(!finished.first().at(1).toBool());
        if (timeout) {
            fake.flushSeek();
            QTest::qWait(30);
            QCOMPARE(finished.size(), 1);
        }
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void delayedRepliesCannotConfirmChangedTrackOrNewRequest_data() {
        QTest::addColumn<QString>("change");
        QTest::newRow("track-aba") << QStringLiteral("track");
        QTest::newRow("request") << QStringLiteral("request");
        QTest::newRow("external-seek") << QStringLiteral("external");
    }
    void delayedRepliesCannotConfirmChangedTrackOrNewRequest() {
        QFETCH(QString, change);
        const QString name = QStringLiteral("stale-seek-reply");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.delayedSeekReply = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs);
        QSignalSpy finished(&connection, &MprisConnection::seekFinished);
        const auto first = requestFor(connection.snapshot(), 15000);
        connection.seekTo(first);
        QTRY_COMPARE(fake.pendingSeeks.size(), 1);
        QTRY_COMPARE(connection.snapshot().positionMs.value(), 15000);
        if (change == QStringLiteral("track")) {
            fake.track = QStringLiteral("/track/b");
            fake.title = QStringLiteral("Synthetic B");
            fake.changed(bus, {{QStringLiteral("Metadata"), fake.metadata()}});
            QTRY_VERIFY(connection.snapshot().trackEpoch > first.trackEpoch);
            fake.track = first.trackId;
            fake.title = QStringLiteral("Synthetic A");
            fake.changed(bus, {{QStringLiteral("Metadata"), fake.metadata()}});
            QTRY_COMPARE(connection.snapshot().trackEpoch, first.trackEpoch + 2);
        } else if (change == QStringLiteral("external")) {
            fake.seek(bus, 42000000);
            QTRY_COMPARE(connection.snapshot().positionMs.value(), 42000);
        } else {
            connection.seekTo(requestFor(connection.snapshot(), 30000, 2));
            QTRY_COMPARE(fake.pendingSeeks.size(), 2);
            QTRY_COMPARE(connection.snapshot().positionMs.value(), 30000);
        }
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.first().first().value<SeekRequest>(), first);
        QVERIFY(!finished.first().at(1).toBool());
        fake.flushSeek();
        QTest::qWait(40);
        QCOMPARE(finished.size(), 1);
        if (change == QStringLiteral("request")) {
            fake.flushSeek();
            QTRY_COMPARE(finished.size(), 2);
            QVERIFY(finished.last().at(1).toBool());
            QCOMPARE(finished.last().first().value<SeekRequest>().requestId, quint64(2));
            QCOMPARE(connection.snapshot().positionMs.value(), 30000);
        }
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void selectionOrOwnerChangeFencesDelayedSeek_data() {
        QTest::addColumn<bool>("restart");
        QTest::newRow("manual-player-switch") << false;
        QTest::newRow("owner-restart") << true;
    }
    void selectionOrOwnerChangeFencesDelayedSeek() {
        QFETCH(bool, restart);
        const QString service = QStringLiteral("org.mpris.MediaPlayer2.seekowner");
        const QString nextService = QStringLiteral("org.mpris.MediaPlayer2.seekother");
        const QString firstName = QStringLiteral("seek-old-owner");
        const QString secondName = QStringLiteral("seek-new-owner");
        auto firstBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, firstName);
        auto secondBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, secondName);
        VirtualPlayer old;
        old.delayedSeekReply = true;
        VirtualPlayer next;
        next.positionUs = 7000000;
        QVERIFY(firstBus.registerVirtualObject(objectPath, &old));
        QVERIFY(firstBus.registerService(service));
        QVERIFY(secondBus.registerVirtualObject(objectPath, &next));
        if (!restart)
            QVERIFY(secondBus.registerService(nextService));
        PlayerSelector selector;
        selector.selectManual(service);
        MprisClient client(&selector);
        client.start();
        QTRY_VERIFY(selector.selected() && selector.selected()->positionMs);
        QSignalSpy finished(&client, &MprisClient::seekFinished);
        const auto initial = requestFor(*selector.selected(), 15000);
        client.seekTo(initial);
        QTRY_COMPARE(old.pendingSeeks.size(), 1);
        QTRY_COMPARE(selector.selected()->positionMs.value(), 15000);
        if (restart) {
            firstBus.unregisterService(service);
            QTRY_VERIFY(!selector.selected());
            QVERIFY(secondBus.registerService(service));
        } else {
            QTRY_COMPARE(selector.players().size(), 2);
            selector.selectManual(nextService);
        }
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(1).toBool());
        QTRY_VERIFY(selector.selected() && selector.selected()->positionMs &&
                    selector.selected()->uniqueOwner == secondBus.baseService());
        QCOMPARE(selector.selected()->positionMs.value(), 7000);
        QVERIFY(selector.selected()->connectionGeneration != initial.connectionGeneration);
        old.flushSeek();
        QTest::qWait(30);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(selector.selected()->positionMs.value(), 7000);
        client.seekTo(initial); // An old delegate must not command the replacement owner.
        QCOMPARE(finished.size(), 2);
        QVERIFY(!finished.last().at(1).toBool());
        QVERIFY(next.seekCalls.isEmpty());
        const auto fresh = requestFor(*selector.selected(), 30000, 2);
        client.seekTo(fresh);
        QTRY_COMPARE(finished.size(), 3);
        QVERIFY(finished.last().at(1).toBool());
        QCOMPARE(finished.last().first().value<SeekRequest>(), fresh);
        QCOMPARE(next.seekCalls.size(), 1);
        QCOMPARE(selector.selected()->positionMs.value(), 30000);
        QCOMPARE(old.playbackCommands + next.playbackCommands, 0);
        firstBus.unregisterService(service);
        secondBus.unregisterService(restart ? service : nextService);
        firstBus.unregisterObject(objectPath);
        secondBus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(firstName);
        QDBusConnection::disconnectFromBus(secondName);
    }
    void initialPropertyFailureRecoversWithoutSignals() {
        const QString name = QStringLiteral("initial-error-fixture");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        VirtualPlayer fake;
        fake.failedAllRequests = 1;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY_WITH_TIMEOUT(connection.snapshot().positionMs.has_value(), 4000);
        QCOMPARE(connection.snapshot().metadata.title, fake.title);
        QCOMPARE(*connection.snapshot().positionMs, 1000);
        QCOMPARE(fake.allRequests, 2);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(name);
    }
    void excessiveLatencyIsNotReliable() {
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("latency-fixture"));
        VirtualPlayer fake;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        fake.delayedPosition = true;
        connection.requestPosition();
        connection.requestPosition();
        QTRY_COMPARE(fake.pending.size(), 1);
        QTest::qWait(TimingPolicy::maximumDbusLatencyMs + 60);
        fake.flush();
        QTRY_VERIFY(!connection.snapshot().positionMs);
        QVERIFY(!connection.snapshot().positionSampleTimeMs);
        fake.delayedPosition = false;
        fake.positionUs = 6000000;
        connection.recalibrate();
        QTRY_VERIFY(connection.snapshot().positionMs && *connection.snapshot().positionMs == 6000);
        QVERIFY(connection.snapshot().positionSampleTimeMs);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("latency-fixture"));
    }
    void pauseAndRateInvalidatePendingAnchors() {
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("transition-fixture"));
        VirtualPlayer fake;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        fake.delayedPosition = true;
        connection.requestPosition();
        QTRY_COMPARE(fake.pending.size(), 1);
        fake.state = QStringLiteral("Paused");
        fake.positionUs = 3000000;
        fake.changed(bus, {{QStringLiteral("PlaybackStatus"), fake.state}});
        QTRY_VERIFY(connection.snapshot().state == PlaybackState::Paused);
        fake.flush();
        QTRY_COMPARE(fake.pending.size(), 1);
        fake.flush();
        QTRY_VERIFY(connection.snapshot().positionMs && *connection.snapshot().positionMs == 3000);
        fake.state = QStringLiteral("Playing");
        fake.positionUs = 6000000;
        fake.rate = 2;
        fake.changed(bus, {{QStringLiteral("PlaybackStatus"), fake.state}, {QStringLiteral("Rate"), fake.rate}});
        QTRY_COMPARE(fake.pending.size(), 1);
        fake.positionUs = 8000000;
        fake.rate = 3;
        fake.changed(bus, {{QStringLiteral("Rate"), fake.rate}});
        QTRY_COMPARE(connection.snapshot().rate, 3);
        fake.flush();
        QTRY_COMPARE(fake.pending.size(), 1);
        fake.flush();
        QTRY_VERIFY(connection.snapshot().positionMs && *connection.snapshot().positionMs == 8000);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("transition-fixture"));
    }
    void asynchronousSeekRejectsOlderPosition() {
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("seek-fixture"));
        QVERIFY(bus.isConnected());
        VirtualPlayer fake;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 1);
        QSignalSpy spy(&connection, &MprisConnection::snapshotChanged);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        QCOMPARE(connection.snapshot().positionMs.value(), 1000);
        fake.delayedPosition = true;
        connection.requestPosition();
        QTRY_VERIFY(!fake.pending.isEmpty());
        fake.seek(bus, 15000000);
        QTRY_COMPARE(connection.snapshot().positionMs.value(), 15000);
        fake.flush();
        QTest::qWait(40);
        QCOMPARE(connection.snapshot().positionMs.value(), 15000);
        QCOMPARE(connection.snapshot().clockGeneration, quint64(2));
        QVERIFY(spy.size() >= 3);
        fake.delayedPosition = false;
        fake.positionUs = 18000000; // No Seeked signal: the next calibration must repair prediction.
        connection.requestPosition();
        QTRY_COMPARE(connection.snapshot().positionMs.value(), 18000);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("seek-fixture"));
    }
    void signalDuringInitialSnapshotWins() {
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("init-fixture"));
        VirtualPlayer fake;
        fake.delayedAll = true;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 3);
        QSignalSpy spy(&connection, &MprisConnection::snapshotChanged);
        connection.start();
        QTRY_VERIFY(!fake.pendingAll.isEmpty());
        fake.title = QStringLiteral("Signal B");
        fake.track = QStringLiteral("/track/b");
        fake.changed(bus,
                     {{QStringLiteral("Metadata"), fake.metadata()}, {QStringLiteral("PlaybackStatus"), fake.state}});
        QTRY_COMPARE(connection.snapshot().metadata.title, fake.title);
        fake.delayedAll = false;
        fake.flushAll();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        QTest::qWait(30);
        QCOMPARE(connection.snapshot().metadata.title, QStringLiteral("Signal B"));
        for (const auto &signal : spy)
            QVERIFY(signal[0].value<PlayerSnapshot>().metadata.title != QStringLiteral("Synthetic A"));
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("init-fixture"));
    }
    void staleABAAndUnknownPosition() {
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("aba-fixture"));
        VirtualPlayer fake;
        QVERIFY(bus.registerVirtualObject(objectPath, &fake));
        MprisConnection connection(QDBusConnection::sessionBus(), QStringLiteral("org.mpris.MediaPlayer2.fixture"),
                                   bus.baseService(), 5);
        connection.start();
        QTRY_VERIFY(connection.snapshot().positionMs.has_value());
        const auto epochA = connection.snapshot().trackEpoch;
        fake.delayedPosition = true;
        connection.requestPosition();
        QTRY_VERIFY(!fake.pending.isEmpty());
        fake.title = QStringLiteral("Synthetic B");
        fake.track = QStringLiteral("/track/b");
        fake.changed(bus, {{QStringLiteral("Metadata"), fake.metadata()}});
        QTRY_COMPARE(connection.snapshot().trackEpoch, epochA + 1);
        fake.title = QStringLiteral("Synthetic A");
        fake.track = QStringLiteral("/track/a");
        fake.changed(bus, {{QStringLiteral("Metadata"), fake.metadata()}});
        QTRY_COMPARE(connection.snapshot().trackEpoch, epochA + 2);
        fake.seek(bus, 30000000);
        QTRY_VERIFY(connection.snapshot().positionMs && connection.snapshot().positionMs.value() == 30000);
        fake.flush();
        QTest::qWait(40);
        QCOMPARE(connection.snapshot().positionMs.value(), 30000);
        fake.delayedPosition = false;
        fake.unknownPosition = true;
        fake.changed(bus, {}, {QStringLiteral("Position")});
        QTRY_VERIFY(!connection.snapshot().positionMs);
        bus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("aba-fixture"));
    }
    void ownerReplacementAndManualLock() {
        const QString service = QStringLiteral("org.mpris.MediaPlayer2.testrestart");
        auto oldBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("old-owner"));
        VirtualPlayer old;
        old.positionUs = 42000000;
        QVERIFY(oldBus.registerVirtualObject(objectPath, &old));
        QVERIFY(oldBus.registerService(service));
        PlayerSelector selector;
        selector.selectManual(service);
        MprisClient client(&selector);
        client.start();
        QTRY_VERIFY(selector.selected() && selector.selected()->positionMs);
        const auto oldGeneration = selector.selected()->connectionGeneration;
        const auto oldOwner = selector.selected()->uniqueOwner;
        old.delayedPosition = true;
        old.rate = 2;
        old.changed(oldBus, {{QStringLiteral("Rate"), old.rate}});
        QTRY_VERIFY(!old.pending.isEmpty());
        oldBus.unregisterService(service);
        QTRY_VERIFY(!selector.selected());
        QCOMPARE(selector.manualService(), service);
        auto newBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("new-owner"));
        VirtualPlayer fresh;
        fresh.positionUs = 7000000;
        QVERIFY(newBus.registerVirtualObject(objectPath, &fresh));
        QVERIFY(newBus.registerService(service));
        QTRY_VERIFY(selector.selected() && selector.selected()->positionMs);
        QCOMPARE(selector.selected()->positionMs.value(), 7000);
        QVERIFY(selector.selected()->connectionGeneration > oldGeneration);
        QVERIFY(selector.selected()->uniqueOwner != oldOwner);
        old.flush();
        QTest::qWait(40);
        QCOMPARE(selector.selected()->positionMs.value(), 7000);
        newBus.unregisterService(service);
        oldBus.unregisterObject(objectPath);
        newBus.unregisterObject(objectPath);
        QDBusConnection::disconnectFromBus(QStringLiteral("old-owner"));
        QDBusConnection::disconnectFromBus(QStringLiteral("new-owner"));
    }
};
QTEST_GUILESS_MAIN(MprisTests)
#include "test_mpris.moc"
