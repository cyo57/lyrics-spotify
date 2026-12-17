#include "app/appfacade.h"
#include "desktop/overlaycontroller.h"
#include "domain/lyricsprovider.h"
#include "lyrics/lyricparser.h"
#include "media/timingpolicy.h"
#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>
#include <limits>
#include <memory>

using namespace Lyrics;
class FacadePreviewProvider : public LyricsProvider {
  public:
    Source source() const override {
        return Source::QQ;
    }
    void search(const TrackMetadata &, const QString &keyword, const RequestContext &context) override {
        searches.append(context);
        keywords.append(keyword);
    }
    void fetch(const LyricCandidate &candidate, const RequestContext &context) override {
        fetches.append(context);
        fetchedCandidates.append(candidate);
    }
    void cancelAll() override {}
    QVector<RequestContext> searches;
    QVector<RequestContext> fetches;
    QVector<LyricCandidate> fetchedCandidates;
    QStringList keywords;
};
class FacadeTests : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("LyricLinuxTests"));
        QCoreApplication::setApplicationName(QStringLiteral("AppearanceTests"));
        qmlRegisterUncreatableType<LyricStyle>("LyricLinux", 1, 0, "LyricStyle", "Test-owned style");
    }

    void transportIsObservedSparseAndFencedBySelection() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-transport-facade-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QSignalSpy requests(&facade, &AppFacade::transportRequested);
        facade.togglePlayback();
        QCOMPARE(requests.size(), 0);
        QVERIFY(!facade.transportHint().isEmpty());
        PlayerSnapshot a;
        a.serviceName = QStringLiteral("org.mpris.MediaPlayer2.facadeA");
        a.uniqueOwner = QStringLiteral(":facade-a");
        a.connectionGeneration = 1;
        a.state = PlaybackState::Paused;
        a.canControl = a.canPlay = a.canPause = a.canGoPrevious = a.canGoNext = true;
        selector.upsert(a);
        selector.selectManual(a.serviceName);
        QSignalSpy changes(&facade, &AppFacade::transportChanged);
        a.positionMs = 2300;
        selector.upsert(a, true);
        QCOMPARE(changes.size(), 0);
        facade.togglePlayback();
        QCOMPARE(requests.size(), 1);
        auto request = requests.last().first().value<TransportRequest>();
        QCOMPARE(request.action, TransportAction::Play);
        QVERIFY(facade.transportPending());
        QVERIFY(!facade.playbackPlaying());
        facade.nextTrack();
        QCOMPARE(requests.size(), 1);
        facade.completeTransport(request, true, {});
        QVERIFY(!facade.transportPending());
        QVERIFY(!facade.playbackPlaying());
        a.state = PlaybackState::Playing;
        selector.upsert(a);
        QVERIFY(facade.playbackPlaying());
        facade.togglePlayback();
        request = requests.last().first().value<TransportRequest>();
        QCOMPARE(request.action, TransportAction::Pause);
        facade.completeTransport(request, false, QStringLiteral("Fixture failure"));
        QCOMPARE(facade.transportStatus(), QStringLiteral("Fixture failure"));
        QVERIFY(facade.playbackPlaying());
        facade.nextTrack();
        const auto old = requests.last().first().value<TransportRequest>();
        auto b = a;
        b.serviceName = QStringLiteral("org.mpris.MediaPlayer2.facadeB");
        b.uniqueOwner = QStringLiteral(":facade-b");
        selector.upsert(b);
        selector.selectManual(b.serviceName);
        QVERIFY(!facade.transportPending());
        QVERIFY(facade.transportStatus().isEmpty());
        selector.selectManual(a.serviceName);
        facade.previousTrack();
        const auto current = requests.last().first().value<TransportRequest>();
        QVERIFY(current.selectionRevision > old.selectionRevision);
        facade.completeTransport(old, false, QStringLiteral("Stale failure"));
        QVERIFY(facade.transportPending());
        QVERIFY(facade.transportStatus().isEmpty());
        // Expected next-track observations do not invalidate an otherwise current command.
        ++a.trackEpoch;
        ++a.clockGeneration;
        a.trackId = QStringLiteral("/track/new");
        selector.upsert(a);
        facade.completeTransport(current, true, {});
        QVERIFY(!facade.transportPending());
        a.canPause = false;
        selector.upsert(a);
        QVERIFY(!facade.canPlayPause());
        QVERIFY(facade.canGoNext());
        const int beforeUnsupported = requests.size();
        facade.togglePlayback();
        QCOMPARE(requests.size(), beforeUnsupported);
        a.canControl = false;
        selector.upsert(a);
        QVERIFY(!facade.canGoNext() && !facade.canGoPrevious());
    }
    void detachedPlayerRetainsLyricsAndShowsNotice() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-detached-facade-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.serviceName = QStringLiteral("org.mpris.MediaPlayer2.detachFixture");
        p.uniqueOwner = QStringLiteral(":detach-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Detach Fixture");
        p.metadata.artists = {QStringLiteral("Synthetic Artist")};
        p.metadata.durationMs = 60000;
        p.state = PlaybackState::Paused;
        p.positionMs = 2000;
        facade.setSnapshot(p, true);
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:01.00]first line\n[00:05.00]second line")));
        QCOMPARE(facade.activeLine(), 0);
        QCOMPARE(facade.title(), QStringLiteral("Detach Fixture"));
        QVERIFY(facade.playerAvailable());
        QVERIFY(facade.playerNotice().isEmpty());

        facade.setSnapshot(p, true); // Normal pause: no player-closed hint.
        QVERIFY(facade.playerNotice().isEmpty());
        QCOMPARE(facade.activeLine(), 0);

        p.state = PlaybackState::Stopped;
        facade.setSnapshot(p, true);
        QVERIFY(!facade.playerAvailable());
        QCOMPARE(facade.title(), QStringLiteral("Detach Fixture"));
        QCOMPARE(facade.activeLine(), 0);
        QCOMPARE(facade.lyrics()->rowCount(), 2);
        QVERIFY(facade.playerNotice().contains(QStringLiteral("播放器已关闭")));

        auto incomplete = p; // Screenshot-like transient blank metadata while session persists.
        incomplete.state = PlaybackState::Paused;
        incomplete.metadata = {};
        incomplete.positionMs.reset();
        facade.setSnapshot(incomplete, true);
        QCOMPARE(facade.title(), QStringLiteral("Detach Fixture"));
        QCOMPARE(facade.activeLine(), 0);
        QVERIFY(facade.playerNotice().contains(QStringLiteral("歌曲信息不完整")));

        facade.setSnapshot(PlayerSnapshot{}, false); // Session removed from selector.
        QCOMPARE(facade.title(), QStringLiteral("Detach Fixture"));
        QCOMPARE(facade.activeLine(), 0);
        QCOMPARE(facade.lyrics()->rowCount(), 2);
        QVERIFY(facade.playerNotice().contains(QStringLiteral("播放器已关闭")));

        p.state = PlaybackState::Playing;
        p.positionMs = 5500;
        facade.setSnapshot(p, true);
        QVERIFY(facade.playerNotice().isEmpty());
        QVERIFY(facade.playerAvailable());
        QCOMPARE(facade.activeLine(), 1);
        QCOMPARE(facade.title(), QStringLiteral("Detach Fixture"));
    }
    void previewSearchPresentsCandidateWithoutPlayer() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-preview-facade-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        FacadePreviewProvider provider;
        LyricsController controller({&provider});
        AppFacade facade(&selector, &controller);
        QVERIFY(!facade.playerAvailable());
        QVERIFY(!facade.previewing());
        QVERIFY(facade.playerNotice().isEmpty());
        facade.search(QStringLiteral("稻香"));
        QVERIFY(facade.previewing());
        QCOMPARE(provider.searches.size(), 1);
        QCOMPARE(provider.keywords.last(), QStringLiteral("稻香"));
        QVERIFY(provider.fetches.isEmpty());
        LyricCandidate candidate;
        candidate.source = Source::QQ;
        candidate.id = QStringLiteral("facade-preview");
        candidate.metadata.title = QStringLiteral("稻香");
        candidate.metadata.artists = {QStringLiteral("周杰伦")};
        candidate.metadata.artUrl = QUrl(QStringLiteral("https://example.test/facade-preview.jpg"));
        emit provider.searchFinished(provider.searches.last(), {{candidate}, {}});
        QVERIFY(provider.fetches.isEmpty());
        facade.chooseCandidate(0);
        QCOMPARE(provider.fetches.size(), 1);
        FetchResult result;
        result.document = LyricParser::parse(QStringLiteral("[00:00.00]preview facade lyrics"));
        emit provider.fetchFinished(provider.fetches.last(), result);
        QCOMPARE(facade.title(), QStringLiteral("稻香"));
        QCOMPARE(facade.artist(), QStringLiteral("周杰伦"));
        QCOMPARE(facade.artwork(), candidate.metadata.artUrl);
        QCOMPARE(facade.lyrics()->rowCount(), 1);
        QVERIFY(facade.playerNotice().isEmpty());
        QVERIFY(!facade.canSeek());
        QVERIFY(facade.seekHint().contains(QStringLiteral("预览")));
    }
    void playbackControlVisibilityValidatesPersistsAndReportsWriteFailure() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-controls-settings-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QVERIFY(facade.showPlaybackControls());
        facade.setShowPlaybackControls(false);
        QVERIFY(!facade.showPlaybackControls());
        AppFacade restored(&selector, &controller);
        QVERIFY(!restored.showPlaybackControls());
        for (const QVariant &invalid :
             {QVariant(QStringLiteral("garbage")), QVariant(25), QVariant(QStringList{QStringLiteral("false")})}) {
            QSettings().setValue(QStringLiteral("view/showPlaybackControls"), invalid);
            AppFacade validated(&selector, &controller);
            QVERIFY(validated.showPlaybackControls());
        }
        const QString blocked = temporary.filePath(QStringLiteral("blocked"));
        QFile file(blocked);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, blocked);
        AppFacade unwritable(&selector, &controller);
        unwritable.setShowPlaybackControls(false);
        QVERIFY(!unwritable.showPlaybackControls());
        QVERIFY(unwritable.persistenceStatus().contains(QStringLiteral("播放控制显示设置未能保存")));
    }
    void translationVisibilityIsIndependentInBothViews_data() {
        QTest::addColumn<bool>("windowVisible");
        QTest::addColumn<bool>("desktopVisible");
        QTest::newRow("both") << true << true;
        QTest::newRow("window-only") << true << false;
        QTest::newRow("desktop-only") << false << true;
        QTest::newRow("neither") << false << false;
    }
    void translationVisibilityIsIndependentInBothViews() {
        QFETCH(bool, windowVisible);
        QFETCH(bool, desktopVisible);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-style-translation-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":translation-views");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Independent translation");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:00.00]current\n[00:04.00]next"),
                                                     QStringLiteral("[00:00.00]translated fixture")));
        facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        QSignalSpy shared(&facade, &AppFacade::displayChanged);
        QSignalSpy presentation(&facade, &AppFacade::overlayPresentationChanged);
        facade.windowStyle()->setTranslationVisible(windowVisible);
        facade.desktopStyle()->setTranslationVisible(desktopVisible);
        QCOMPARE(shared.count(), 0);
        QCOMPARE(presentation.count(), desktopVisible ? 0 : 1);
        if (!desktopVisible)
            QVERIFY(!presentation.takeFirst().at(0).toBool());
        QCOMPARE(facade.activeTranslation(), QStringLiteral("translated fixture"));
        QCOMPARE(facade.lyrics()->data(facade.lyrics()->index(0, 0), LyricListModel::Translation).toString(),
                 QStringLiteral("translated fixture"));
        QQmlEngine engine;
        QQmlComponent mainComponent(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        QQmlComponent overlayComponent(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        std::unique_ptr<QObject> main(
            mainComponent.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        std::unique_ptr<QObject> overlay(
            overlayComponent.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(main, qPrintable(mainComponent.errorString()));
        QVERIFY2(overlay, qPrintable(overlayComponent.errorString()));
        auto *overlayWindow = qobject_cast<QQuickWindow *>(overlay.get());
        QVERIFY(overlayWindow);
        overlayWindow->show();
        auto *second = overlay->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(second);
        QCOMPARE(second->property("text").toString(),
                 desktopVisible ? QStringLiteral("translated fixture") : QStringLiteral("next"));
        auto *view = main->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(view);
        QQuickItem *row = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 0)) &&
                    row);
        QQuickItem *translation = nullptr;
        for (auto *item : row->childItems())
            if (item->property("text").toString() == QStringLiteral("translated fixture"))
                translation = item;
        QVERIFY(translation);
        QCOMPARE(translation->isVisible(), windowVisible);
        // Artwork-only metadata must not reset the document or shared presentation.
        const auto token = facade.lyrics()->data(facade.lyrics()->index(0, 0), LyricListModel::DocumentToken);
        p.metadata.artUrl = QUrl(QStringLiteral("file:///nonexistent-test-art.png"));
        facade.setSnapshot(p, false);
        QCOMPARE(facade.lyrics()->data(facade.lyrics()->index(0, 0), LyricListModel::DocumentToken), token);
        QCOMPARE(presentation.count(), 0);
    }
    void mainCloseRequestsQuitEvenWithVisibleOverlay_data() {
        QTest::addColumn<bool>("withOverlay");
        QTest::newRow("main-only") << false;
        QTest::newRow("visible-overlay") << true;
    }
    void mainCloseRequestsQuitEvenWithVisibleOverlay() {
        QFETCH(bool, withOverlay);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-main-close-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        // Observe the owning engine's request without terminating the test application's event loop.
        QSignalSpy quit(&engine, &QQmlEngine::quit);
        QQmlComponent mainComponent(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        QVERIFY2(mainComponent.isReady(), qPrintable(mainComponent.errorString()));
        std::unique_ptr<QObject> main(
            mainComponent.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        auto *mainWindow = qobject_cast<QQuickWindow *>(main.get());
        QVERIFY2(mainWindow, qPrintable(mainComponent.errorString()));
        QTRY_VERIFY(mainWindow->isVisible());
        std::unique_ptr<QObject> overlay;
        QQuickWindow *overlayWindow = nullptr;
        if (withOverlay) {
            QQmlComponent overlayComponent(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
            QVERIFY2(overlayComponent.isReady(), qPrintable(overlayComponent.errorString()));
            overlay.reset(overlayComponent.createWithInitialProperties(
                {{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
            overlayWindow = qobject_cast<QQuickWindow *>(overlay.get());
            QVERIFY2(overlayWindow, qPrintable(overlayComponent.errorString()));
            QVERIFY(!overlayWindow->transientParent());
            overlayWindow->show();
            QTRY_VERIFY(overlayWindow->isVisible());
        }
        QCOMPARE(quit.count(), 0);
        QVERIFY(mainWindow->close());
        QCOMPARE(quit.count(), 1);
        QVERIFY(!mainWindow->isVisible());
        if (overlayWindow)
            QVERIFY(overlayWindow->isVisible());
    }
    void minimizeDialogsAndOverlayRecreationDoNotRequestQuit() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-nonexit-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        qmlRegisterType(QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")), "LyricLinux", 1, 0, "Overlay");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        QSignalSpy quit(&engine, &QQmlEngine::quit);
        OverlayController overlay(&engine, &facade);
        facade.attachOverlay(&overlay);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> main(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        auto *window = qobject_cast<QQuickWindow *>(main.get());
        QVERIFY2(window, qPrintable(component.errorString()));
        window->showMinimized();
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        QCOMPARE(quit.count(), 0);
        window->hide();
        QVERIFY(!window->isVisible());
        QCOMPARE(quit.count(), 0);
        window->showNormal();
        QTRY_VERIFY(window->isVisible());
        auto *settings = main->findChild<QObject *>(QStringLiteral("lyricsSettingsDialog"));
        auto *picker = main->findChild<QObject *>(QStringLiteral("desktopColorDialog"));
        auto *pickerButton = main->findChild<QObject *>(QStringLiteral("desktopActiveColorButton"));
        QVERIFY(settings && picker && pickerButton);
        QVERIFY(settings->setProperty("section", 1));
        QVERIFY(QMetaObject::invokeMethod(settings, "open"));
        QTRY_VERIFY(settings->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(pickerButton, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(quit.count(), 0);
        QVERIFY(QMetaObject::invokeMethod(settings, "close"));
        QTRY_VERIFY(!settings->property("visible").toBool());
        QCOMPARE(quit.count(), 0);
        overlay.capabilityFinished(true);
        overlay.setEnabled(true);
        QVERIFY2(overlay.window(), qPrintable(overlay.error()));
        QVERIFY(overlay.window()->isVisible());
        QVERIFY(overlay.window()->close());
        QCOMPARE(quit.count(), 0);
        overlay.setClickThrough(!overlay.clickThrough());
        QVERIFY2(overlay.window(), qPrintable(overlay.error()));
        QVERIFY(overlay.window()->isVisible());
        QCOMPARE(quit.count(), 0);
        overlay.setEnabled(false);
        QVERIFY(!overlay.window());
        QVERIFY(window->isVisible());
        QCOMPARE(quit.count(), 0);
    }
    void lyricSeekAcceptsOnlyValidNonReservedObjectPaths_data() {
        QTest::addColumn<QString>("trackId");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("root") << QStringLiteral("/") << true;
        QTest::newRow("ordinary") << QStringLiteral("/track/a") << true;
        QTest::newRow("non-reserved-notrack") << QStringLiteral("/foo/NoTrack") << true;
        QTest::newRow("reserved-notrack") << QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack") << false;
        QTest::newRow("invalid-character") << QStringLiteral("/track/invalid-id") << false;
        QTest::newRow("trailing-newline") << QStringLiteral("/track/a\n") << false;
        QTest::newRow("trailing-slash") << QStringLiteral("/track/a/") << false;
        QTest::newRow("missing") << QString() << false;
    }
    void lyricSeekAcceptsOnlyValidNonReservedObjectPaths() {
        QFETCH(QString, trackId);
        QFETCH(bool, accepted);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-seek-path-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":seek-path");
        p.connectionGeneration = p.trackEpoch = 1;
        p.trackId = trackId;
        p.metadata.title = QStringLiteral("Seek path fixture");
        p.state = PlaybackState::Paused;
        p.canControl = p.canSeek = true;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:01.00]one")));
        QCOMPARE(facade.canSeek(), accepted);
        QSignalSpy requests(&facade, &AppFacade::seekRequested);
        facade.seekLyric(0, facade.lyrics()->index(0, 0).data(LyricListModel::DocumentToken).toString());
        QCOMPARE(requests.count(), accepted ? 1 : 0);
        if (accepted) {
            QCOMPARE(requests.first().first().value<SeekRequest>().trackId, trackId);
            QCOMPARE(requests.first().first().value<SeekRequest>().positionMs, 1000);
        }
        QCOMPARE(facade.position(), 0);
    }
    void lyricSeekUsesNormalizedTimeAndRejectsStaleRows() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-seek-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":seek-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.trackId = QStringLiteral("/tracks/one");
        p.metadata.title = QStringLiteral("Seek fixture");
        p.metadata.durationMs = 8000;
        p.state = PlaybackState::Paused;
        p.canControl = p.canSeek = true;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        controller.importDocument(LyricParser::parse(QStringLiteral("[offset:500]\n[00:01.00]one\n[00:20.00]two")));
        const auto token = [&] { return facade.lyrics()->index(0, 0).data(LyricListModel::DocumentToken).toString(); };
        QSignalSpy requests(&facade, &AppFacade::seekRequested);
        controller.setAdvance(200);
        facade.seekLyric(0, token());
        QCOMPARE(requests.count(), 1);
        auto request = qvariant_cast<SeekRequest>(requests.takeFirst().at(0));
        QCOMPARE(request.positionMs, 300);
        QCOMPARE(request.trackId, p.trackId);
        QCOMPARE(facade.position(), 0);
        controller.setAdvance(-200);
        facade.seekLyric(0, token());
        QCOMPARE(qvariant_cast<SeekRequest>(requests.takeFirst().at(0)).positionMs, 700);
        controller.setAdvance(1000);
        facade.seekLyric(0, token());
        QCOMPARE(qvariant_cast<SeekRequest>(requests.takeFirst().at(0)).positionMs, 0);
        facade.seekLyric(1, token());
        QCOMPARE(qvariant_cast<SeekRequest>(requests.takeFirst().at(0)).positionMs, 8000);
        const QString oldToken = token();
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:01.00]replacement")));
        facade.seekLyric(0, oldToken);
        QCOMPARE(requests.count(), 0);
        QVERIFY(facade.seekStatus().contains(QStringLiteral("更新")));
        facade.seekLyric(-1, token());
        facade.seekLyric(9, token());
        QCOMPARE(requests.count(), 0);
        p.canSeek = false;
        facade.setSnapshot(p, true);
        facade.seekLyric(0, token());
        QVERIFY(!facade.canSeek());
        QVERIFY(facade.seekStatus().contains(QStringLiteral("不支持")));
        p.canSeek = true;
        p.trackId = QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack");
        facade.setSnapshot(p, true);
        facade.seekLyric(0, token());
        QCOMPARE(requests.count(), 0);
        p.trackId = QStringLiteral("/tracks/one");
        p.metadata.durationMs.reset();
        facade.setSnapshot(p, true);
        auto invalid = LyricParser::parse(QStringLiteral("[00:01.00]invalid target"));
        invalid.lines[0].startMs = std::numeric_limits<qint64>::max();
        controller.importDocument(invalid);
        controller.setAdvance(-1000);
        facade.seekLyric(0, token());
        QCOMPARE(requests.count(), 0);
        QVERIFY(facade.seekStatus().contains(QStringLiteral("无效")));
        controller.importDocument(LyricParser::parse(QStringLiteral("plain lyrics")));
        QVERIFY(!facade.canSeek());
        QVERIFY(facade.seekHint().contains(QStringLiteral("时间标记")));
    }
    void seekCompletionRequiresCurrentDocumentPlayerAdjustmentAndRequest() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-seek-fence-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":seek-fence");
        p.connectionGeneration = p.trackEpoch = 1;
        p.trackId = QStringLiteral("/tracks/one");
        p.metadata.title = QStringLiteral("Seek fence fixture");
        p.state = PlaybackState::Paused;
        p.canControl = p.canSeek = true;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        const auto document = LyricParser::parse(QStringLiteral("[00:00.00]one\n[00:04.00]two"));
        controller.importDocument(document);
        QSignalSpy requests(&facade, &AppFacade::seekRequested);
        QSignalSpy success(&facade, &AppFacade::seekSucceeded);
        const auto click = [&] {
            facade.seekLyric(1, facade.lyrics()->index(1, 0).data(LyricListModel::DocumentToken).toString());
            return qvariant_cast<SeekRequest>(requests.takeLast().at(0));
        };
        auto request = click();
        controller.importDocument(document);
        facade.completeSeek(request, true, {});
        QCOMPARE(success.count(), 0);
        request = click();
        controller.setAdvance(100);
        facade.completeSeek(request, true, {});
        QCOMPARE(success.count(), 0);
        request = click();
        auto newer = click();
        facade.completeSeek(request, true, {});
        QCOMPARE(success.count(), 0);
        facade.completeSeek(newer, false, QStringLiteral("播放器拒绝跳转"));
        QCOMPARE(facade.seekStatus(), QStringLiteral("播放器拒绝跳转"));
        QCOMPARE(success.count(), 0);
        request = click();
        ++p.clockGeneration;
        p.positionMs = request.positionMs;
        facade.setSnapshot(p, true);
        facade.completeSeek(request, true, {});
        QCOMPARE(success.count(), 1);
        QVERIFY(facade.seekStatus().isEmpty());
        request = click();
        ++p.connectionGeneration;
        facade.setSnapshot(p, true);
        facade.completeSeek(request, true, {});
        QCOMPARE(success.count(), 1);
        controller.importDocument(document);
        request = click();
        facade.chooseCandidate(-1);
        facade.completeSeek(request, true, {});
        QCOMPARE(success.count(), 1);
    }
    void translatedModeFallsBackPerGroupWithSameGeometryAndAnimation() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-translated-fallback-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":fallback-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Translation fallback fixture");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        auto document =
            LyricParser::parse(QStringLiteral("[00:00.00]one\n[00:00.40]two\n[00:00.85]three\n[00:10.00]four"));
        document.lines[0].translation = {QStringLiteral("  \t ")};
        document.lines[2].translation = {QStringLiteral("third translation")};
        controller.importDocument(document);
        facade.desktopStyle()->setFontSize(72);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(window && second);
        window->show();
        QTest::qWait(30);
        const int normalHeight = window->height();
        const qreal normalY = second->y();
        facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        QCOMPARE(window->height(), normalHeight);
        QCOMPARE(second->y(), normalY);
        QCOMPARE(second->property("text").toString(), QStringLiteral("two"));
        p.state = PlaybackState::Playing;
        facade.setSnapshot(p, true);
        QTRY_VERIFY(root->property("handoffRunning").toBool());
        QTest::qWait(35);
        QVERIFY(second->y() > 0 && second->y() < normalY);
        QCOMPARE(window->height(), normalHeight);
        QTRY_COMPARE(facade.activeLine(), 2);
        QVERIFY(!root->property("handoffRunning").toBool());
        QVERIFY(!root->property("originalRows").toBool());
        QCOMPARE(second->property("text").toString(), QStringLiteral("third translation"));
        facade.desktopStyle()->setTranslationVisible(false);
        QVERIFY(root->property("originalRows").toBool());
        QCOMPARE(second->property("text").toString(), QStringLiteral("four"));
        QTRY_COMPARE(window->height(), normalHeight);
        QCOMPARE(second->y(), normalY);
        p.state = PlaybackState::Paused;
        ++p.clockGeneration;
        p.positionMs = 10000;
        facade.setSnapshot(p, true);
        QVERIFY(!second->isVisible());
        QCOMPARE(window->height(), normalHeight);
    }
    void visualColorDraftCancelsAndConfirmedColorPersists_data() {
        QTest::addColumn<bool>("desktop");
        QTest::newRow("window") << false;
        QTest::newRow("desktop") << true;
    }
    void visualColorDraftCancelsAndConfirmedColorPersists() {
        QFETCH(bool, desktop);
        const QString prefix = desktop ? QStringLiteral("desktop") : QStringLiteral("window");
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-color-picker-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        auto *style = desktop ? facade.desktopStyle() : facade.windowStyle();
        auto *other = desktop ? facade.windowStyle() : facade.desktopStyle();
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *settings = root->findChild<QObject *>(QStringLiteral("lyricsSettingsDialog"));
        auto *picker = root->findChild<QObject *>(prefix + QStringLiteral("ColorDialog"));
        auto *button = root->findChild<QObject *>(prefix + QStringLiteral("ActiveColorButton"));
        auto *sample = root->findChild<QObject *>(prefix + QStringLiteral("ActiveSample"));
        if (sample && !desktop)
            sample = sample->findChild<QObject *>(QStringLiteral("windowOriginal"));
        auto *mode = root->findChild<QObject *>(QStringLiteral("desktopLyricModeCombo"));
        QVERIFY(settings && picker && button && sample && mode);
        const auto labels = mode->property("model").toStringList();
        QCOMPARE(labels, QStringList({QStringLiteral("单行歌词"), QStringLiteral("双行歌词"),
                                      QStringLiteral("双行歌词（原文+翻译）")}));
        QVERIFY(settings->setProperty("section", desktop ? 1 : 0));
        QVERIFY(QMetaObject::invokeMethod(settings, "open"));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(picker->property("visible").toBool());
        QSignalSpy styles(style, &LyricStyle::changed);
        other->setActiveColor(QColor("#abcdef"));
        QSignalSpy otherStyles(other, &LyricStyle::changed);
        const QColor original = style->activeColor();
        const QColor chosen(QStringLiteral("#84d8ff"));
        QVERIFY(picker->setProperty("selectedColor", chosen));
        QCOMPARE(sample->property("color").value<QColor>(), chosen);
        QCOMPARE(style->activeColor(), original);
        QCOMPARE(styles.count(), 0);
        QVERIFY(QMetaObject::invokeMethod(picker, "reject"));
        QCOMPARE(style->activeColor(), original);
        QCOMPARE(sample->property("color").value<QColor>(), original);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QVERIFY(picker->setProperty("selectedColor", chosen));
        QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
        QCOMPARE(style->activeColor(), chosen);
        QCOMPARE(styles.count(), 1);
        AppFacade restarted(&selector, &controller);
        QCOMPARE((desktop ? restarted.desktopStyle() : restarted.windowStyle())->activeColor(), chosen);
        auto *restore = root->findChild<QObject *>(prefix + QStringLiteral("ResetButton"));
        QVERIFY(restore);
        QVERIFY(QMetaObject::invokeMethod(restore, "clicked"));
        QCOMPARE(style->activeColor(), QColor(desktop ? QStringLiteral("#f0d68a") : QStringLiteral("#ffffff")));
        AppFacade restored(&selector, &controller);
        QCOMPARE((desktop ? restored.desktopStyle() : restored.windowStyle())->activeColor(), style->activeColor());
        QCOMPARE(otherStyles.count(), 0);
        QCOMPARE((desktop ? restored.windowStyle() : restored.desktopStyle())->activeColor(), QColor("#abcdef"));
    }
    void lyricTapSeeksButDragAndLaterBrowsingDoNotRestoreFollow() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-lyric-tap-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":tap-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.trackId = QStringLiteral("/tracks/tap");
        p.metadata.title = QStringLiteral("Lyric tap fixture");
        p.state = PlaybackState::Paused;
        p.canControl = p.canSeek = true;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        QString original;
        for (int i = 0; i < 30; ++i)
            original += QStringLiteral("[%1:%2.000]Synthetic tap row %3\n")
                            .arg(i / 6, 2, 10, QChar(u'0'))
                            .arg((i % 6) * 10, 2, 10, QChar(u'0'))
                            .arg(i);
        controller.importDocument(LyricParser::parse(original));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(window && view);
        QTest::qWait(100);
        view->setProperty("followPlayback", false);
        view->setProperty("contentY", 0);
        QQuickItem *row = nullptr;
        const auto acquireRow = [&] {
            row = nullptr;
            return QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 1)) &&
                   row;
        };
        // Delegates are virtualized and their visual parent need not be their QObject parent.
        QTRY_VERIFY(acquireRow());
        const auto clickPoint = [&] { return row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint(); };
        QSignalSpy requests(&facade, &AppFacade::seekRequested);
        const QPoint start = clickPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, start - QPoint(0, 80), 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start - QPoint(0, 80));
        QTest::qWait(80);
        QCOMPARE(requests.count(), 0);
        QVERIFY(QMetaObject::invokeMethod(view, "cancelFlick"));
        view->setProperty("contentY", 0);
        QTest::qWait(50);
        QTRY_VERIFY(acquireRow());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clickPoint());
        QTRY_COMPARE(requests.count(), 1);
        auto request = qvariant_cast<SeekRequest>(requests.takeFirst().at(0));
        QCOMPARE(request.positionMs, 10000);
        QCOMPARE(facade.position(), 0);
        QVERIFY(!view->property("followPlayback").toBool());
        facade.completeSeek(request, false, QStringLiteral("跳转被拒绝"));
        QVERIFY(!view->property("followPlayback").toBool());
        QTRY_VERIFY(acquireRow());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clickPoint());
        QTRY_COMPARE(requests.count(), 1);
        request = qvariant_cast<SeekRequest>(requests.takeFirst().at(0));
        ++p.clockGeneration;
        p.positionMs = request.positionMs;
        facade.setSnapshot(p, true);
        facade.completeSeek(request, true, {});
        QTRY_VERIFY(view->property("followPlayback").toBool());
        QTest::qWait(250);
        QTRY_VERIFY(acquireRow());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clickPoint());
        QTRY_COMPARE(requests.count(), 1);
        request = qvariant_cast<SeekRequest>(requests.takeFirst().at(0));
        const QPointF point = view->mapToScene(QPointF(view->width() / 2, view->height() / 2));
        QWheelEvent wheel(point, window->mapToGlobal(point), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_VERIFY(!view->property("followPlayback").toBool());
        facade.completeSeek(request, true, {});
        QVERIFY(!view->property("followPlayback").toBool());
    }
    void desktopRevealUsesEarliestSourceEndpoint_data() {
        QTest::addColumn<qint64>("explicitEnd");
        QTest::addColumn<qint64>("nextStart");
        QTest::addColumn<qint64>("trackEnd");
        QTest::addColumn<int>("advance");
        QTest::addColumn<qint64>("sample");
        QTest::addColumn<qint64>("duration");
        QTest::addColumn<qreal>("progress");
        QTest::newRow("next-raw-blank") << -1LL << 5000LL << -1LL << 0 << 2950LL << 4000LL << .5;
        QTest::newRow("explicit-before-next") << 3000LL << 5000LL << -1LL << 0 << 2000LL << 2000LL << .5;
        QTest::newRow("next-before-explicit") << 6000LL << 3000LL << -1LL << 0 << 2000LL << 2000LL << .5;
        QTest::newRow("track-before-source") << 6000LL << 5000LL << 3000LL << 0 << 2000LL << 2000LL << .5;
        QTest::newRow("positive-advance-track-basis") << -1LL << -1LL << 5000LL << 1000 << 2450LL << 5000LL << .5;
        QTest::newRow("negative-advance-track-basis") << -1LL << -1LL << 5000LL << -1000 << 3450LL << 3000LL << .5;
        QTest::newRow("presentation-only-fallback") << -1LL << -1LL << -1LL << 0 << 4950LL << 8000LL << .5;
        QTest::newRow("fallback-tail-hold") << -1LL << -1LL << -1LL << 0 << 30000LL << 8000LL << 1.;
        QTest::newRow("scaled-short-head") << 1100LL << -1LL << -1LL << 0 << 1015LL << 100LL << 0.;
        QTest::newRow("scaled-short-middle") << 1100LL << -1LL << -1LL << 0 << 1036LL << 100LL << .6;
        QTest::newRow("scaled-short-tail") << 1100LL << -1LL << -1LL << 0 << 1085LL << 100LL << 1.;
        QTest::newRow("bounded-long-end") << std::numeric_limits<qint64>::max() << -1LL << -1LL << 0 << 1000LL
                                          << (std::numeric_limits<qint64>::max() - 1000) << 0.;
    }
    void desktopRevealUsesEarliestSourceEndpoint() {
        QFETCH(qint64, explicitEnd);
        QFETCH(qint64, nextStart);
        QFETCH(qint64, trackEnd);
        QFETCH(int, advance);
        QFETCH(qint64, sample);
        QFETCH(qint64, duration);
        QFETCH(qreal, progress);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-reveal-endpoint-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":reveal-endpoint");
        p.connectionGeneration = p.trackEpoch = 1;
        p.state = PlaybackState::Paused;
        p.positionMs = sample;
        if (trackEnd >= 0)
            p.metadata.durationMs = trackEnd;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(QStringLiteral("[00:01.000]literal <long phrase>"));
        if (explicitEnd >= 0)
            document.lines[0].endMs = explicitEnd;
        if (nextStart >= 0)
            document.lines.append({nextStart, {}, {}, {}});
        controller.importDocument(document);
        const auto token = facade.lyrics()->index(0, 0).data(LyricListModel::DocumentToken);
        facade.setAdvanceMs(advance);
        QCOMPARE(facade.desktopRevealDurationMs(), duration);
        QVERIFY(qAbs(facade.desktopRevealProgress() - progress) < .000001);
        QVERIFY(!facade.desktopRevealPlaying());
        QCOMPARE(facade.activeLine(), 0);
        QCOMPARE(controller.document().lines[0].endMs, document.lines[0].endMs);
        QCOMPARE(controller.document().lines.size(), document.lines.size());
        QCOMPARE(facade.lyrics()->index(0, 0).data(LyricListModel::DocumentToken), token);
    }
    void desktopRevealPublishesTailWithinDisplaySamples_data() {
        QTest::addColumn<int>("duration");
        QTest::addColumn<qreal>("rate");
        QTest::addColumn<int>("sampleOffset");
        for (int duration : {250, 600}) {
            for (qreal rate : {.5, 1., 2., 4.}) {
                // Below 100ms of wall time, a complete frame sequence is not guaranteed.
                if (duration / rate < 100)
                    continue;
                for (int sampleOffset : {0, 17, 41})
                    QTest::newRow(
                        qPrintable(QStringLiteral("%1ms-rate%2-offset%3").arg(duration).arg(rate).arg(sampleOffset)))
                        << duration << rate << sampleOffset;
            }
        }
    }
    void desktopRevealPublishesTailWithinDisplaySamples() {
        QFETCH(int, duration);
        QFETCH(qreal, rate);
        QFETCH(int, sampleOffset);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-reveal-sampling-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":reveal-sampling");
        p.connectionGeneration = p.trackEpoch = 1;
        // Feed exact shared-clock samples to cover timer phase without wall-clock flakiness.
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        p.rate = rate;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(QStringLiteral("[00:00.000]long phrase\n[00:01.000]next phrase"));
        document.lines[1].startMs = duration;
        controller.importDocument(document);
        QCOMPARE(facade.desktopRevealProgress(), 0.);
        qint64 tailSample = -1;
        for (int wallTime = sampleOffset; wallTime * rate < duration; wallTime += TimingPolicy::displayIntervalMs) {
            p.positionMs = static_cast<qint64>(wallTime * rate);
            facade.setSnapshot(p, true);
            QCOMPARE(facade.activeLine(), 0);
            if (facade.desktopRevealProgress() == 1.) {
                tailSample = *p.positionMs;
                break;
            }
        }
        QVERIFY2(tailSample >= 0, "No terminal reveal sample was published before the source interval ended");
        QVERIFY(tailSample < duration);
        QCOMPARE(controller.document().lines[1].startMs, duration);
        QVERIFY(!controller.document().lines[0].endMs);
        p.positionMs = duration;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 1);
        QCOMPARE(facade.desktopCurrentText(), QStringLiteral("next phrase"));
        QCOMPARE(facade.desktopRevealProgress(), 0.);
    }
    void desktopRevealTicksIndependentlyAndFreezesOnPause() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-reveal-clock-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":reveal-clock");
        p.connectionGeneration = p.trackEpoch = 1;
        p.state = PlaybackState::Paused;
        p.positionMs = 2000;
        facade.setSnapshot(p, true);
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:01.000]A\n[00:05.000]B")));
        QSignalSpy reveal(&facade, &AppFacade::desktopRevealChanged);
        QSignalSpy presentation(&facade, &AppFacade::overlayPresentationChanged);
        const QString token = facade.lyrics()->index(0, 0).data(LyricListModel::DocumentToken).toString();
        p.positionMs = 2950;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopRevealProgress(), .5);
        QCOMPARE(reveal.count(), 1);
        QVERIFY(!presentation.isEmpty()); // Substantial accepted correction is a discontinuity.
        presentation.clear();
        reveal.clear();
        facade.setSnapshot(p, true);
        QVERIFY(reveal.isEmpty());
        QVERIFY(presentation.isEmpty());
        QTest::qWait(100);
        QCOMPARE(facade.desktopRevealProgress(), .5);
        p.state = PlaybackState::Playing;
        p.rate = 2;
        facade.setSnapshot(p, true);
        QVERIFY(facade.desktopRevealPlaying());
        QCOMPARE(facade.desktopRevealRate(), 2.);
        presentation.clear();
        QTRY_VERIFY(facade.desktopRevealProgress() > .52);
        QVERIFY(presentation.isEmpty());
        QVERIFY(reveal.count() > 1);
        const qreal expected = qBound(0., (facade.position() - 1350.) / 3200., 1.);
        QVERIFY(qAbs(facade.desktopRevealProgress() - expected) < .04);
        p.state = PlaybackState::Paused;
        facade.setSnapshot(p, false);
        const qreal paused = facade.desktopRevealProgress();
        QTest::qWait(120);
        QCOMPARE(facade.desktopRevealProgress(), paused);
        QVERIFY(!facade.desktopRevealPlaying());
        p.positionMs = 1400;
        ++p.clockGeneration;
        facade.setSnapshot(p, true);
        QVERIFY(facade.desktopRevealProgress() < .02);
        QCOMPARE(facade.lyrics()->index(0, 0).data(LyricListModel::DocumentToken).toString(), token);
        facade.invalidateSynchronization();
        QCOMPARE(facade.desktopRevealProgress(), 0.);
        QCOMPARE(facade.desktopRevealDurationMs(), 0);
        QVERIFY(facade.desktopCurrentText().isEmpty());
    }
    void desktopRevealTranslationRetentionAndClearing() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-reveal-retained-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":reveal-retained");
        p.connectionGeneration = p.trackEpoch = 1;
        p.state = PlaybackState::Paused;
        p.positionMs = 2500;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(QStringLiteral("[00:01.000]A\n[00:02.000]\n[00:03.000]\n[00:09.000]B"),
                                           QStringLiteral("[00:02.000]translation only"));
        document.lines[1].endMs = 3000;
        controller.importDocument(document);
        QCOMPARE(facade.activeLine(), 1);
        QVERIFY(facade.desktopRetained());
        QVERIFY(facade.desktopDimmed());
        QCOMPARE(facade.desktopRevealProgress(), 1.);
        QCOMPARE(facade.desktopRevealDurationMs(), 1000);
        facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        QCOMPARE(facade.desktopCurrentGroup(), -1);
        QCOMPARE(facade.desktopSecondText(), QStringLiteral("translation only"));
        QCOMPARE(facade.desktopRevealProgress(), .5);
        QCOMPARE(facade.desktopRevealDurationMs(), 1000);
        facade.setOverlayMode(AppFacade::SingleLine);
        QCOMPARE(facade.desktopRevealProgress(), 0.);
        facade.setOverlayMode(AppFacade::CurrentAndNext);
        p.positionMs = 4000;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopRevealProgress(), 1.);
        QCOMPARE(facade.activeLine(), 2);
        QCOMPARE(facade.activeOriginal(), QString());
        document.lines[2].endMs = 4500;
        controller.importDocument(document);
        p.positionMs = 4500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopRevealDurationMs(), 0);
        QCOMPARE(facade.desktopRevealProgress(), 0.);
        p.positionMs = 9500;
        p.metadata.durationMs = 10000;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopCurrentText(), QStringLiteral("B"));
        QCOMPARE(facade.desktopRevealProgress(), .5);
        p.positionMs = 10000;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopRevealDurationMs(), 0);
        QVERIFY(facade.desktopCurrentText().isEmpty());
        p.state = PlaybackState::Stopped;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopRevealProgress(), 0.);
    }
    void overlayLockIsQueuedAndRejectsStaleWindows() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-lock-queued-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        qmlRegisterType(QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")), "LyricLinux", 1, 0, "Overlay");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        auto overlay = std::make_unique<OverlayController>(&engine, &facade);
        facade.attachOverlay(overlay.get());
        overlay->capabilityFinished(true);
        overlay->setEnabled(true);
        overlay->setClickThrough(false);
        QVERIFY2(overlay->window(), qPrintable(overlay->error()));
        overlay->setPlacement(25, 25);
        const QPoint placement(overlay->xMargin(), overlay->yMargin());
        QPointer<QQuickWindow> old = overlay->window();
        facade.requestOverlayLock();
        facade.requestOverlayLock();
        QCOMPARE(overlay->window(), old.data());
        QVERIFY(!overlay->clickThrough());
        QCoreApplication::sendPostedEvents(overlay.get(), QEvent::MetaCall);
        QVERIFY(old.isNull());
        QVERIFY(overlay->clickThrough());
        QVERIFY(overlay->window());
        QVERIFY(overlay->window()->flags().testFlag(Qt::WindowTransparentForInput));
        QVERIFY(overlay->window()->flags().testFlag(Qt::WindowDoesNotAcceptFocus));
        QCOMPARE(QPoint(overlay->xMargin(), overlay->yMargin()), placement);
        QVERIFY(QSettings().value(QStringLiteral("overlay/clickThrough")).toBool());
        overlay->setClickThrough(false);
        facade.requestOverlayLock();
        overlay->setEnabled(false);
        QCoreApplication::sendPostedEvents(overlay.get(), QEvent::MetaCall);
        QVERIFY(!overlay->window());
        QVERIFY(!overlay->clickThrough());
        overlay->setEnabled(true);
        facade.requestOverlayLock();
        overlay->setScreenName(overlay->screenName());
        QPointer<QQuickWindow> replacement = overlay->window();
        QCoreApplication::sendPostedEvents(overlay.get(), QEvent::MetaCall);
        QCOMPARE(overlay->window(), replacement.data());
        QVERIFY(!overlay->clickThrough());
        facade.requestOverlayLock();
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:01.000]new document")));
        QCoreApplication::sendPostedEvents(overlay.get(), QEvent::MetaCall);
        QVERIFY(!overlay->clickThrough());
        facade.requestOverlayLock();
        old = overlay->window();
        overlay.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QVERIFY(old.isNull());
        QVERIFY(!QSettings().value(QStringLiteral("overlay/clickThrough")).toBool());
    }
    void desktopBlankProjectionPreservesRawTimeline_data() {
        QTest::addColumn<int>("gap");
        QTest::addColumn<bool>("translatedMode");
        for (int gap : {7999, 8000, 8001})
            for (bool translated : {false, true})
                QTest::newRow(qPrintable(QStringLiteral("%1-%2").arg(gap).arg(translated))) << gap << translated;
    }
    void desktopBlankProjectionPreservesRawTimeline() {
        QFETCH(int, gap);
        QFETCH(bool, translatedMode);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-blank-projection-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":blank-projection");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Blank projection");
        p.state = PlaybackState::Paused;
        p.positionMs = 1000;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(
            QStringLiteral("[00:00.000]\n[00:01.000] A \n[00:02.000]\n[00:02.300]\n[00:10.000]B\n[00:12.000]"));
        document.lines[1].original = {QString(), QStringLiteral(" A "), QStringLiteral(" \t"), QStringLiteral("Group")};
        document.lines[3].original = {QStringLiteral(" \t"), QString()};
        document.lines[4].startMs = 1000 + gap;
        document.lines[3].endMs = 1000 + gap;
        controller.importDocument(document);
        if (translatedMode)
            facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        facade.desktopStyle()->setFontSize(72);
        facade.desktopStyle()->setShadowBlur(1);
        facade.desktopStyle()->setShadowOffsetX(24);
        facade.desktopStyle()->setShadowOffsetY(-24);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *current = root->findChild<QQuickItem *>(QStringLiteral("overlayCurrentOriginal"));
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(window && current && second);
        window->show();
        QTest::qWait(20);
        const int height = window->height();
        const QString token = facade.lyrics()->index(1, 0).data(LyricListModel::DocumentToken).toString();
        QCOMPARE(facade.nextOriginal(), QStringLiteral("B"));
        QCOMPARE(facade.desktopCurrentText(), QStringLiteral(" A  / Group"));
        QCOMPARE(facade.activeOriginal(), document.lines[1].original.join(u'\n'));
        QCOMPARE(facade.desktopCurrentGroup(), 1);
        QCOMPARE(facade.desktopPreviewGroup(), 4);
        QVERIFY(!facade.desktopDimmed()); // A long original is never dimmed before the blank.
        p.positionMs = 2000;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 2);
        QVERIFY(facade.activeOriginal().isEmpty());
        QVERIFY(facade.desktopRetained());
        QCOMPARE(facade.desktopDimmed(), gap >= 8000);
        QCOMPARE(facade.desktopCurrentGroup(), 1);
        QCOMPARE(facade.desktopPreviewGroup(), 4);
        QCOMPARE(facade.desktopSecondText(), QStringLiteral("B"));
        QCOMPARE(current->property("text").toString(), facade.desktopCurrentText());
        QCOMPARE(current->property("color").value<QColor>(),
                 gap >= 8000 ? facade.desktopStyle()->inactiveColor() : facade.desktopStyle()->activeColor());
        QCOMPARE(second->property("color").value<QColor>(), facade.desktopStyle()->inactiveColor());
        QVERIFY(!root->property("handoffRunning").toBool());
        QCOMPARE(window->height(), height);
        QVERIFY(second->mapToScene(QPointF(0, second->height())).y() <= height - 60);
        QSignalSpy presentation(&facade, &AppFacade::overlayPresentationChanged);
        p.positionMs = 2300;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 3);
        QCOMPARE(facade.activeOriginal(), document.lines[3].original.join(u'\n'));
        QCOMPARE(presentation.count(), 0); // Consecutive markers do not disturb a displayed pair.
        QTest::qWait(60);
        QCOMPARE(facade.activeLine(), 3);
        QCOMPARE(facade.position(), 2300);
        QCOMPARE(facade.lyrics()->index(1, 0).data(LyricListModel::DocumentToken).toString(), token);
        QCOMPARE(facade.lyrics()->index(4, 0).data(LyricListModel::StartMs).toLongLong(), 1000 + gap);
        controller.setAdvance(100);
        QCOMPARE(facade.desktopDimmed(), gap >= 8000); // Advance changes activation, not source gap length.
        p.positionMs = 900 + gap;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 4);
        QCOMPARE(facade.desktopCurrentText(), QStringLiteral("B"));
        QVERIFY(!facade.desktopRetained());
        QVERIFY(!facade.desktopDimmed());
        QCOMPARE(current->property("color").value<QColor>(), facade.desktopStyle()->activeColor());
        // Latin-only text keeps font fallback metrics identical between rows.
        QCOMPARE(window->height(), height);
        p.positionMs = 11900;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 5);
        QVERIFY(facade.desktopCurrentText().isEmpty());
        QVERIFY(facade.desktopSecondText().isEmpty());
        controller.setAdvance(0);
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopCurrentGroup(), -1);
        QCOMPARE(facade.desktopPreviewGroup(), 1);
        QVERIFY(!facade.desktopRetained());
        QCOMPARE(facade.desktopSecondText(), QStringLiteral(" A  / Group"));
    }
    void desktopTranslationOnlyAndExplicitGapsKeepTheirSemantics() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-translation-only-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":translation-only");
        p.metadata.title = QStringLiteral("Translation only");
        p.state = PlaybackState::Paused;
        p.positionMs = 2500;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(QStringLiteral("[00:01]A\n[00:02]\n[00:10]B"));
        document.lines[1].translation = {QStringLiteral("真正的翻译")};
        document.lines[1].endMs = 3000;
        controller.importDocument(document);
        facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        QVERIFY(!facade.desktopOriginalRows());
        QVERIFY(facade.desktopCurrentText().isEmpty());
        QCOMPARE(facade.activeTranslation(), QStringLiteral("真正的翻译"));
        QCOMPARE(facade.desktopSecondText(), facade.activeTranslation());
        facade.desktopStyle()->setTranslationVisible(false);
        QVERIFY(facade.desktopOriginalRows());
        QVERIFY(facade.desktopDimmed());
        QCOMPARE(facade.desktopCurrentText(), QStringLiteral("A"));
        QCOMPARE(facade.activeTranslation(), QStringLiteral("真正的翻译"));
        facade.setOverlayMode(AppFacade::SingleLine);
        QVERIFY(facade.desktopCurrentText().isEmpty());
        QVERIFY(facade.desktopSecondText().isEmpty());
        QVERIFY(!facade.desktopRetained());
        facade.setOverlayMode(AppFacade::CurrentAndNext);
        p.positionMs = 3500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), -1);
        QVERIFY(facade.desktopCurrentText().isEmpty());
        QVERIFY(facade.desktopSecondText().isEmpty());
        p.positionMs = 10500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopCurrentText(), QStringLiteral("B"));
        QVERIFY(facade.desktopSecondText().isEmpty());
        p.metadata.durationMs = 10500;
        facade.setSnapshot(p, true);
        QVERIFY(facade.desktopCurrentText().isEmpty());
        p.metadata.durationMs.reset();
        facade.setSnapshot(p, true);
        facade.invalidateSynchronization();
        QVERIFY(facade.desktopCurrentText().isEmpty());
        p.state = PlaybackState::Stopped;
        facade.setSnapshot(p, true);
        QVERIFY(facade.desktopCurrentText().isEmpty());
    }
    void desktopHandoffUsesProjectedIdentityAcrossSkippedBlanks() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-blank-handoff-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":blank-handoff");
        p.metadata.title = QStringLiteral("Blank handoff");
        p.state = PlaybackState::Playing;
        p.rate = 0.001; // Keep deterministic calibrated steps below the discontinuity threshold.
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        const auto document = LyricParser::parse(
            QStringLiteral("[00:00.000]same\n[00:00.020]\n[00:00.030]\n[00:00.100]same\n[00:00.180]same\n[00:10]last"));
        controller.importDocument(document);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *current = root->findChild<QQuickItem *>(QStringLiteral("overlayCurrentOriginal"));
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(window && current && second);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QSignalSpy presentation(&facade, &AppFacade::overlayPresentationChanged);
        QSignalSpy windowPresentation(&facade, &AppFacade::windowPresentationChanged);
        const QString generation = facade.desktopGeneration();
        p.positionMs = 110;
        facade.setSnapshot(p, true); // One display step skipped both timed blanks.
        QCOMPARE(facade.activeLine(), 3);
        QCOMPARE(facade.desktopCurrentGroup(), 3);
        QCOMPARE(facade.desktopGeneration(), generation);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(presentation.takeFirst().at(0).toBool());
        QVERIFY(root->property("handoffRunning").toBool());
        // QML animations advance on rendered frames; wait for the first frame of
        // the handoff instead of assuming it arrives within a fixed delay.
        QTRY_VERIFY_WITH_TIMEOUT(root->property("handoffProgress").toReal() > 0, 1500);
        QVERIFY(root->property("handoffRunning").toBool());
        QVERIFY(second->y() > 0);
        facade.windowStyle()->setFontSize(40);
        QVERIFY(root->property("handoffRunning").toBool());
        windowPresentation.clear();
        facade.desktopStyle()->setFontWeight(700);
        QVERIFY(!root->property("handoffRunning").toBool());
        QCOMPARE(windowPresentation.count(), 0);
        QVERIFY(facade.desktopGeneration() != generation);
        QCOMPARE(current->property("text").toString(), QStringLiteral("same"));
        // Crossing an unobserved nonblank group with identical text must snap.
        p.positionMs = 0;
        ++p.clockGeneration;
        facade.setSnapshot(p, true);
        presentation.clear();
        p.positionMs = 200;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.desktopCurrentGroup(), 4);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(!presentation.takeFirst().at(0).toBool());
        QVERIFY(!root->property("handoffRunning").toBool());
        // Seek directly into the blank: retained rows are immediate, with no early handoff.
        p.positionMs = 25;
        ++p.clockGeneration;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 1);
        QCOMPARE(facade.desktopCurrentGroup(), 0);
        QCOMPARE(facade.desktopPreviewGroup(), 3);
        QVERIFY(!root->property("handoffRunning").toBool());
        p.positionMs = 110;
        facade.setSnapshot(p, true);
        QVERIFY(root->property("handoffRunning").toBool());
        p.state = PlaybackState::Paused;
        facade.setSnapshot(p, true);
        QVERIFY(!root->property("handoffRunning").toBool());
        QCOMPARE(current->property("text").toString(), facade.desktopCurrentText());
        controller.setAdvance(-100);
        QCOMPARE(facade.desktopCurrentGroup(), 0);
        QVERIFY(!root->property("handoffRunning").toBool());
        facade.setOverlayMode(AppFacade::SingleLine);
        QVERIFY(!second->isVisible());
        facade.setOverlayMode(AppFacade::CurrentAndNext);
        controller.importDocument(document);
        QVERIFY(!root->property("handoffRunning").toBool());
    }
    void overlayPresentationDistinguishesNaturalProgressFromIdentityChanges() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-presentation-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":presentation-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Presentation identity fixture");
        p.state = PlaybackState::Playing;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        const auto document = LyricParser::parse(QStringLiteral("[00:00.00]same\n[00:00.25]same\n[00:10.00]last"));
        controller.importDocument(document);
        QSignalSpy presentation(&facade, &AppFacade::overlayPresentationChanged);
        QTRY_COMPARE(facade.activeLine(), 1);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(presentation.takeFirst().at(0).toBool());
        QSignalSpy display(&facade, &AppFacade::displayChanged);
        // Identical text and index do not make a reloaded document the same presentation.
        controller.importDocument(document);
        QCOMPARE(display.count(), 0);
        QVERIFY(!presentation.isEmpty());
        for (const auto &event : presentation)
            QVERIFY(!event.at(0).toBool());
        presentation.clear();
        ++p.clockGeneration;
        p.positionMs = facade.position();
        facade.setSnapshot(p, true);
        QCOMPARE(display.count(), 0);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(!presentation.takeFirst().at(0).toBool());
        controller.setAdvance(100);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(!presentation.takeFirst().at(0).toBool());
        ++p.connectionGeneration;
        facade.setSnapshot(p, true);
        QVERIFY(!presentation.isEmpty());
        for (const auto &event : presentation)
            QVERIFY(!event.at(0).toBool());
    }
    void overlayAnimationHasIntermediateRowsAndCancelsObsoleteHandoffs() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-animation-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":animation-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Animation frame fixture");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        const auto document = LyricParser::parse(
            QStringLiteral("[00:00.00]<first>\n[00:00.40]second\n[00:00.85]third\n[00:10.00]fourth"));
        controller.importDocument(document);
        facade.desktopStyle()->setFontSize(72);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *current = root->findChild<QQuickItem *>(QStringLiteral("overlayCurrentOriginal"));
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        auto *incoming = root->findChild<QQuickItem *>(QStringLiteral("overlayIncomingOriginal"));
        QVERIFY(window && current && second && incoming);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(40);
        const int height = window->height();
        const qreal stride = second->y();
        p.state = PlaybackState::Playing;
        facade.setSnapshot(p, true);
        QTRY_VERIFY(root->property("handoffRunning").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(root->property("handoffProgress").toReal() > 0, 1500);
        QVERIFY(root->property("handoffRunning").toBool());
        facade.windowStyle()->setFontSize(42);
        facade.windowStyle()->setActiveColor(QColor("#123456"));
        facade.windowStyle()->setTranslationVisible(false);
        QVERIFY(root->property("handoffRunning").toBool());
        const qreal progress = root->property("handoffProgress").toReal();
        QVERIFY(progress > 0 && progress < 1);
        QCOMPARE(current->property("text").toString(), QStringLiteral("<first>"));
        QCOMPARE(second->property("text").toString(), QStringLiteral("second"));
        QCOMPARE(incoming->property("text").toString(), QStringLiteral("third"));
        QVERIFY(current->y() < 0 && current->y() > -stride);
        QVERIFY(second->y() > 0 && second->y() < stride);
        QVERIFY(incoming->y() > stride && incoming->y() < stride * 2);
        QVERIFY(current->opacity() > 0 && current->opacity() < 1);
        QVERIFY(incoming->opacity() > 0 && incoming->opacity() < 1);
        const QColor preview = root->property("previewColor").value<QColor>();
        const QColor highlight = facade.desktopStyle()->activeColor();
        const QColor intermediate = second->property("color").value<QColor>();
        QVERIFY(intermediate != preview && intermediate != highlight);
        QVERIFY(qAbs(intermediate.redF() - (preview.redF() + (highlight.redF() - preview.redF()) * progress)) < 0.005);
        QVERIFY(qAbs(intermediate.greenF() - (preview.greenF() + (highlight.greenF() - preview.greenF()) * progress)) <
                0.005);
        QVERIFY(qAbs(intermediate.blueF() - (preview.blueF() + (highlight.blueF() - preview.blueF()) * progress)) <
                0.005);
        QCOMPARE(window->height(), height);
        QTRY_VERIFY(!root->property("handoffRunning").toBool());
        QCOMPARE(current->property("text").toString(), QStringLiteral("second"));
        QCOMPARE(second->property("text").toString(), QStringLiteral("third"));
        QCOMPARE(current->y(), 0);
        QCOMPARE(second->y(), stride);
        QCOMPARE(current->property("color").value<QColor>(), highlight);
        QCOMPARE(second->property("color").value<QColor>(), preview);
        QTRY_VERIFY(root->property("handoffRunning").toBool());
        // A new document with identical visible strings must cancel the old snapshots.
        controller.importDocument(document);
        QVERIFY(!root->property("handoffRunning").toBool());
        QCOMPARE(current->property("text").toString(), QStringLiteral("third"));
        QCOMPARE(second->property("text").toString(), QStringLiteral("fourth"));
        QVERIFY(!incoming->isVisible());
        QTest::qWait(250);
        QCOMPARE(current->property("text").toString(), facade.activeOriginal());
        QCOMPARE(second->property("text").toString(), facade.nextOriginal());
        QCOMPARE(window->height(), height);
        // Changing modes and then seeking must never resurrect the completed handoff.
        facade.setOverlayMode(AppFacade::SingleLine);
        QVERIFY(!second->isVisible());
        ++p.clockGeneration;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        QCOMPARE(current->property("text").toString(), QStringLiteral("<first>"));
        QVERIFY(!root->property("handoffRunning").toBool());
        facade.setOverlayMode(AppFacade::CurrentAndNext);
        QCOMPARE(second->property("text").toString(), QStringLiteral("second"));
    }
    void overlayCalibrationComparesAcceptedPositionsAtTheSameTime() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-calibration-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":calibration-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Calibration frame fixture");
        p.state = PlaybackState::Playing;
        p.rate = 4;
        p.positionMs = 2000;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(QStringLiteral("[00:00.00]one\n[00:10.00]two\n[00:20.00]three"));
        document.lines[1].startMs = facade.position() + 100;
        document.lines[0].endMs = document.lines[1].startMs;
        controller.importDocument(document);
        QCOMPARE(facade.activeLine(), 0);
        QSignalSpy presentation(&facade, &AppFacade::overlayPresentationChanged);
        // The raw sample is 650ms behind, but its accepted midpoint/rate extrapolation
        // corrects the current position by only 150ms and crosses one adjacent group.
        p.positionSampleTimeMs = monotonicNowMs() - 200;
        p.positionUncertaintyMs = 200;
        p.positionMs = facade.position() - 800 + 150;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 1);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(presentation.takeFirst().at(0).toBool());
        // A real correction cancels even when it stays inside the same group.
        p.positionSampleTimeMs = monotonicNowMs();
        p.positionUncertaintyMs = 0;
        p.positionMs = facade.position() + 700;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 1);
        QCOMPARE(presentation.count(), 1);
        QVERIFY(!presentation.takeFirst().at(0).toBool());
    }
    void overlayRapidAdjacentUpdatesSnapWithoutQueuingRows() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-fast-animation-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":fast-animation-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Fast animation fixture");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        auto document =
            LyricParser::parse(QStringLiteral("[00:00.00]one\n[00:00.30]two\n[00:00.60]three\n[00:05.00]four"));
        document.lines[2].endMs = 950;
        controller.importDocument(document);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *current = root->findChild<QQuickItem *>(QStringLiteral("overlayCurrentOriginal"));
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(window && current && second);
        window->show();
        p.state = PlaybackState::Playing;
        facade.setSnapshot(p, true);
        // Both groups permit a full handoff. Two small accepted calibrations arriving
        // in one event turn must still cancel overlap instead of queuing old rows.
        p.positionMs = 310;
        facade.setSnapshot(p, true);
        QVERIFY(root->property("handoffRunning").toBool());
        p.positionMs = 610;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 2);
        QVERIFY(!root->property("handoffRunning").toBool());
        QCOMPARE(current->property("text").toString(), QStringLiteral("three"));
        QCOMPARE(second->property("text").toString(), QStringLiteral("four"));
        QTest::qWait(250);
        QCOMPARE(current->property("text").toString(), QStringLiteral("three"));
        QVERIFY(!root->property("handoffRunning").toBool());
        QTRY_COMPARE(facade.activeLine(), -1);
        QVERIFY(current->property("text").toString().isEmpty());
        QVERIFY(second->property("text").toString().isEmpty());
        QVERIFY(!root->property("handoffRunning").toBool());
        p.state = PlaybackState::Paused;
        p.positionMs = 5500;
        p.metadata.durationMs = 6000;
        ++p.clockGeneration;
        facade.setSnapshot(p, true);
        QCOMPARE(current->property("text").toString(), QStringLiteral("four"));
        QVERIFY(!second->isVisible());
        const int terminalHeight = window->height();
        p.positionMs = 6000;
        facade.setSnapshot(p, true);
        QVERIFY(current->property("text").toString().isEmpty());
        QVERIFY(second->property("text").toString().isEmpty());
        QCOMPARE(window->height(), terminalHeight);
    }
    void dragCoalescesPointerBatchAndOnlyPersistsFinalPlacement() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-drag-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        qmlRegisterType(QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")), "LyricLinux", 1, 0, "Overlay");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        QSettings().setValue(QStringLiteral("overlay/locked"), true);
        OverlayController overlay(&engine, &facade);
        facade.attachOverlay(&overlay);
        // Offscreen proves sample coalescing/persistence only; native commits have a separate Wayland gate.
        overlay.capabilityFinished(true);
        overlay.setEnabled(true);
        overlay.setClickThrough(false);
        QVERIFY(!QSettings().contains(QStringLiteral("overlay/locked")));
        QVERIFY2(overlay.window(), qPrintable(overlay.error()));
        overlay.setPlacement(32, 32);
        overlay.beginDrag(QPointF(100, 30));
        overlay.updateDrag(QPointF(105, 32));
        overlay.updateDrag(QPointF(110, 34));
        QCOMPARE(overlay.xMargin(), 32);
        QTRY_COMPARE(overlay.xMargin(), 42);
        QCOMPARE(overlay.yMargin(), 36);
        QCOMPARE(QSettings().value(QStringLiteral("overlay/x")).toInt(), 32);
        // Once the surface moved, pointer coordinates return to the initial grab offset.
        overlay.updateDrag(QPointF(100, 30));
        QTRY_COMPARE(overlay.xMargin(), 42);
        overlay.updateDrag(QPointF(105, 32));
        overlay.endDrag();
        QCOMPARE(overlay.xMargin(), 47);
        QCOMPARE(overlay.yMargin(), 38);
        QCOMPARE(QSettings().value(QStringLiteral("overlay/x")).toInt(), 47);
        QCOMPARE(QSettings().value(QStringLiteral("overlay/y")).toInt(), 38);
        overlay.setClickThrough(true);
        overlay.beginDrag(QPointF(100, 30));
        overlay.updateDrag(QPointF(110, 34));
        overlay.endDrag();
        QCOMPARE(overlay.xMargin(), 47);
    }
    void nextOriginalUsesSharedGroupAcrossGapsSeeksAndTerminalTime() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-next-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":next-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Next line fixture");
        p.metadata.durationMs = 10000;
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        auto document = LyricParser::parse(QStringLiteral("[00:01.00]first\n[00:04.00]second\n[00:08.00]last"));
        document.lines[0].endMs = 2000;
        document.lines[1].endMs = 5000;
        document.lines[2].endMs = 9000;
        controller.importDocument(document);
        QVERIFY(facade.activeOriginal().isEmpty());
        QVERIFY(facade.nextOriginal().isEmpty());
        p.positionMs = 1500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeOriginal(), QStringLiteral("first"));
        QCOMPARE(facade.nextOriginal(), QStringLiteral("second"));
        facade.desktopStyle()->setTranslationVisible(false);
        QCOMPARE(facade.nextOriginal(), QStringLiteral("second"));
        QSignalSpy display(&facade, &AppFacade::displayChanged);
        document.lines[1].original = {QStringLiteral("changed upcoming")};
        controller.importDocument(document);
        QCOMPARE(display.count(), 1);
        QCOMPARE(facade.nextOriginal(), QStringLiteral("changed upcoming"));
        p.positionMs = 2500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), -1);
        QVERIFY(facade.nextOriginal().isEmpty());
        p.positionMs = 4500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 1);
        QCOMPARE(facade.nextOriginal(), QStringLiteral("last"));
        p.positionMs = 8500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 2);
        QVERIFY(facade.nextOriginal().isEmpty());
        p.positionMs = 9500;
        facade.setSnapshot(p, true);
        QVERIFY(facade.activeOriginal().isEmpty());
        QVERIFY(facade.nextOriginal().isEmpty());
        p.positionMs = 1500;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeOriginal(), QStringLiteral("first"));
        QCOMPARE(facade.nextOriginal(), QStringLiteral("changed upcoming"));
        facade.invalidateSynchronization();
        QVERIFY(facade.activeOriginal().isEmpty());
        QVERIFY(facade.nextOriginal().isEmpty());
    }
    void overlayModesPersistAndMigrateLegacySingleLine() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-modes-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade initial(&selector, &controller);
        QCOMPARE(initial.overlayMode(), AppFacade::CurrentAndNext);
        QSettings settings;
        settings.setValue(QStringLiteral("view/overlayTwoLines"), false);
        AppFacade single(&selector, &controller);
        QCOMPARE(single.overlayMode(), AppFacade::SingleLine);
        QVERIFY(!single.overlayTwoLines());
        single.setOverlayMode(AppFacade::OriginalAndTranslation);
        AppFacade restarted(&selector, &controller);
        QCOMPARE(restarted.overlayMode(), AppFacade::OriginalAndTranslation);
        QVERIFY(restarted.overlayTwoLines());
        restarted.setOverlayMode(static_cast<AppFacade::OverlayMode>(99));
        QCOMPARE(restarted.overlayMode(), AppFacade::OriginalAndTranslation);
        restarted.setOverlayTwoLines(true);
        QCOMPARE(restarted.overlayMode(), AppFacade::CurrentAndNext);
        settings.setValue(QStringLiteral("view/overlayMode"), -1);
        AppFacade invalid(&selector, &controller);
        QCOMPARE(invalid.overlayMode(), AppFacade::CurrentAndNext);
        for (const auto &value : {QStringLiteral("invalid"), QString()}) {
            settings.setValue(QStringLiteral("view/overlayMode"), value);
            AppFacade malformed(&selector, &controller);
            QCOMPARE(malformed.overlayMode(), AppFacade::CurrentAndNext);
        }
    }
    void desktopResetKeepsBothRowsInsideTheViewport() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-style-reset-geometry-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":style-reset-geometry");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Reset geometry");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        controller.importDocument(
            LyricParser::parse(QStringLiteral("[00:00.00]当前原文 Original\n[00:04.00]下一句 Next"),
                               QStringLiteral("[00:00.00]译文 Translation")));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *current = root->findChild<QQuickItem *>(QStringLiteral("overlayCurrentOriginal"));
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(window && current && second);
        window->show();
        auto *style = facade.desktopStyle();
        style->setFontSize(72);
        style->setShadowBlur(1);
        style->setShadowOpacity(1);
        style->setShadowOffsetX(24);
        style->setShadowOffsetY(-24);
        QTest::qWait(30);
        const auto contained = [](QQuickItem *item) {
            const auto *parent = item->parentItem();
            return parent && item->isVisible() && item->opacity() == 1 && item->height() >= item->implicitHeight() &&
                   item->width() > 0 && item->height() > 0 &&
                   QRectF(0, 0, parent->width(), parent->height())
                       .contains(QRectF(item->x(), item->y(), item->width(), item->height()));
        };
        QTRY_VERIFY(contained(current) && contained(second));
        style->reset();
        facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        facade.windowStyle()->setTranslationVisible(false);
        QTRY_VERIFY(contained(current) && contained(second));
        QCOMPARE(current->property("text").toString(), QStringLiteral("当前原文 Original"));
        QCOMPARE(second->property("text").toString(), QStringLiteral("译文 Translation"));
        const auto currentBounds = current->mapRectToScene(QRectF(0, 0, current->width(), current->height()));
        const auto secondBounds = second->mapRectToScene(QRectF(0, 0, second->width(), second->height()));
        QVERIFY(currentBounds.top() >= 0);
        QVERIFY(currentBounds.bottom() <= secondBounds.top());
        QVERIFY(secondBounds.bottom() <= window->height());
    }
    void overlayRendersTwoOriginalRowsWithoutTranslation() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-overlay-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":overlay-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Two originals fixture");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        controller.importDocument(
            LyricParser::parse(QStringLiteral("[00:00.00]<literal current>\n[00:04.00]next original")));
        facade.desktopStyle()->setFontSize(72);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *current = root->findChild<QQuickItem *>(QStringLiteral("overlayCurrentOriginal"));
        auto *second = root->findChild<QQuickItem *>(QStringLiteral("overlaySecondLine"));
        QVERIFY(current);
        QVERIFY(second);
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window);
        window->show();
        QCOMPARE(current->property("text").toString(), QStringLiteral("<literal current>"));
        QCOMPARE(second->property("text").toString(), QStringLiteral("next original"));
        QVERIFY(second->isVisible());
        QTRY_VERIFY(root->property("height").toInt() >= current->implicitHeight() + second->implicitHeight() + 24);
        facade.desktopStyle()->setTranslationVisible(false);
        QVERIFY(second->isVisible());
        QCOMPARE(second->property("text").toString(), QStringLiteral("next original"));
        facade.setOverlayMode(AppFacade::SingleLine);
        QVERIFY(!second->isVisible());
        facade.setOverlayMode(AppFacade::OriginalAndTranslation);
        QVERIFY(second->isVisible());
        QCOMPARE(second->property("text").toString(), QStringLiteral("next original"));
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:00.00]current\n[00:04.00]next"),
                                                     QStringLiteral("[00:00.00]translated")));
        facade.desktopStyle()->setTranslationVisible(true);
        QVERIFY(second->isVisible());
        QCOMPARE(second->property("text").toString(), QStringLiteral("translated"));
        facade.desktopStyle()->setTranslationVisible(false);
        QVERIFY(second->isVisible());
        QCOMPARE(second->property("text").toString(), QStringLiteral("next"));
        facade.setOverlayMode(AppFacade::CurrentAndNext);
        QVERIFY(second->isVisible());
        QCOMPARE(second->property("text").toString(), QStringLiteral("next"));
        p.positionMs = 5000;
        facade.setSnapshot(p, true);
        QCOMPARE(current->property("text").toString(), QStringLiteral("next"));
        QVERIFY(!second->isVisible());
    }
    void manualWheelBrowsingRemainsUntilFollowIsRequested() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-scroll-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":scroll-fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Scrolling fixture");
        p.state = PlaybackState::Paused;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        QString original;
        for (int i = 0; i < 50; ++i)
            original += QStringLiteral("[00:%1.000]Synthetic line %2\n").arg(i, 2, 10, QChar(u'0')).arg(i);
        controller.importDocument(LyricParser::parse(original));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window);
        QQuickItem *view = nullptr;
        QObject *follow = nullptr;
        for (auto *item : root->findChildren<QQuickItem *>()) {
            if (item->property("followPlayback").isValid())
                view = item;
            if (item->property("text").toString() == QStringLiteral("跟随播放") &&
                item->metaObject()->indexOfSignal("clicked()") >= 0)
                follow = item;
        }
        QVERIFY(view);
        QVERIFY(follow);
        QTest::qWait(100);
        const qreal initialPosition = view->property("contentY").toReal();
        const QPointF point = view->mapToScene(QPointF(view->width() / 2, view->height() / 2));
        QWheelEvent wheel(point, window->mapToGlobal(point), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_VERIFY(!view->property("followPlayback").toBool());
        QTest::qWait(250);
        const qreal browsedPosition = view->property("contentY").toReal();
        QVERIFY(browsedPosition > initialPosition);
        p.positionMs = 30000;
        facade.setSnapshot(p, true);
        QCOMPARE(facade.activeLine(), 30);
        QTest::qWait(250);
        QVERIFY(qAbs(view->property("contentY").toReal() - browsedPosition) < 1);
        QVERIFY(QMetaObject::invokeMethod(follow, "clicked"));
        QTRY_VERIFY(view->property("followPlayback").toBool());
        QTRY_VERIFY(view->property("contentY").toReal() > browsedPosition + 100);
    }
    void resizingWhileFollowingKeepsActiveLyricVisible() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-follow-resize-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":follow-resize");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Follow resize");
        p.state = PlaybackState::Paused;
        p.positionMs = 20000;
        facade.setSnapshot(p, true);
        QString text;
        for (int i = 0; i < 50; ++i)
            text += QStringLiteral("[00:%1.000]第 %2 句 Synthetic lyric\n").arg(i, 2, 10, QChar(u'0')).arg(i);
        controller.importDocument(LyricParser::parse(text));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(window && view);
        const auto activeVisible = [&] {
            QQuickItem *row = nullptr;
            if (!QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 20)) ||
                !row)
                return false;
            const QRectF visibleRow = row->mapRectToItem(view, QRectF(0, 0, row->width(), row->height()));
            return visibleRow.top() >= 0 && visibleRow.bottom() <= view->height();
        };
        QTRY_VERIFY(activeVisible());
        window->resize(640, 400);
        QTest::qWait(300);
        QVERIFY(view->property("followPlayback").toBool());
        QTRY_VERIFY(activeVisible());
        window->resize(1080, 760);
        QTRY_VERIFY(activeVisible());
        QVERIFY(QMetaObject::invokeMethod(view, "suspendFollow"));
        view->setProperty("contentY", 0);
        window->resize(640, 400);
        QTest::qWait(300);
        QVERIFY(!view->property("followPlayback").toBool());
        QVERIFY(!activeVisible());
    }
    void manualPlayerPreferenceSurvivesRestart() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-player-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        const QString service = QStringLiteral("org.mpris.MediaPlayer2.fixture");
        {
            PlayerSelector selector;
            LyricsController controller({});
            AppFacade facade(&selector, &controller);
            facade.selectPlayer(service);
            QCOMPARE(selector.manualService(), service);
        }
        {
            PlayerSelector selector;
            LyricsController controller({});
            AppFacade facade(&selector, &controller);
            QCOMPARE(selector.manualService(), service);
            facade.selectPlayer(QStringLiteral("invalid-service"));
            QCOMPARE(selector.manualService(), service);
            facade.selectPlayer({});
        }
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QVERIFY(selector.manualService().isEmpty());
    }
    void validatesRestoredStyleSettings() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-style-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        QSettings settings;
        settings.setValue(QStringLiteral("view/fontSize"), 9000);
        settings.setValue(QStringLiteral("view/color"), QColor());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QCOMPARE(facade.desktopStyle()->fontSize(), 72);
        QCOMPARE(facade.windowStyle()->fontSize(), 72);
        QVERIFY(facade.desktopStyle()->activeColor().isValid());
        settings.setValue(QStringLiteral("view/desktop/fontSize"), -10);
        AppFacade second(&selector, &controller);
        QCOMPARE(second.desktopStyle()->fontSize(), 12);
        QCOMPARE(second.windowStyle()->fontSize(), 72);
    }
    void displayOnlyNotifiesGroupOrStateChange() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-facade-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot p;
        p.uniqueOwner = QStringLiteral(":fixture");
        p.connectionGeneration = p.trackEpoch = 1;
        p.metadata.title = QStringLiteral("Fixture");
        p.state = PlaybackState::Playing;
        p.positionMs = 0;
        facade.setSnapshot(p, true);
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:00.00]one\n[00:02.00]two"),
                                                     QStringLiteral("[00:00.00]translation")));
        QSignalSpy display(&facade, &AppFacade::displayChanged);
        QSignalSpy position(&facade, &AppFacade::positionChanged);
        QTest::qWait(240);
        QCOMPARE(display.count(), 0);
        QVERIFY(position.count() > 0);
        facade.desktopStyle()->setTranslationVisible(false);
        QCOMPARE(facade.activeTranslation(), QStringLiteral("translation"));
        QCOMPARE(display.count(), 0);
        QTest::qWait(100);
        QCOMPARE(display.count(), 0);
        p.positionMs = 2100;
        facade.setSnapshot(p, true);
        QCOMPARE(display.count(), 1);
        QCOMPARE(facade.activeLine(), 1);
        facade.invalidateSynchronization();
        QCOMPARE(display.count(), 2);
        QCOMPARE(facade.activeLine(), -1);
    }
};
QTEST_MAIN(FacadeTests)
#include "test_facade.moc"
