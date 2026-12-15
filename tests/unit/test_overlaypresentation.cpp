#include "app/appfacade.h"
#include "lyrics/lyricparser.h"
#include <QDir>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace Lyrics;
namespace {
struct OverlayFixture {
    QTemporaryDir temporary{QDir::tempPath() + QStringLiteral("/lyrics-overlay-presentation-XXXXXX")};
    PlayerSelector selector;
    LyricsController controller{{}};
    std::unique_ptr<AppFacade> facade;
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    PlayerSnapshot player;
    QString error;

    OverlayFixture() {
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        facade = std::make_unique<AppFacade>(&selector, &controller);
        player.uniqueOwner = QStringLiteral(":overlay-presentation");
        player.connectionGeneration = player.trackEpoch = 1;
        player.metadata.title = QStringLiteral("Overlay presentation fixture");
        player.state = PlaybackState::Paused;
        player.positionMs = 0;
        facade->setSnapshot(player, true);
    }
    bool open(const QString &original, const QString &translation = {}) {
        controller.importDocument(LyricParser::parse(original, translation));
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_QML_DIR "/Overlay.qml")));
        root.reset(component.createWithInitialProperties({{"backend", QVariant::fromValue(facade.get())}}));
        error = component.errorString();
        if (!root)
            return false;
        window()->show();
        return QTest::qWaitForWindowExposed(window());
    }
    void seek(qint64 position) {
        player.positionMs = position;
        ++player.clockGeneration;
        facade->setSnapshot(player, true);
    }
    QQuickWindow *window() const {
        return qobject_cast<QQuickWindow *>(root.get());
    }
    QQuickItem *item(const char *name) const {
        return root->findChild<QQuickItem *>(QString::fromLatin1(name));
    }
};
qreal offset(QQuickItem *row) {
    return row->property("textOffset").toReal();
}
qreal overflow(QQuickItem *row) {
    return row->property("overflowDistance").toReal();
}
const QString longOriginal =
    QStringLiteral("<b>从开头一直读到最后，保留完整的一句歌词。</b> ABCDEFGHIJKLMNOPQRSTUVWXYZ ").repeated(3);
const QString longTranslation =
    QStringLiteral("Every word remains readable from the beginning to the complete ending. ").repeated(4);
} // namespace

