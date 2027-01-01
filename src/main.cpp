#include "host.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QQmlExpression>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QWheelEvent>

#include "artprovider.h"
#include "desktop.h"
#include "emulators.h"
#include "library.h"
#include "nav.h"
#include "timing.h"

#include <cstring>
#ifdef __GLIBC__
#include <malloc.h>
#endif

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    // It's pressed in the middle of a game, so without all that an interface needs
    for (int i = 1; i < argc; ++i)
        if (const bool overlay = !std::strcmp(argv[i], "--overlay"), record = !std::strcmp(argv[i], "--record"); overlay || record || !std::strcmp(argv[i], "--replay")) {
            QCoreApplication app(argc, argv);
            if (overlay ? Instance::overlay() : record ? Instance::record() : Instance::replay())
                return 0;
            if (overlay)
                Hotkey::clean(); // the key was left behind by one that's gone
            fputs("Pelihalli isn't running.\n", stderr);
            return 1;
        }
    TimedApplication::begin();
    TimedApplication app(argc, argv);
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
    args.addOption({ u"couch"_s, u"Start in couch mode, for a TV and a controller."_s });
    args.addOption({ u"emulators"_s, u"Print which emulators and games for them are found, and quit."_s });
    args.addOption({ u"play"_s, u"Play a game, by its id or its name, without opening the window."_s, u"game"_s });
    args.addOption({ u"list"_s, u"Print the ids and names of the installed games, and quit."_s });
    args.addOption({ u"screenshot"_s, u"Take a screenshot with the Pelihalli that's running, for the game that's on."_s });
    args.addOption({ u"overlay"_s, u"Open or close the overlay over the game that's on."_s });
    args.addOption({ u"replay"_s, u"Save the last while of the game that's on, when instant replay is on."_s });
    args.addOption({ u"record"_s, u"Start or stop recording the game that's on."_s });
    args.process(app);
    if (args.isSet(u"screenshot"_s)) {
        if (Instance::screenshot())
            return 0;
        fputs("Pelihalli isn't running.\n", stderr);
        return 1;
    }
    if (args.isSet(u"emulators"_s)) {
        fputs(Emulators().report().toUtf8().constData(), stdout);
        return 0;
    }

    if (args.isSet(u"list"_s)) {
        Database db;
        if (!db.open(Stores::dataFolder(u"library.db"_s))) {
            fputs(qPrintable(db.error() + u'\n'), stderr);
            return 1;
        }
        for (const Game &g : db.games())
            if (g.installed && !g.hidden && g.kind == "game"_L1 && !g.isLauncher() && !Steam::isTool(g.sourceId, g.name))
                fputs((g.id + u'\t' + g.name + u'\n').toUtf8().constData(), stdout);
        return 0;
    }

    // Closing the window may leave it in the tray; Main.qml decides
    app.setQuitOnLastWindowClosed(false);
    // After a backup was put back, once everything here is gone
    struct Again { ~Again() { if (Archive::again) { Instance::leave(); QProcess::startDetached(Host::file(), {}); } } } startAgain;
    Instance instance;
    const QString game = args.value(u"play"_s);
    if (!instance.begin(game, args.isSet(u"couch"_s)))
        return 0;

    Archive::apply();
    QQuickStyle::setStyle(u"Basic"_s);
    QQmlApplicationEngine engine;
    engine.addImageProvider(u"art"_s, new ArtProvider);
    // The interface is built into the program under qrc:/Pelihalli; without this it's only
    // found when run from the build folder.
    engine.addImportPath(u"qrc:/"_s);
    engine.setInitialProperties({ { u"wantFullscreen"_s, args.isSet(u"fullscreen"_s) }, { u"wantCouch"_s, args.isSet(u"couch"_s) }, { u"firstGame"_s, game } });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    TimedApplication::mark("begins to load");
    engine.load(QUrl(u"qrc:/Pelihalli/qml/Main.qml"_s));
    if (engine.rootObjects().isEmpty())
        return 1;
    Host::tidy();
    TimedApplication::mark("loaded");
    // In the tray, or out of the way of a game, its pictures don't take the graphics card's memory.
    // They're still here, so they only have to be handed over again.
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first())) {
        window->setPersistentSceneGraph(false);
        QObject::connect(window, &QQuickWindow::sceneGraphInvalidated, window, [] { TimedApplication::mark("pictures handed back"); }, Qt::DirectConnection);
        QObject::connect(window, &QWindow::visibleChanged, window, [window](bool visible) {
            if (visible)
                return;
            window->releaseResources();
            QTimer::singleShot(1000, window, [window] {
#ifdef __GLIBC__
                if (!window->isVisible())
                    ::malloc_trim(0); // what's free goes back to the system
#endif
            });
        }, Qt::QueuedConnection);
    }
    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()))
        QObject::connect(window, &QQuickWindow::frameSwapped, &app, [] { TimedApplication::mark("first frame"); }, Qt::SingleShotConnection);
    if (auto *lib = engine.singletonInstance<Library *>(u"Pelihalli"_s, u"Library"_s))
        QObject::connect(lib, &Library::scanningChanged, &app, [lib] { if (!lib->scanning()) TimedApplication::mark("looked through the games"); });
    QObject::connect(&instance, SIGNAL(showAsked()), engine.rootObjects().first(), SLOT(present()));
    QObject::connect(&instance, SIGNAL(screenshotAsked()), engine.rootObjects().first(), SLOT(takeScreenshot()));
    QObject::connect(&instance, SIGNAL(overlayAsked()), engine.rootObjects().first(), SLOT(toggleOverlay()));
    QObject::connect(&instance, SIGNAL(recordAsked()), engine.rootObjects().first(), SLOT(toggleRecording()));
    QObject::connect(&instance, SIGNAL(replayAsked()), engine.rootObjects().first(), SLOT(saveReplay()));
    QObject::connect(&instance, SIGNAL(couchAsked()), engine.rootObjects().first(), SLOT(showCouch()));
    QObject::connect(&instance, &Instance::playAsked, &app, [window = engine.rootObjects().first()](const QString &game) {
        QMetaObject::invokeMethod(window, "playNamed", Q_ARG(QVariant, game));
    });

    // For testing: PELIHALLI_KEYS="Down Return wheel:-2 wait:500 shot:/tmp/a.png" presses keys
    // as a controller would, turns the wheel, has an achievement unlock, saves pictures of the window, and quits at the end.
    const QStringList script = qEnvironmentVariable("PELIHALLI_KEYS").split(u' ', Qt::SkipEmptyParts);
    if (!script.isEmpty()) {
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QObject *input = engine.singletonInstance<QObject *>(u"Pelihalli"_s, u"Input"_s);
        win->requestActivate();
        auto *timer = new QTimer(&app);
        QObject::connect(timer, &QTimer::timeout, &app, [=, from = &engine, i = 0]() mutable {
            if (i >= script.size()) {
                QCoreApplication::exit();
                return;
            }
            const QString step = script.at(i++);
            timer->setInterval(90);
            if (step.startsWith("wait:"_L1))
                timer->setInterval(step.mid(5).toInt());
            else if (step.startsWith("wheel:"_L1)) { // notches, the way a mouse on Wayland sends them
                const int n = step.mid(6).toInt();
                const QPointF at(win->width() * 0.6, win->height() * 0.6);
                QWheelEvent e(at, win->mapToGlobal(at), QPoint(0, 15 * n), QPoint(0, 120 * n), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(win, &e);
            } else if (step.startsWith("size:"_L1))
                win->resize(step.section(u':', 1, 1).toInt(), step.section(u':', 2, 2).toInt());
            else if (step.startsWith("achieve"_L1)) // or "achieve:rare"
                from->singletonInstance<Library *>(u"Pelihalli"_s, u"Library"_s)->sampleAchievement(step.endsWith("rare"_L1));
            else if (step == "focus"_L1) { // says what has it
                const QQuickItem *f = win->activeFocusItem();
                qInfo("FOCUS %s%s", f ? f->metaObject()->className() : "nothing", f && f == win->contentItem() ? " (the window itself)" : f && !f->isVisible() ? " (can't be seen)" : "");
#ifdef PELIHALLI_TRYING // cmake -DPELIHALLI_TRYING=ON
            } else if (step.startsWith("do:"_L1)) { // something in Main.qml's words, with ~ for spaces
                QQmlExpression e(qmlContext(win), win, step.mid(3).replace(u'~', u' '));
                e.evaluate();
                if (e.hasError())
                    qInfo("DO %s", qPrintable(e.error().toString()));
            } else if (step.startsWith("reach:"_L1)) { // what the arrow keys can't get to from here
                QQmlExpression page(qmlContext(win), win, u"couch ? couchLoader.item : gameShown ? gamePage.get() : inLibrary ? library : other()"_s);
                QQuickItem *at = win->activeFocusItem(), *scope = page.evaluate().value<QQuickItem *>();
                for (QQuickItem *i = at; i; i = i->parentItem())
                    if (i->inherits("QQuickPopupItem"))
                        scope = i;
                int reached = 0;
                const QStringList missing = Nav::cutOff(scope, at, &reached);
                qInfo("REACH %s: %d of %d from %s", qPrintable(step.mid(6)), reached, int(reached + missing.size()), at ? at->metaObject()->className() : "nothing");
                // And what only the mouse can press
                QList<std::pair<QQuickItem *, bool>> look { { scope, false } };
                while (!look.isEmpty()) {
                    auto [item, inside] = look.takeLast();
                    if (!item || !item->isVisible() || !item->isEnabled())
                        continue;
                    if (item->inherits("QQuickMouseArea") && item->property("acceptedButtons").toInt() && item->width() > 0) {
                        const QRectF r = item->mapRectToScene(item->boundingRect());
                        if (!inside)
                            qInfo("REACH   mouse only: %s in %s at %.0f,%.0f %.0fx%.0f", qPrintable(item->parentItem()->property("text").toString()), item->parentItem()->metaObject()->className(), r.x(), r.y(), r.width(), r.height());
                    }
                    for (QQuickItem *c : item->childItems())
                        look << std::pair(c, inside || item->property("navigable").toBool());
                }
                for (const QString &m : missing)
                    qInfo("REACH   not %s", qPrintable(m));
#endif
            } else if (step == "hide"_L1)
                win->hide();
            else if (step == "show"_L1)
                win->show();
            else if (step.startsWith("mark:"_L1))
                TimedApplication::mark(qPrintable(step.mid(5)));
            else if (step.startsWith("backup:"_L1)) // into a folder
                from->singletonInstance<Library *>(u"Pelihalli"_s, u"Library"_s)->archive()->make(step.mid(7), true);
            else if (step.startsWith("restore:"_L1)) { // a file, and then it starts again without these keys
                Archive *a = from->singletonInstance<Library *>(u"Pelihalli"_s, u"Library"_s)->archive();
                QObject::connect(a, &Archive::checked, a, [a] { qunsetenv("PELIHALLI_KEYS"); a->restore(); });
                a->check(step.mid(8));
            } else if (step.startsWith("shot:"_L1))
                win->grabWindow().save(step.mid(5));
            else
                QMetaObject::invokeMethod(input, "press", Q_ARG(int, QKeySequence(step)[0].key()));
        });
        timer->start(1500);
    }
    return app.exec();
}
