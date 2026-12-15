#include "appfacade.h"
#include "desktop/overlaycontroller.h"
#include "media/mediasessionbackend.h"
#include "providers/neteaseprovider.h"
#include "providers/qqmusicprovider.h"
#include "storage/lyricsstore.h"
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QScreen>
#include <QTimer>
#include <memory>
#ifdef Q_OS_WIN
#include <dwmapi.h>
#include <shobjidl_core.h>
#include <windows.h>
#endif

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
#if defined(Q_OS_WIN)
    QCoreApplication::setApplicationName(QStringLiteral("lyric-windows"));
    SetCurrentProcessExplicitAppUserModelID(L"LyricLinux.LyricWindows");
#else
    QCoreApplication::setApplicationName(QStringLiteral("lyric-linux"));
#endif
    QCoreApplication::setOrganizationName(QStringLiteral("LyricLinux"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
#ifndef Q_OS_WIN
    QGuiApplication::setDesktopFileName(QStringLiteral("lyric-linux"));
#endif
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/lyric-linux.svg")));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("diagnostic"),
                      QStringLiteral("Use synthetic lyrics/clock without observing or controlling real players")});
    parser.addOption({QStringLiteral("overlay"), QStringLiteral("Show desktop overlay after capability discovery")});
    parser.addOption(
        {QStringLiteral("quit-after"), QStringLiteral("Exit after milliseconds (diagnostics)"), QStringLiteral("ms")});
    parser.addOption({QStringLiteral("toggle-input-after"),
                      QStringLiteral("Toggle native overlay click-through after milliseconds (diagnostics)"),
                      QStringLiteral("ms")});
    parser.process(app);
    Lyrics::PlayerSelector selector;
    Lyrics::QqMusicProvider qq;
    Lyrics::NeteaseProvider netease;
    QVector<Lyrics::LyricsProvider *> providers;
    if (!parser.isSet(QStringLiteral("diagnostic")))
        providers = {&qq, &netease};
    std::unique_ptr<Lyrics::LyricsStore> store;
    if (!parser.isSet(QStringLiteral("diagnostic")))
        store = std::make_unique<Lyrics::LyricsStore>();
    Lyrics::LyricsController controller(providers, store.get());
    Lyrics::AppFacade facade(&selector, &controller);
    QQmlApplicationEngine engine;
    Lyrics::OverlayController overlay(&engine, &facade);
    facade.attachOverlay(&overlay);
    engine.setInitialProperties({{QStringLiteral("backend"), QVariant::fromValue(&facade)}});
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("LyricLinux"), QStringLiteral("Main"));
    if (auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0))) {
#ifdef Q_OS_WIN
        // Windows 11 dark title bar; ignored on older systems.
        if (auto *native = reinterpret_cast<HWND>(mainWindow->winId())) {
            const BOOL dark = TRUE;
            DwmSetWindowAttribute(native, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        }
#endif
        const auto constrainWindow = [mainWindow] {
            const auto *screen = mainWindow->screen();
            if (!screen || mainWindow->windowState() != Qt::WindowNoState)
                return;
            const QSize available = screen->availableGeometry().size();
            const QSize frame = mainWindow->frameGeometry().size();
            if (frame.width() > available.width() || frame.height() > available.height())
                mainWindow->showMaximized();
        };
        const auto screenConnections = std::make_shared<QVector<QMetaObject::Connection>>();
        const auto watchScreen = [mainWindow, constrainWindow, screenConnections](QScreen *screen) {
            for (const auto &connection : *screenConnections)
                QObject::disconnect(connection);
            screenConnections->clear();
            if (screen) {
                screenConnections->append(
                    QObject::connect(screen, &QScreen::availableGeometryChanged, mainWindow, constrainWindow));
                screenConnections->append(
                    QObject::connect(screen, &QScreen::geometryChanged, mainWindow, constrainWindow));
                screenConnections->append(
                    QObject::connect(screen, &QScreen::logicalDotsPerInchChanged, mainWindow, constrainWindow));
            }
            constrainWindow();
            QTimer::singleShot(0, mainWindow, constrainWindow);
        };
        QObject::connect(mainWindow, &QWindow::screenChanged, mainWindow, watchScreen);
        watchScreen(mainWindow->screen());
    }
    auto media = Lyrics::createMediaSessionBackend(&selector);
    QObject::connect(&facade, &Lyrics::AppFacade::recalibrationRequested, media.get(),
                     &Lyrics::MediaSessionBackend::recalibrate);
    QObject::connect(&facade, &Lyrics::AppFacade::seekRequested, media.get(), &Lyrics::MediaSessionBackend::seekTo);
    QObject::connect(media.get(), &Lyrics::MediaSessionBackend::seekFinished, &facade,
                     &Lyrics::AppFacade::completeSeek);
    QObject::connect(&facade, &Lyrics::AppFacade::transportRequested, media.get(),
                     &Lyrics::MediaSessionBackend::sendTransport);
    QObject::connect(media.get(), &Lyrics::MediaSessionBackend::transportFinished, &facade,
                     &Lyrics::AppFacade::completeTransport);
    if (!parser.isSet(QStringLiteral("diagnostic"))) {
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, &facade,
                         [&facade](Qt::ApplicationState state) {
                             if (state == Qt::ApplicationActive)
                                 facade.invalidateSynchronization();
                         });
    }
    if (parser.isSet(QStringLiteral("diagnostic")))
        facade.diagnostic();
    else
        media->start();
    if (parser.isSet(QStringLiteral("overlay")))
        facade.setOverlayEnabled(true);
    bool valid = false;
    const int quitAfter = parser.value(QStringLiteral("quit-after")).toInt(&valid);
    if (valid && quitAfter > 0)
        QTimer::singleShot(quitAfter, &app, &QCoreApplication::quit);
    const int toggleAfter = parser.value(QStringLiteral("toggle-input-after")).toInt(&valid);
    if (valid && toggleAfter > 0)
        QTimer::singleShot(toggleAfter, &facade, [&facade] { facade.setClickThrough(!facade.clickThrough()); });
    return app.exec();
}
