// omaproof — a scratchpad for Lean proofs.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

#include "backend.h"
#include "instance.h"
#include "theme.h"
#include "translator.h"

static int signalSockets[2];

int main(int argc, char *argv[]) {
    // Answered before QGuiApplication, which can't start without a display.
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--version") == 0) {
            puts("omaproof " OMAPROOF_VERSION);
            return 0;
        }
        if (qstrcmp(argv[i], "--help") == 0 || qstrcmp(argv[i], "-h") == 0) {
            puts("Usage: omaproof [--help | --version]\n\n"
                 "A scratchpad for Lean proofs. It opens ~/.local/share/omaproof/Scratch.lean,\n"
                 "and runs the Lean named by OMAPROOF_LEAN, or else the one it finds.");
            return 0;
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("omaproof");
    app.setApplicationVersion(OMAPROOF_VERSION);

    // Matches the window to omaproof.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("omaproof");
    app.setWindowIcon(QIcon::fromTheme("omaproof", QIcon(":/omaproof.svg")));

    // A look at the app offscreen must not hand over to the user's own window.
    const QString file = Backend::defaultFile();
    Instance instance(file);
    if (!qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT") && instance.handOver())
        return 0;

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend(&theme, file);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    QObject::connect(&instance, &Instance::raised, &app, [&engine](const QString &token) {
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
            // Where Qt's Wayland plugin looks for it when it asks for the focus.
            qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
            window->requestActivate();
        }
    });
    backend.startLean();

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    // Logging out or shutting down ends the app with a signal. Handlers can do
    // next to nothing, so this one only wakes the event loop, which saves.
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, signalSockets) == 0) {
        auto *asked = new QSocketNotifier(signalSockets[1], QSocketNotifier::Read, &app);
        QObject::connect(asked, &QSocketNotifier::activated, &app, [&backend, asked] {
            asked->setEnabled(false);
            backend.save();
            // Not quit(), which asks the window first: with a question about
            // saving open it would refuse, and hold up the logout.
            QCoreApplication::exit();
        });
        for (int signal : {SIGTERM, SIGINT, SIGHUP})
            std::signal(signal, [](int) {
                const char byte = 0;
                [[maybe_unused]] const ssize_t written = write(signalSockets[0], &byte, 1);
            });
    }

    const int result = app.exec();
    // A launch from here on is a new one's to answer; Lean may take a moment to go.
    instance.release();
    return result;
}
