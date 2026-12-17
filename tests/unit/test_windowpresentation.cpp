#include "app/appfacade.h"
#include "desktop/overlaycontroller.h"
#include "lyrics/lyricparser.h"
#include <QAccessible>
#include <QDir>
#include <QElapsedTimer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>
#include <memory>

using namespace Lyrics;
namespace {
QQuickItem *rowAt(QQuickItem *view, int index) {
    QQuickItem *row = nullptr;
    QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, index));
    return row;
}
QVariantMap savedDesktop() {
    QSettings settings;
    settings.beginGroup(QStringLiteral("view/desktop"));
    QVariantMap result;
    for (const auto &key : settings.allKeys())
        result.insert(key, settings.value(key));
    return result;
}
} // namespace

class WindowPresentationTests : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("LyricLinuxTests"));
        QCoreApplication::setApplicationName(QStringLiteral("WindowPresentation"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        qmlRegisterUncreatableType<LyricStyle>("LyricLinux", 1, 0, "LyricStyle", "Test-owned style");
    }
    void toolbarTogglesRemainBoundAndAvailableAtMinimumSize() {
        qmlRegisterType(QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")), "LyricLinux", 1, 0, "Overlay");
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-toolbar-toggle-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        OverlayController overlay(&engine, &facade);
        facade.attachOverlay(&overlay);
        overlay.capabilityFinished(true);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 640}, {"height", 400}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *display = root->findChild<QQuickItem *>(QStringLiteral("desktopToolbarButton"));
        auto *lock = root->findChild<QQuickItem *>(QStringLiteral("desktopLockToolbarButton"));
        auto *settings = root->findChild<QObject *>(QStringLiteral("lyricsSettingsDialog"));
        auto *settingsDisplay = root->findChild<QObject *>(QStringLiteral("desktopEnableToggle"));
        auto *settingsLock = root->findChild<QObject *>(QStringLiteral("desktopClickThroughToggle"));
        QVERIFY(window && display && lock && settings && settingsDisplay && settingsLock);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto click = [window](QQuickItem *item) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        };
        click(display);
        QTRY_VERIFY(facade.overlayEnabled());
        QVERIFY(!settings->property("visible").toBool());
        QCOMPARE(settingsDisplay->property("checked").toBool(), true);
        click(lock);
        QTRY_VERIFY(!facade.clickThrough());
        QCOMPARE(settingsLock->property("checked").toBool(), false);
        facade.setOverlayEnabled(false);
        facade.setClickThrough(true);
        QTRY_VERIFY(!display->property("checked").toBool());
        QTRY_VERIFY(lock->property("checked").toBool());
        // A saved lock preference remains editable with the overlay hidden.
        click(lock);
        QTRY_VERIFY(!facade.clickThrough());
        QVERIFY(!facade.overlayEnabled());
        click(display);
        QTRY_VERIFY(facade.overlayEnabled());
        PlayerSnapshot longTitle;
        longTitle.metadata.title =
            QStringLiteral("这是一首标题很长的歌曲，用来确认小窗口中的封面与两行歌曲名称不会覆盖底部操作");
        longTitle.metadata.artists = QStringList{QStringLiteral("测试歌手 / Test artist")};
        facade.setSnapshot(longTitle, false);
        const QStringList controls{QStringLiteral("previousTrackButton"),
                                   QStringLiteral("playPauseButton"),
                                   QStringLiteral("nextTrackButton"),
                                   QStringLiteral("desktopToolbarButton"),
                                   QStringLiteral("desktopLockToolbarButton"),
                                   QStringLiteral("correctionButton"),
                                   QStringLiteral("settingsButton"),
                                   QStringLiteral("artworkImage"),
                                   QStringLiteral("songMetadata")};
        for (const QSize size : {QSize(640, 400), QSize(880, 520), QSize(960, 720), QSize(1280, 800)}) {
            window->resize(size);
            QTest::qWait(50);
            QList<QRectF> occupied;
            for (const auto &name : controls) {
                auto *item = root->findChild<QQuickItem *>(name);
                QVERIFY(item);
                if (name != QStringLiteral("artworkImage"))
                    QVERIFY(item->isVisible());
                const QRectF bounds(item->mapToScene(QPointF()), item->size());
                QVERIFY2(QRectF(QPointF(), size).contains(bounds), qPrintable(name));
                for (const auto &other : occupied)
                    QVERIFY2(!bounds.intersects(other), qPrintable(name));
                occupied.append(bounds);
            }
        }
        overlay.capabilityFinished(false);
        QTRY_VERIFY(!display->isEnabled());
        QTRY_VERIFY(!lock->isEnabled());
        const bool before = facade.overlayEnabled();
        click(display);
        QCOMPARE(facade.overlayEnabled(), before);
    }
    void transportIconsActivateAndVisibilityReclaimsCompactSpace() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-icon-controls-XXXXXX"));
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot player;
        player.serviceName = QStringLiteral("org.mpris.MediaPlayer2.iconFixture");
        player.uniqueOwner = QStringLiteral(":icon-fixture");
        player.connectionGeneration = 1;
        player.state = PlaybackState::Paused;
        player.canControl = player.canPlay = player.canPause = player.canGoPrevious = player.canGoNext = true;
        selector.upsert(player);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 640}, {"height", 400}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *play = root->findChild<QQuickItem *>(QStringLiteral("playPauseButton"));
        auto *previous = root->findChild<QQuickItem *>(QStringLiteral("previousTrackButton"));
        auto *next = root->findChild<QQuickItem *>(QStringLiteral("nextTrackButton"));
        auto *settingsButton = root->findChild<QQuickItem *>(QStringLiteral("settingsButton"));
        auto *search = root->findChild<QQuickItem *>(QStringLiteral("correctionButton"));
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        auto *settings = root->findChild<QObject *>(QStringLiteral("lyricsSettingsDialog"));
        QVERIFY(play && previous && next && settingsButton && search && view && settings);
        auto *transport = root->findChild<QQuickItem *>(QStringLiteral("playbackControls"));
        auto *proximity = root->findChild<QQuickItem *>(QStringLiteral("transportProximityArea"));
        QVERIFY(transport && proximity);
        const qreal lyricHeight = view->height();
        QTest::mouseMove(window, QPoint(5, 5));
        QTRY_COMPARE(transport->opacity(), 0.0);
        // Approach without touching a button: the transparent region remains hoverable.
        QTest::mouseMove(window, proximity->mapToScene(QPointF(proximity->width() / 2, 15)).toPoint());
        QTRY_COMPARE(transport->opacity(), 1.0);
        QCOMPARE(view->height(), lyricHeight);
        QTest::mouseMove(window, QPoint(5, 5));
        QTRY_COMPARE(transport->opacity(), 0.0);
        QCOMPARE(view->height(), lyricHeight);
        auto click = [window](QQuickItem *item) {
            QTest::mouseMove(window, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        };
        QSignalSpy requests(&facade, &AppFacade::transportRequested);
        for (auto *item : {previous, play, next}) {
            auto *accessible = QAccessible::queryAccessibleInterface(item);
            QVERIFY(accessible);
            QVERIFY(!accessible->text(QAccessible::Name).isEmpty());
            click(item);
            QVERIFY(facade.transportPending());
            QVERIFY(!play->isEnabled());
            const auto request = requests.last().first().value<TransportRequest>();
            facade.completeTransport(request, true, {});
            QVERIFY(!facade.playbackPlaying());
        }
        QCOMPARE(requests.at(0).first().value<TransportRequest>().action, TransportAction::Previous);
        QCOMPARE(requests.at(1).first().value<TransportRequest>().action, TransportAction::Play);
        QCOMPARE(requests.at(2).first().value<TransportRequest>().action, TransportAction::Next);
        player.state = PlaybackState::Playing;
        selector.upsert(player);
        QTRY_COMPARE(play->property("text").toString(), QStringLiteral("暂停"));
        play->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(requests.last().first().value<TransportRequest>().action, TransportAction::Pause);
        facade.completeTransport(requests.last().first().value<TransportRequest>(), true, {});
        // Actual Tab navigation reaches an opacity-zero action and reveals the row.
        window->contentItem()->forceActiveFocus();
        QTest::mouseMove(window, QPoint(5, 5));
        QTRY_COMPARE(transport->opacity(), 0.0);
        for (int i = 0; i < 20 && !previous->hasActiveFocus(); ++i)
            QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(previous->hasActiveFocus());
        QTRY_COMPARE(transport->opacity(), 1.0);
        QTest::qWait(220);
        QCOMPARE(transport->opacity(), 1.0);
        for (int i = 0; i < 3; ++i)
            QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(search->hasActiveFocus());
        QTRY_COMPARE(transport->opacity(), 0.0);
        // A held pointer press survives leaving the reveal area until release.
        const QPoint previousPoint = previous->mapToScene(QPointF(20, 22)).toPoint();
        QTest::mouseMove(window, previousPoint);
        QTRY_COMPARE(transport->opacity(), 1.0);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, previousPoint);
        QTest::mouseMove(window, QPoint(5, 5));
        QTest::qWait(220);
        QCOMPARE(transport->opacity(), 1.0);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QTRY_COMPARE(transport->opacity(), 0.0);
        QTest::mouseMove(window, previousPoint);
        QTRY_COMPARE(transport->opacity(), 1.0);
        click(previous);
        QVERIFY(facade.transportPending());
        facade.completeTransport(requests.last().first().value<TransportRequest>(), true, {});
        QTest::qWait(220);
        QCOMPARE(transport->opacity(), 1.0);
        QTest::mouseMove(window, QPoint(5, 5));
        QTRY_COMPARE(transport->opacity(), 0.0);
        click(search);
        QTRY_VERIFY(root->property("correctionOpen").toBool());
        root->setProperty("correctionOpen", false);
        QTest::qWait(300);
        click(settingsButton);
        QTRY_VERIFY(settings->property("visible").toBool());
        QCOMPARE(settings->property("section").toInt(), 2);
        auto *visibility = root->findChild<QObject *>(QStringLiteral("showPlaybackControlsToggle"));
        QVERIFY(visibility && visibility->property("checked").toBool());
        QMetaObject::invokeMethod(settings, "close");
        const qreal before = view->height();
        facade.setShowPlaybackControls(false);
        QTRY_VERIFY(!play->isVisible());
        QTRY_VERIFY(view->height() >= before + 50);
        QTest::mouseMove(window, proximity->mapToScene(QPointF(proximity->width() / 2, 15)).toPoint());
        QVERIFY(!play->isVisible());
        QVERIFY(!visibility->property("checked").toBool());
        facade.setShowPlaybackControls(true);
        QTRY_VERIFY(play->isVisible());
        selector.remove(player.serviceName);
        QTRY_VERIFY(!play->isEnabled() && !previous->isEnabled() && !next->isEnabled());
    }
    void footerStatusKeepsOneRowAcrossCapabilitiesTracksAndErrors() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-footer-status-XXXXXX"));
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot player;
        player.serviceName = QStringLiteral("org.mpris.MediaPlayer2.footerFixture");
        player.uniqueOwner = QStringLiteral(":footer-fixture");
        player.connectionGeneration = 1;
        player.state = PlaybackState::Paused;
        player.trackId = QStringLiteral("/track/one");
        player.canControl = player.canPlay = player.canPause = player.canSeek = true;
        selector.upsert(player);
        controller.importDocument(LyricParser::parse(QStringLiteral("[00:00.00]First\n[00:05.00]Second")));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 640}, {"height", 400}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *status = root->findChild<QQuickItem *>(QStringLiteral("footerStatus"));
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(status && view);
        QTRY_VERIFY(facade.canSeek());
        const qreal lyricHeight = view->height();
        QCOMPARE(status->height(), 20.0);
        for (bool canSeek : {false, true, false}) {
            player.canSeek = canSeek;
            selector.upsert(player);
            QTRY_COMPARE(facade.canSeek(), canSeek);
            QCOMPARE(status->height(), 20.0);
            QCOMPARE(view->height(), lyricHeight);
            QCOMPARE(status->property("lineCount").toInt(), 1);
            if (!canSeek)
                QVERIFY(status->property("text").toString().contains(facade.seekHint()));
        }
        player.trackId = QStringLiteral("/track/two");
        selector.upsert(player);
        QSignalSpy requests(&facade, &AppFacade::transportRequested);
        facade.togglePlayback();
        QCOMPARE(requests.count(), 1);
        const QString error = QStringLiteral("播放失败\n请重试\r\n") + QString(200, u'错') + QChar(0x2028);
        facade.completeTransport(requests.first().first().value<TransportRequest>(), false, error);
        QTRY_VERIFY(status->property("text").toString().startsWith(QStringLiteral("播放失败 请重试")));
        const auto text = status->property("text").toString();
        QVERIFY(!text.contains(u'\n') && !text.contains(u'\r') && !text.contains(QChar(0x2028)));
        QVERIFY(status->property("fullStatus").toString().contains(error));
        QVERIFY(status->property("fullStatus").toString().contains(facade.status()));
        QCOMPARE(status->property("lineCount").toInt(), 1);
        QTRY_VERIFY(status->property("truncated").toBool());
        QCOMPARE(status->height(), 20.0);
        QCOMPARE(view->height(), lyricHeight);
        selector.remove(player.serviceName);
        QTRY_VERIFY(status->property("text").toString().contains(facade.seekHint()));
        QCOMPARE(status->height(), 20.0);
        QCOMPARE(view->height(), lyricHeight);
    }
    void emptyStateOffersPreviewSearchWithoutPlayer() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-preview-entry-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 1120}, {"height", 760}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *emptySearch = root->findChild<QQuickItem *>(QStringLiteral("emptySearchButton"));
        auto *retry = root->findChild<QQuickItem *>(QStringLiteral("retryMatchButton"));
        auto *import = root->findChild<QQuickItem *>(QStringLiteral("importLrcButton"));
        auto *searchField = root->findChild<QQuickItem *>(QStringLiteral("lyricSearchField"));
        QVERIFY(emptySearch && retry && import && searchField);
        QVERIFY(emptySearch->isVisible() && emptySearch->isEnabled());
        QVERIFY(!facade.previewing());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          emptySearch->mapToScene(QPointF(emptySearch->width() / 2, emptySearch->height() / 2)).toPoint());
        QTRY_VERIFY(root->property("correctionOpen").toBool());
        QTRY_VERIFY(searchField->hasActiveFocus());
        QVERIFY(!retry->isEnabled());
        QVERIFY(import->isEnabled());
    }
    void settingsWheelReachesPlacementAfterChangingTabs() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-settings-scroll-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 640}, {"height", 400}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *settings = root->findChild<QObject *>(QStringLiteral("lyricsSettingsDialog"));
        auto *scroll = root->findChild<QQuickItem *>(QStringLiteral("settingsScroll"));
        auto *placement = root->findChild<QQuickItem *>(QStringLiteral("desktopVerticalPosition"));
        QVERIFY(window && settings && scroll && placement);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QElapsedTimer eventTime;
        eventTime.start();
        for (int section : {0, 1}) {
            QVERIFY(settings->setProperty("section", section));
            QVERIFY(QMetaObject::invokeMethod(settings, "open"));
            QTest::qWait(300);
            const QPointF point = scroll->mapToScene(QPointF(20, scroll->height() / 2));
            QTest::mouseMove(window, QPoint(5, 5));
            QTest::mouseMove(window, point.toPoint());
            QTest::qWait(100);
            for (int i = 0; i < 40; ++i) {
                QWheelEvent wheel(point, window->mapToGlobal(point), QPoint(), QPoint(0, -120), Qt::NoButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                // Real input advances time; timestamp zero makes Qt retain the previous wheel burst.
                wheel.setTimestamp(eventTime.elapsed());
                QCoreApplication::sendEvent(window, &wheel);
                QTest::qWait(30);
            }
            QTest::qWait(300);
            auto *flickable = scroll->property("contentItem").value<QQuickItem *>();
            QVERIFY(flickable);
            QVERIFY2(flickable->property("atYEnd").toBool(), qPrintable(QString::number(section)));
            if (section == 1) {
                const QRectF bounds(placement->mapToItem(scroll, QPointF()), placement->size());
                QVERIFY(QRectF(QPointF(), scroll->size()).contains(bounds));
            }
            QVERIFY(QMetaObject::invokeMethod(settings, "close"));
            QTest::qWait(250);
        }
    }
    void playerSelectorKeepsKeyboardAndExternalSelection() {
        QAccessible::setActive(true);
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-toolbar-player-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        PlayerSnapshot player;
        player.serviceName = QStringLiteral("org.mpris.MediaPlayer2.AVeryLongPlayerNameForElision");
        player.uniqueOwner = QStringLiteral(":toolbar-player");
        selector.upsert(player);
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 640}, {"height", 400}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *combo = root->findChild<QQuickItem *>(QStringLiteral("playerSelector"));
        auto *popup = combo ? combo->property("popup").value<QObject *>() : nullptr;
        QVERIFY(window && combo && popup);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *settings = root->findChild<QObject *>(QStringLiteral("lyricsSettingsDialog"));
        QVERIFY(settings);
        QVERIFY(!combo->isVisible());
        QVERIFY(settings->setProperty("section", 2));
        QVERIFY(QMetaObject::invokeMethod(settings, "open"));
        QTRY_VERIFY(combo->isVisible());
        combo->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(popup->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_End);
        auto *popupList = popup->property("contentItem").value<QObject *>();
        QVERIFY(popupList);
        QTRY_VERIFY(popupList->property("currentItem").value<QObject *>());
        auto *choice = popupList->property("currentItem").value<QObject *>();
        auto *accessible = QAccessible::queryAccessibleInterface(choice);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), player.serviceName.section(u'.', 3));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(selector.manualService(), player.serviceName);
        QTRY_VERIFY(!popup->property("visible").toBool());
        selector.selectAutomatic();
        QTRY_COMPARE(combo->property("currentIndex").toInt(), 0);
        QStringList additionalPlayers;
        for (int i = 0; i < 13; ++i) {
            auto extra = player;
            extra.serviceName = QStringLiteral("org.mpris.MediaPlayer2.zzz_player_%1").arg(i, 2, 10, QLatin1Char('0'));
            additionalPlayers.append(extra.serviceName);
            selector.upsert(extra);
        }
        facade.selectPlayer(player.serviceName);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          combo->mapToScene(QPointF(combo->width() / 2, combo->height() / 2)).toPoint());
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_End);
        QTRY_COMPARE(combo->property("highlightedIndex").toInt(), 14);
        auto *listItem = qobject_cast<QQuickItem *>(popupList);
        QVERIFY(listItem);
        auto currentChoiceVisible = [listItem] {
            auto *current = listItem->property("currentItem").value<QQuickItem *>();
            return current && QRectF(QPointF(), listItem->size())
                                  .contains(QRectF(current->mapToItem(listItem, QPointF()), current->size()));
        };
        QTRY_VERIFY_WITH_TIMEOUT(currentChoiceVisible(), 200);
        auto *lastChoice = listItem->property("currentItem").value<QQuickItem *>();
        QVERIFY(lastChoice);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          lastChoice->mapToScene(QPointF(lastChoice->width() / 2, lastChoice->height() / 2)).toPoint());
        QTRY_COMPARE(selector.manualService(), additionalPlayers.last());
        selector.selectAutomatic();
        for (const auto &service : additionalPlayers)
            selector.remove(service);
        selector.remove(player.serviceName);
        QTRY_COMPARE(combo->property("count").toInt(), 1);
        QCOMPARE(combo->property("currentText").toString(), QStringLiteral("自动选择播放器"));
    }
    void presetIsExplicitPersistentAndWindowOnly() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-window-preset-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        facade.windowStyle()->setFontFamily(QStringLiteral("Fixture Missing Family"));
        facade.windowStyle()->setFontSize(51);
        facade.windowStyle()->setActiveColor(QColor("#ee3388"));
        facade.windowStyle()->setTranslationVisible(false);
        facade.desktopStyle()->setFontSize(67);
        facade.desktopStyle()->setShadowOffsetX(19);
        const auto desktop = savedDesktop();
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{"backend", QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        QCOMPARE(facade.windowStyle()->fontSize(), 51);
        QCOMPARE(facade.windowStyle()->activeColor(), QColor("#ee3388"));
        auto *preset = root->findChild<QObject *>(QStringLiteral("windowImmersivePreset"));
        QVERIFY(preset);
        QVERIFY(QMetaObject::invokeMethod(preset, "clicked"));
        QCOMPARE(facade.windowStyle()->fontSize(), 38);
        QCOMPARE(facade.windowStyle()->fontWeight(), 700);
        QCOMPARE(facade.windowStyle()->activeColor(), QColor(Qt::white));
        QCOMPARE(facade.windowStyle()->inactiveColor(), QColor("#b6becb"));
        QCOMPARE(facade.windowStyle()->translationColor(), QColor("#d6dce5"));
        QCOMPARE(facade.windowStyle()->fontFamily(), QStringLiteral("Fixture Missing Family"));
        QVERIFY(!facade.windowStyle()->translationVisible());
        QCOMPARE(savedDesktop(), desktop);
        AppFacade restored(&selector, &controller);
        QCOMPARE(restored.windowStyle()->fontSize(), 38);
        QCOMPARE(restored.windowStyle()->activeColor(), QColor(Qt::white));
        QCOMPARE(restored.desktopStyle()->fontSize(), 67);
        QCOMPARE(restored.desktopStyle()->shadowOffsetX(), 19);
    }
    void tallLiteralPhraseStartsVisibleAndCanBeBrowsedToItsEnd() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-window-tall-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot player;
        player.uniqueOwner = QStringLiteral(":window-tall");
        player.connectionGeneration = player.trackEpoch = 1;
        player.metadata.title = QStringLiteral("Tall phrase fixture");
        player.state = PlaybackState::Paused;
        player.positionMs = 1000;
        facade.setSnapshot(player, true);
        const QString literal =
            QStringLiteral("<b>听见每一个字，抬头看向远处的天空。</b> A long literal phrase. ").repeated(6);
        controller.importDocument(LyricParser::parse(
            QStringLiteral("[00:00.000]Before\n[00:01.000]") + literal + QStringLiteral("\n[00:10.000]After"),
            QStringLiteral("[00:01.000]A translation that remains reachable.")));
        facade.windowStyle()->setFontSize(72);
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties(
            {{"backend", QVariant::fromValue(&facade)}, {"width", 640}, {"height", 400}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(root.get());
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(window && view);
        QTRY_VERIFY(rowAt(view, 1));
        auto *row = rowAt(view, 1);
        QTRY_VERIFY(row->height() > view->height());
        QTRY_VERIFY(row->mapToItem(view, QPointF()).y() >= 24);
        QTRY_VERIFY(row->mapToItem(view, QPointF()).y() <= 48);
        auto *original = row->findChild<QQuickItem *>(QStringLiteral("windowOriginal"));
        QVERIFY(original);
        QCOMPARE(original->property("text").toString(), literal.trimmed());
        QCOMPARE(original->property("font").value<QFont>().pixelSize(), 72);
        const QPointF point = view->mapToScene(QPointF(view->width() / 2, view->height() / 2));
        QWheelEvent wheel(point, window->mapToGlobal(point), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_VERIFY(!view->property("followPlayback").toBool());
        QVERIFY(QMetaObject::invokeMethod(view, "cancelFlick"));
        view->setProperty("contentY", row->y() + row->height() - view->height() + 32);
        QTRY_VERIFY(row->mapToItem(view, QPointF(0, row->height())).y() < view->height());
        QTest::qWait(500);
        QVERIFY(row->mapToItem(view, QPointF(0, row->height())).y() > 0);
        window->resize(960, 720);
        QTest::qWait(100);
        QVERIFY(!view->property("followPlayback").toBool());
        window->resize(640, 400);
        auto *follow = root->findChild<QObject *>(QStringLiteral("followPlaybackButton"));
        QVERIFY(follow && QMetaObject::invokeMethod(follow, "clicked"));
        QTRY_VERIFY(view->property("followPlayback").toBool());
        QTRY_VERIFY(row->mapToItem(view, QPointF()).y() >= 24);
        QTRY_VERIFY(row->mapToItem(view, QPointF()).y() <= 48);
    }
    void explicitFollowStopsAnActiveFlick() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-window-flick-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot player;
        player.uniqueOwner = QStringLiteral(":window-flick");
        player.metadata.title = QStringLiteral("Flick recovery fixture");
        player.state = PlaybackState::Paused;
        player.positionMs = 0;
        facade.setSnapshot(player, true);
        QStringList lines;
        for (int i = 0; i < 40; ++i)
            lines.append(QStringLiteral("[00:%1.000]Phrase %1").arg(i, 2, 10, QLatin1Char('0')));
        controller.importDocument(LyricParser::parse(lines.join(u'\n')));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{"backend", QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(view);
        QTRY_VERIFY(rowAt(view, 0));
        QVERIFY(QMetaObject::invokeMethod(view, "suspendFollow"));
        view->setProperty("contentY", 500);
        QVERIFY(QMetaObject::invokeMethod(view, "flick", Q_ARG(qreal, 0), Q_ARG(qreal, -1600)));
        QTRY_VERIFY(view->property("flicking").toBool());
        auto *follow = root->findChild<QObject *>(QStringLiteral("followPlaybackButton"));
        QVERIFY(follow && QMetaObject::invokeMethod(follow, "clicked"));
        QVERIFY(!view->property("flicking").toBool());
        QTRY_VERIFY(rowAt(view, 0));
        QTRY_VERIFY(rowAt(view, 0)->mapToItem(view, QPointF()).y() >= 0);
        QTRY_VERIFY(rowAt(view, 0)->mapToItem(view, QPointF()).y() < view->height());
        QTest::qWait(500);
        const qreal settled = view->property("contentY").toReal();
        QTest::qWait(100);
        QCOMPARE(view->property("contentY").toReal(), settled);
    }
    void discontinuityCancelsMotionEvenWithinTheSamePhrase() {
        QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/lyrics-window-motion-XXXXXX"));
        QVERIFY(temporary.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        PlayerSelector selector;
        LyricsController controller({});
        AppFacade facade(&selector, &controller);
        PlayerSnapshot player;
        player.uniqueOwner = QStringLiteral(":window-motion");
        player.connectionGeneration = player.trackEpoch = 1;
        player.metadata.title = QStringLiteral("Motion fixture");
        player.state = PlaybackState::Playing;
        player.positionMs = 0;
        facade.setSnapshot(player, true);
        controller.importDocument(LyricParser::parse(
            QStringLiteral("[00:00.000]First phrase\n[00:00.600]Second phrase\n[00:10.000]Third phrase")));
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Main.qml")));
        std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{"backend", QVariant::fromValue(&facade)}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        auto *view = root->findChild<QQuickItem *>(QStringLiteral("lyricList"));
        QVERIFY(view);
        QTRY_COMPARE(facade.activeLine(), 1);
        ++player.clockGeneration;
        player.positionMs = 700;
        player.state = PlaybackState::Paused;
        facade.setSnapshot(player, true);
        QCOMPARE(facade.activeLine(), 1);
        const qreal settled = view->property("contentY").toReal();
        QTest::qWait(550);
        QCOMPARE(view->property("contentY").toReal(), settled);
        QVERIFY(QMetaObject::invokeMethod(view, "suspendFollow"));
        view->setProperty("contentY", 0);
        player.positionMs = 10000;
        ++player.clockGeneration;
        facade.setSnapshot(player, true);
        QTest::qWait(500);
        QVERIFY(qAbs(view->property("contentY").toReal()) < 0.01);
        QCOMPARE(view->property("currentIndex").toInt(), -1);
        auto *follow = root->findChild<QObject *>(QStringLiteral("followPlaybackButton"));
        QVERIFY(follow && QMetaObject::invokeMethod(follow, "clicked"));
        QTRY_COMPARE(view->property("currentIndex").toInt(), 2);
        QTRY_VERIFY(rowAt(view, 2));
        QTRY_VERIFY(rowAt(view, 2)->mapToItem(view, QPointF()).y() > 0);
    }
};
QTEST_MAIN(WindowPresentationTests)
#include "test_windowpresentation.moc"
