#include "app/artworkpalette.h"
#include "app/lyricstyle.h"
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <limits>

using namespace Lyrics;
class AppearanceTest : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("LyricLinuxTests"));
        QCoreApplication::setApplicationName(QStringLiteral("AppearanceTests"));
    }
    void newWindowDefaultsPreserveSavedAppearance() {
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/lyrics-style-new-window-XXXXXX"));
        QVERIFY(dir.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        LyricStyle window("window"), desktop("desktop");
        QCOMPARE(window.fontSize(), 38);
        QCOMPARE(window.fontWeight(), 700);
        QCOMPARE(window.activeColor(), QColor("#ffffff"));
        QCOMPARE(desktop.fontSize(), 28);
        QCOMPARE(desktop.fontWeight(), 600);
        QCOMPARE(desktop.activeColor(), QColor("#f0d68a"));
        // An existing profile's previous defaults are as authoritative as custom values.
        window.setFontSize(28);
        window.setFontWeight(600);
        window.setActiveColor(QColor("#f0d68a"));
        window.setFontFamily("Saved missing family");
        window.setTranslationVisible(false);
        LyricStyle restored("window");
        QCOMPARE(restored.fontSize(), 28);
        QCOMPARE(restored.fontWeight(), 600);
        QCOMPARE(restored.activeColor(), QColor("#f0d68a"));
        QCOMPARE(restored.fontFamily(), QString("Saved missing family"));
        QVERIFY(!restored.translationVisible());
        restored.reset();
        LyricStyle reset("window");
        QCOMPARE(reset.fontSize(), 38);
        QCOMPARE(reset.fontWeight(), 700);
        QCOMPARE(reset.activeColor(), QColor("#ffffff"));
        QCOMPARE(desktop.fontSize(), 28);
    }
    void migrationIsPerKeyAndOneTime() {
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/lyrics-style-migration-XXXXXX"));
        QVERIFY(dir.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("view/fontSize", 48);
        settings.setValue("view/color", QColor("#12abef"));
        settings.setValue("view/translation", false);
        settings.setValue("view/window/fontSize", 36);
        settings.setValue("overlay/x", 123);
        settings.setValue("view/overlayMode", 2);
        LyricStyle window("window"), desktop("desktop");
        QCOMPARE(window.fontSize(), 36);
        QCOMPARE(desktop.fontSize(), 48);
        QCOMPARE(window.activeColor(), QColor("#12abef"));
        QCOMPARE(desktop.activeColor(), window.activeColor());
        QVERIFY(!window.translationVisible() && !desktop.translationVisible());
        QCOMPARE(settings.value("view/appearanceSchemaVersion").toInt(), 1);
        window.reset();
        settings.setValue("view/fontSize", 60);
        settings.remove("view/desktop/fontSize");
        LyricStyle nextWindow("window"), nextDesktop("desktop");
        QCOMPARE(nextWindow.fontSize(), 38);
        QCOMPARE(nextDesktop.fontSize(), 28); // Never reimport legacy after the marker.
        QCOMPARE(settings.value("overlay/x").toInt(), 123);
        QCOMPARE(settings.value("view/overlayMode").toInt(), 2);
        QCOMPARE(settings.value("view/color").value<QColor>(), QColor("#12abef"));
    }
    void editsResetAndRestartStayIndependent() {
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/lyrics-style-isolation-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        LyricStyle window("window"), desktop("desktop");
        QSignalSpy windowChanged(&window, &LyricStyle::changed), desktopChanged(&desktop, &LyricStyle::changed);
        window.setFontSize(40);
        window.setActiveColor(QColor("#abcdef"));
        window.setTranslationVisible(false);
        QCOMPARE(desktopChanged.count(), 0);
        QCOMPARE(desktop.fontSize(), 28);
        desktop.setFontSize(64);
        desktop.setFontWeight(800);
        desktop.setInactiveColor(QColor("#345678"));
        desktop.setTranslationColor(QColor("#ffeedd"));
        desktop.setShadowEnabled(false);
        desktop.setShadowColor(QColor("#123456"));
        desktop.setShadowOpacity(.4);
        desktop.setShadowBlur(.8);
        desktop.setShadowOffsetX(-20);
        desktop.setShadowOffsetY(24);
        QCOMPARE(windowChanged.count(), 3);
        LyricStyle reload("desktop");
        QCOMPARE(reload.fontSize(), 64);
        QCOMPARE(reload.fontWeight(), 800);
        QCOMPARE(reload.inactiveColor(), QColor("#345678"));
        QCOMPARE(reload.translationColor(), QColor("#ffeedd"));
        QCOMPARE(reload.shadowEnabled(), false);
        QCOMPARE(reload.shadowColor(), QColor("#123456"));
        QCOMPARE(reload.shadowOpacity(), .4);
        QCOMPARE(reload.shadowBlur(), .8);
        QCOMPARE(reload.shadowOffsetX(), -20);
        QCOMPARE(reload.shadowOffsetY(), 24);
        const int desktopSignals = desktopChanged.count();
        window.reset();
        QCOMPARE(desktopChanged.count(), desktopSignals);
        QCOMPARE(desktop.fontSize(), 64);
        QCOMPARE(window.fontSize(), 38);
        desktop.reset();
        QCOMPARE(desktop.shadowOpacity(), .65);
        QCOMPARE(desktop.shadowBlur(), .35);
        QCOMPARE(desktop.shadowOffsetX(), 0);
        QCOMPARE(desktop.shadowOffsetY(), 2);
        LyricStyle restored("desktop");
        QCOMPARE(restored.fontSize(), 28);
        QCOMPARE(restored.shadowEnabled(), true);
    }
    void malformedPreferencesAndMissingFontsFallBack() {
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/lyrics-style-validation-XXXXXX"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        QSettings settings;
        settings.setValue("view/fontSize", "garbage");
        settings.setValue("view/color", "not a color");
        settings.setValue("view/translation", "not a boolean");
        settings.setValue("view/desktop/shadowBlur", std::numeric_limits<double>::infinity());
        settings.setValue("view/desktop/shadowOffsetX", -200);
        settings.setValue("view/window/fontWeight", 2000);
        LyricStyle window("window"), desktop("desktop");
        QCOMPARE(window.fontSize(), 38);
        QCOMPARE(window.activeColor(), QColor("#ffffff"));
        QCOMPARE(window.fontWeight(), 900);
        QVERIFY(window.translationVisible());
        QCOMPARE(desktop.shadowBlur(), .35);
        QCOMPARE(desktop.shadowOffsetX(), -24);
        desktop.setShadowBlur(std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(desktop.shadowBlur(), .35);
        desktop.setFontSize(-1);
        QCOMPARE(desktop.fontSize(), 12);
        desktop.setFontSize(200);
        QCOMPARE(desktop.fontSize(), 72);
        desktop.setActiveColor(QColor());
        QCOMPARE(desktop.activeColor(), QColor("#f0d68a"));
        desktop.setFontFamily(QStringLiteral("Missing family for lyric tests 71983"));
        QVERIFY(desktop.fontMissing());
        QVERIFY(!desktop.effectiveFontFamily().isEmpty());
        QVERIFY(desktop.effectiveFontFamily() != desktop.fontFamily());
        LyricStyle missing("desktop");
        QCOMPARE(missing.fontFamily(), desktop.fontFamily());
        const auto fonts = QFontDatabase::families();
        QVERIFY(!fonts.isEmpty());
        desktop.setFontFamily(fonts.first());
        QVERIFY(!desktop.fontMissing());
        QCOMPARE(desktop.effectiveFontFamily(), fonts.first());
    }
    void unwritableMigrationDoesNotClaimSuccess() {
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/lyrics-style-write-failure-XXXXXX"));
        QVERIFY(dir.isValid());
        const QString blocked = dir.filePath(QStringLiteral("ordinary-file"));
        QFile file(blocked);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, blocked);
        QVERIFY(!LyricStyle::migrate());
        LyricStyle style("desktop");
        QVERIFY(!style.persistenceError().isEmpty());
        QVERIFY(!QSettings().contains(QStringLiteral("view/appearanceSchemaVersion")));
        style.setFontSize(48);
        QCOMPARE(style.fontSize(), 48); // In-memory controls remain usable.
        QVERIFY(!style.persistenceError().isEmpty());
    }
    void extractionIsBoundedAndIgnoresTransparentPixels() {
        const auto neutral = ArtworkPalette::extract({});
        QImage image(192, 192, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        QCOMPARE(ArtworkPalette::extract(image), neutral);
        image.fill(Qt::gray);
        QCOMPARE(ArtworkPalette::extract(image), neutral);
        image.fill(QColor("#ff0000"));
        const auto red = ArtworkPalette::extract(image);
        QVERIFY(red != neutral);
        QVERIFY(red.first.valueF() < .25 && red.second.valueF() < .15);
        QVERIFY(red.first.red() > red.first.blue());
        image.fill(QColor("#0000ff"));
        const auto blue = ArtworkPalette::extract(image);
        QVERIFY(blue != red);
        QVERIFY(blue.first.blue() > blue.first.red());
        image.fill(Qt::transparent);
        for (int y = 0; y < 96; ++y)
            for (int x = 0; x < 192; ++x)
                image.setPixelColor(x, y, Qt::red);
        QCOMPARE(ArtworkPalette::extract(image), red);
    }
    void multicolorCoverRetainsTwoActualHues() {
        QImage image(48, 48, QImage::Format_RGB32);
        image.fill(Qt::blue);
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 30; ++x)
                image.setPixelColor(x, y, Qt::red);
        const auto palette = ArtworkPalette::extract(image);
        QVERIFY(palette.first.red() > palette.first.blue());
        QVERIFY(palette.second.blue() > palette.second.red());
        // A one-pixel accent does not turn a monochrome cover into a new hue region.
        image.fill(Qt::red);
        image.setPixelColor(0, 0, Qt::green);
        const auto tinyAccent = ArtworkPalette::extract(image);
        QVERIFY(tinyAccent.second.red() > tinyAccent.second.green());
    }
    void lateArtworkCannotReplaceCurrentIncludingABA() {
        ArtworkPalette palette;
        const QUrl a("file:///a.png"), b("file:///b.png");
        QImage red(48, 48, QImage::Format_RGB32);
        red.fill(Qt::red);
        QImage blue(48, 48, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        palette.reset(a);
        const auto first = palette.generation();
        palette.reset(b);
        QVERIFY(!palette.accept(a, first, red));
        QVERIFY(palette.accept(b, palette.generation(), blue));
        QCOMPARE(palette.primary(), ArtworkPalette::extract(blue).first);
        palette.reset(a);
        QVERIFY(!palette.accept(a, first, red));
        QCOMPARE(palette.primary(), ArtworkPalette::extract({}).first);
        QVERIFY(palette.accept(a, palette.generation(), red));
        palette.reset({});
        QVERIFY(!palette.accept(a, palette.generation() - 1, red));
        QCOMPARE(palette.primary(), ArtworkPalette::extract({}).first);
    }
};
QTEST_MAIN(AppearanceTest)
#include "test_appearance.moc"