class OverlayPresentationTests : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("LyricLinuxTests"));
        QCoreApplication::setApplicationName(QStringLiteral("OverlayPresentation"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        qmlRegisterUncreatableType<AppFacade>("LyricLinux", 1, 0, "AppFacade", "Test-owned backend");
        qmlRegisterUncreatableType<LyricStyle>("LyricLinux", 1, 0, "LyricStyle", "Test-owned style");
    }
    void literalHeadMiddleTailAndStaticPreview() {
        OverlayFixture f;
        QVERIFY2(
            f.open(QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:04.000]") + longTranslation),
            qPrintable(f.error));
        auto *current = f.item("overlayCurrentOriginal");
        auto *preview = f.item("overlaySecondLine");
        auto *glyphs = current->findChild<QQuickItem *>(QStringLiteral("desktopLyricGlyphs"));
        QVERIFY(current && preview && glyphs);
        QCOMPARE(current->property("text").toString(), longOriginal.trimmed());
        QVERIFY(current->clip());
        QVERIFY(overflow(current) > 0 && overflow(preview) > 0);
        QCOMPARE(glyphs->property("elide").toInt(), 3);      // Text.ElideNone
        QCOMPARE(glyphs->property("wrapMode").toInt(), 0);   // Text.NoWrap
        QCOMPARE(glyphs->property("textFormat").toInt(), 0); // Text.PlainText
        QCOMPARE(offset(current), 0);
        f.seek(1950); // (1950 - 350) / (4000 - 350 - 450) = 1/2.
        QVERIFY(qAbs(offset(current) + overflow(current) / 2) < 0.001);
        QCOMPARE(offset(preview), 0);
        const qreal paused = offset(current);
        QTest::qWait(120);
        QCOMPARE(offset(current), paused);
        f.seek(3550);
        QVERIFY(qAbs(offset(current) + overflow(current)) < 0.001);
        QVERIFY(qAbs(glyphs->x() + glyphs->width() - current->width() + 1) < 0.001);
        f.seek(350);
        QCOMPARE(offset(current), 0);
    }
    void shortRowsStayCenteredAndTranslationUsesOwnDistance() {
        OverlayFixture f;
        f.facade->setOverlayMode(AppFacade::OriginalAndTranslation);
        QVERIFY2(f.open(QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:04.000]Short"),
                        QStringLiteral("[00:00.000]") + longTranslation),
                 qPrintable(f.error));
        auto *current = f.item("overlayCurrentOriginal");
        auto *translation = f.item("overlaySecondLine");
        f.seek(1950);
        QVERIFY(overflow(current) != overflow(translation));
        QVERIFY(qAbs(offset(current) + overflow(current) / 2) < 0.001);
        QVERIFY(qAbs(offset(translation) + overflow(translation) / 2) < 0.001);
        f.seek(4000);
        QCOMPARE(current->property("text").toString(), QStringLiteral("Short"));
        auto *glyphs = current->findChild<QQuickItem *>(QStringLiteral("desktopLyricGlyphs"));
        QCOMPARE(overflow(current), 0);
        QCOMPARE(glyphs->x(), (current->width() - glyphs->width()) / 2);
        f.seek(7900);
        QCOMPARE(offset(current), 0);
        QCOMPARE(glyphs->x(), (current->width() - glyphs->width()) / 2);
    }
    void remeasurePreservesPhaseAcrossStyleWidthAndSingleMode() {
        OverlayFixture f;
        QVERIFY2(f.open(QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:04.000]Next")),
                 qPrintable(f.error));
        f.seek(1950);
        auto *current = f.item("overlayCurrentOriginal");
        const qreal before = overflow(current);
        f.facade->desktopStyle()->setFontSize(72);
        QVERIFY(overflow(current) > before);
        QVERIFY(qAbs(offset(current) + overflow(current) / 2) < 0.001);
        f.window()->setWidth(500);
        QVERIFY(qAbs(offset(current) + overflow(current) / 2) < 0.001);
        f.facade->desktopStyle()->setShadowEnabled(false);
        QVERIFY(qAbs(offset(current) + overflow(current) / 2) < 0.001);
        f.facade->setOverlayMode(AppFacade::SingleLine);
        QVERIFY(qAbs(offset(current) + overflow(current) / 2) < 0.001);
        QVERIFY(!f.item("overlaySecondLine")->isVisible());
        QCOMPARE(current->property("font").value<QFont>().pixelSize(), 72);
    }
    void retainedBlankHoldsTailAndDocumentReplacementRejectsOldMotion() {
        OverlayFixture f;
        const auto source =
            QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:02.000]\n[00:09.000]Next");
        QVERIFY2(f.open(source), qPrintable(f.error));
        auto *current = f.item("overlayCurrentOriginal");
        f.seek(3000);
        QVERIFY(f.facade->desktopRetained());
        QVERIFY(qAbs(offset(current) + overflow(current)) < 0.001);
        const auto generation = f.root->property("presentationGeneration").toString();
        f.controller.importDocument(LyricParser::parse(QStringLiteral("[00:00.000]") + longOriginal +
                                                       QStringLiteral("\n[00:08.000]Different document")));
        QVERIFY(f.root->property("presentationGeneration").toString() != generation);
        QVERIFY(!f.root->property("handoffRunning").toBool());
        QVERIFY(offset(current) < 0 && offset(current) > -overflow(current));
    }
    void handoffCarriesOutgoingOffsetAndPromotesCurrentPhase() {
        OverlayFixture f;
        QVERIFY2(f.open(QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:00.400]") +
                        longTranslation + QStringLiteral("\n[00:01.400]Last")),
                 qPrintable(f.error));
        f.window()->show();
        f.player.state = PlaybackState::Playing;
        f.facade->setSnapshot(f.player, true);
        QTRY_VERIFY(f.root->property("handoffRunning").toBool());
        auto *current = f.item("overlayCurrentOriginal");
        auto *promoted = f.item("overlaySecondLine");
        const qreal outgoing = offset(current);
        QVERIFY(outgoing < 0);
        QCOMPARE(promoted->property("text").toString(), longTranslation.trimmed());
        QTest::qWait(45);
        QCOMPARE(offset(current), outgoing);
        QTRY_VERIFY(!f.root->property("handoffRunning").toBool());
        QCOMPARE(current->property("text").toString(), longTranslation.trimmed());
        QVERIFY(qAbs(offset(current) + overflow(current) * f.root->property("revealProgress").toReal()) < 0.001);
        QVERIFY(offset(current) < 0);
    }
    void interpolationIsBoundedAndPauseStopsItImmediately() {
        OverlayFixture f;
        f.facade->setOverlayMode(AppFacade::OriginalAndTranslation);
        QVERIFY2(f.open(QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:04.000]Next"),
                        QStringLiteral("[00:00.000]") + longTranslation),
                 qPrintable(f.error));
        f.window()->show();
        f.player.positionMs = 1000;
        f.player.state = PlaybackState::Playing;
        f.facade->setSnapshot(f.player, true);
        QTRY_VERIFY(f.root->property("revealRunning").toBool());
        const qreal phase = f.root->property("revealProgress").toReal();
        QVERIFY(phase <= f.facade->desktopRevealProgress());
        auto *current = f.item("overlayCurrentOriginal");
        auto *translation = f.item("overlaySecondLine");
        QVERIFY(qAbs(offset(current) / overflow(current) - offset(translation) / overflow(translation)) < 0.001);
        f.player.positionMs = f.facade->position();
        f.player.state = PlaybackState::Paused;
        f.facade->setSnapshot(f.player, true);
        QVERIFY(!f.root->property("revealRunning").toBool());
        const qreal paused = offset(current);
        QTest::qWait(120);
        QCOMPARE(offset(current), paused);
        f.player.positionMs = 3500;
        f.player.state = PlaybackState::Playing;
        f.facade->setSnapshot(f.player, true);
        QTRY_COMPARE(f.root->property("revealProgress").toReal(), 1);
        QVERIFY(f.facade->position() < 4000);
        QVERIFY(qAbs(offset(current) + overflow(current)) < 0.001);
    }
    void widthChangeRejectsAnObsoleteHandoff() {
        OverlayFixture f;
        QVERIFY2(f.open(QStringLiteral("[00:00.000]") + longOriginal + QStringLiteral("\n[00:00.400]") +
                        longTranslation + QStringLiteral("\n[00:04.000]Last")),
                 qPrintable(f.error));
        f.player.state = PlaybackState::Playing;
        f.facade->setSnapshot(f.player, true);
        QTRY_VERIFY(f.root->property("handoffRunning").toBool());
        f.window()->setWidth(500);
        QTRY_VERIFY_WITH_TIMEOUT(!f.root->property("handoffRunning").toBool(), 80);
        auto *current = f.item("overlayCurrentOriginal");
        QCOMPARE(current->property("text").toString(), longTranslation.trimmed());
        QCOMPARE(current->y(), 0);
        QVERIFY(qAbs(offset(current) + overflow(current) * f.root->property("revealProgress").toReal()) < 0.001);
    }
    void naturalShortIntervalsRenderTailBeforeNextPhrase_data() {
        QTest::addColumn<int>("duration");
        QTest::newRow("250ms") << 250;
        QTest::newRow("600ms") << 600;
    }
    void naturalShortIntervalsRenderTailBeforeNextPhrase() {
        QFETCH(int, duration);
        OverlayFixture f;
        f.facade->desktopStyle()->setShadowEnabled(false);
        const QString text = longOriginal.trimmed() + QStringLiteral("终点");
        QVERIFY2(f.open(QStringLiteral("[00:00.000]") + text +
                        QStringLiteral("\n[00:00.%1]Next").arg(duration, 3, 10, QLatin1Char('0'))),
                 qPrintable(f.error));
        auto *current = f.item("overlayCurrentOriginal");
        auto *glyphs = current->findChild<QQuickItem *>(QStringLiteral("desktopLyricGlyphs"));
        QVERIFY(glyphs && overflow(current) > 0);
        bool terminalObserved = false;
        bool terminalPresentedImmediately = false;
        connect(f.facade.get(), &AppFacade::desktopRevealChanged, this, [&] {
            if (f.facade->desktopCurrentGroup() == 0 && f.facade->desktopRevealProgress() == 1) {
                terminalObserved = true;
                terminalPresentedImmediately =
                    f.root->property("revealProgress").toReal() == 1 && !f.root->property("revealRunning").toBool();
            }
        });
        f.player.state = PlaybackState::Playing;
        f.facade->setSnapshot(f.player, true);
        QElapsedTimer elapsed;
        elapsed.start();
        while (!terminalObserved && elapsed.elapsed() < duration + 100)
            QTest::qWait(1);
        QVERIFY(terminalObserved);
        QVERIFY(terminalPresentedImmediately);
        QCOMPARE(f.facade->desktopCurrentGroup(), 0);
        QVERIFY(f.facade->position() < duration);
        QCOMPARE(current->property("text").toString(), text);
        QCOMPARE(offset(current), -overflow(current));
        QVERIFY(qAbs(glyphs->x() + glyphs->width() - current->width() + 1) < 0.001);
        // The rendered last glyph must be inside the viewport while this phrase is still current.
        const QImage image = f.window()->grabWindow();
        QVERIFY(!image.isNull());
        const QRectF bounds = current->mapRectToScene(QRectF(0, 0, current->width(), current->height()));
        const QColor ink = f.facade->desktopStyle()->activeColor();
        bool terminalInk = false;
        for (int y = qCeil(bounds.top()); y < qFloor(bounds.bottom()); ++y)
            for (int x = qFloor(bounds.right()) - 10; x < qFloor(bounds.right()) - 1; ++x) {
                const QColor pixel = image.pixelColor(x, y);
                terminalInk |= pixel.alpha() > 200 && qAbs(pixel.red() - ink.red()) < 3 &&
                               qAbs(pixel.green() - ink.green()) < 3 && qAbs(pixel.blue() - ink.blue()) < 3;
            }
        QVERIFY(terminalInk);
        QCOMPARE(f.facade->desktopCurrentGroup(), 0);
        QVERIFY(f.facade->position() < duration);
    }
    void briefIntervalSnapsHandoff() {
        OverlayFixture f;
        QVERIFY2(f.open(QStringLiteral("[00:00.000]First\n[00:00.400]") + longOriginal +
                        QStringLiteral("\n[00:00.500]Last")),
                 qPrintable(f.error));
        f.player.state = PlaybackState::Playing;
        f.facade->setSnapshot(f.player, true);
        QTRY_COMPARE(f.facade->activeLine(), 1);
        QVERIFY(!f.root->property("handoffRunning").toBool());
        QCOMPARE(f.item("overlayCurrentOriginal")->property("text").toString(), longOriginal.trimmed());
    }
    void hoverDragAndButtonOwnTheirInputWithoutChangingGeometry_data() {
        QTest::addColumn<bool>("shadow");
        QTest::newRow("shadow") << true;
        QTest::newRow("no-shadow") << false;
    }
    void hoverDragAndButtonOwnTheirInputWithoutChangingGeometry() {
        QFETCH(bool, shadow);
        OverlayFixture f;
        f.facade->desktopStyle()->setShadowEnabled(shadow);
        f.facade->desktopStyle()->setFontSize(72);
        QVERIFY2(f.open(QStringLiteral("[00:00.000]Full height lyric\n[00:08.000]Next")), qPrintable(f.error));
        auto *window = f.window();
        auto *button = f.item("overlayLockButton");
        auto *current = f.item("overlayCurrentOriginal");
        QVERIFY(window && button && current);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const QSize size = window->size();
        const QPoint position = window->position();
        QVERIFY(current->mapToScene(QPointF()).y() >= 36);
        QVERIFY(button->y() + button->height() <= current->mapToScene(QPointF()).y());
        QTest::mouseMove(window, QPoint(100, 20));
        QTRY_VERIFY(f.root->property("chromeVisible").toBool());
        const QPoint buttonPoint = button->mapToScene(QPointF(16, 16)).toPoint();
        QTest::mouseMove(window, buttonPoint);
        QTRY_VERIFY(button->property("hovered").toBool());
        QVERIFY(f.root->property("chromeVisible").toBool());
        QSignalSpy clicked(button, SIGNAL(clicked()));
        QSignalSpy dragChanged(f.root.get(), SIGNAL(dragActiveChanged()));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, buttonPoint);
        QVERIFY(!f.root->property("dragActive").toBool());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, buttonPoint);
        QCOMPARE(clicked.count(), 1);
        QCOMPARE(dragChanged.count(), 0);
        QVERIFY(!button->hasActiveFocus());
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 20));
        QVERIFY(f.root->property("dragActive").toBool());
        QTest::mouseMove(window, QPoint(-10, -10));
        QVERIFY(f.root->property("chromeVisible").toBool());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(-10, -10));
        QTRY_VERIFY(!f.root->property("chromeVisible").toBool());
        QCOMPARE(window->size(), size);
        QCOMPARE(window->position(), position);
    }
};
QTEST_MAIN(OverlayPresentationTests)
#include "test_overlaypresentation.moc"
