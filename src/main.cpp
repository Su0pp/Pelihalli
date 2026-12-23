#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

#include "artprovider.h"

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setOrganizationName(u"pelihalli"_s);
    app.setApplicationName(u"pelihalli"_s);
    app.setApplicationDisplayName(u"Pelihalli"_s);
    app.setDesktopFileName(u"pelihalli"_s);
    app.setApplicationVersion(QStringLiteral(PROJECT_VERSION_STRING));
    app.setWindowIcon(QIcon::fromTheme(u"pelihalli"_s, QIcon(u":/data/pelihalli.svg"_s)));

    QCommandLineParser args;
    args.setApplicationDescription(u"Your games in one library."_s);
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({ u"fullscreen"_s, u"Start in full screen."_s });
    args.process(app);

    QQuickStyle::setStyle(u"Basic"_s);
    QQmlApplicationEngine engine;
    engine.addImageProvider(u"art"_s, new ArtProvider);
    // The interface is built into the program under qrc:/Pelihalli; without this it's only
    // found when run from the build folder.
    engine.addImportPath(u"qrc:/"_s);
    engine.setInitialProperties({ { u"wantFullscreen"_s, args.isSet(u"fullscreen"_s) } });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(u"qrc:/Pelihalli/qml/Main.qml"_s));
    if (engine.rootObjects().isEmpty())
        return 1;

    // For testing: PELIHALLI_KEYS="Down Return wait:500 shot:/tmp/a.png" presses keys as a
    // controller would, saves pictures of the window, and quits at the end.
    const QStringList script = qEnvironmentVariable("PELIHALLI_KEYS").split(u' ', Qt::SkipEmptyParts);
    if (!script.isEmpty()) {
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QObject *input = engine.singletonInstance<QObject *>(u"Pelihalli"_s, u"Input"_s);
        win->requestActivate();
        auto *timer = new QTimer(&app);
        QObject::connect(timer, &QTimer::timeout, &app, [=, i = 0]() mutable {
            if (i >= script.size()) {
                QCoreApplication::quit();
                return;
            }
            const QString step = script.at(i++);
            timer->setInterval(90);
            if (step.startsWith("wait:"_L1))
                timer->setInterval(step.mid(5).toInt());
            else if (step.startsWith("shot:"_L1))
                win->grabWindow().save(step.mid(5));
            else
                QMetaObject::invokeMethod(input, "press", Q_ARG(int, QKeySequence(step)[0].key()));
        });
        timer->start(1500);
    }
    return app.exec();
}
