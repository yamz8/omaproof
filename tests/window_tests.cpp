#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>
#include <functional>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

} // namespace

// The real window, driven by keys and clicks.
class WindowTests : public QObject {
    Q_OBJECT

private:
    // The real window on a temp language, theme and scratch file, with the
    // fake Lean: `lean` is what $OMAPROOF_LEAN says, and `run` drives it.
    void withWindow(const QString &file, const QString &lean,
                    const std::function<void(QQuickWindow *, Backend &, QObject *)> &run) {
        QTemporaryDir dir;
        if (lean.isEmpty())
            qunsetenv("OMAPROOF_LEAN");
        else
            qputenv("OMAPROOF_LEAN", lean.toUtf8());
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(&theme, file);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        backend.startLean();
        run(window, backend, window->findChild<QObject *>("editor"));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    static void type(QQuickWindow *window, const QString &text) {
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
    }

    static QString contents(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void windowShowsTheProofAndSavesTheText() {
        QTemporaryDir data;
        const QString file = data.filePath("omaproof/Scratch.lean");
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QVERIFY(editor);
            QVERIFY(editor->property("activeFocus").toBool());
            // The first run opens on an example, with the cursor in its proof.
            QTRY_COMPARE(backend.goals(), QStringList{"case left\n⊢ line 5 column 13"});
            auto *goal = item(window->contentItem(), "goal");
            QVERIFY(goal);
            QVERIFY(goal->property("text").toString().contains("line 5 column 13"));
            // Opening the app writes nothing.
            QVERIFY(!QFile::exists(file));

            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            type(window, "example : \\forall x, sorry");
            QTRY_COMPARE(editor->property("text").toString(), QString("example : ∀ x, sorry"));
            QTRY_COMPARE(backend.warnings(), 1);
            QTRY_COMPARE(item(window->contentItem(), "status")->property("text").toString(), QString("1 warning"));
            QVERIFY(item(window->contentItem(), "message"));
            QTRY_COMPARE(contents(file), QString("example : ∀ x, sorry"));

            QTest::keyClick(window, Qt::Key_F8);
            QCOMPARE(editor->property("cursorPosition").toInt(), 15);
            QTest::keyClick(window, Qt::Key_Slash, Qt::ControlModifier);
            QCOMPARE(editor->property("text").toString(), QString("-- example : ∀ x, sorry"));
            QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(editor->property("text").toString(), QString("example : ∀ x, sorry"));
        });
    }

    void windowAnswersTheHelpKey() {
        QTemporaryDir data;
        withWindow(data.filePath("Scratch.lean"), FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *editor) {
            auto *help = window->findChild<QObject *>("help");
            QTest::keyClick(window, Qt::Key_F1);
            QTRY_VERIFY(help->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_F1);
            QTRY_VERIFY(!help->property("visible").toBool());
            QTest::keyClick(window, Qt::Key_F1);
            QTRY_VERIFY(help->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!help->property("visible").toBool());
            // The keyboard goes back to the text.
            QTRY_VERIFY(editor->property("activeFocus").toBool());
        });
    }

    void windowExplainsAMissingLean() {
        QTemporaryDir data;
        // A home and a PATH without Lean, rather than the ones of whoever runs this.
        const QByteArray home = qgetenv("HOME"), path = qgetenv("PATH");
        const auto restore = qScopeGuard([&] { qputenv("HOME", home); qputenv("PATH", path); });
        qputenv("HOME", data.path().toUtf8());
        qputenv("PATH", data.path().toUtf8());
        withWindow(data.filePath("Scratch.lean"), {},
                   [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            auto *setup = item(window->contentItem(), "setup");
            QVERIFY(setup && setup->isVisible());
            QCOMPARE(item(setup, "setupTitle")->property("text").toString(), QString("Lean isn't installed"));
            QVERIFY(item(setup, "setupText")->property("text").toString().contains("elan-init.sh"));
            // The keyboard reaches the buttons, and Escape goes back.
            QTest::keyClick(window, Qt::Key_F6);
            QVERIFY(item(setup, "copyCommand")->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Return);
            QVERIFY(QGuiApplication::clipboard()->text().contains("elan-init.sh"));
            QTest::keyClick(window, Qt::Key_Escape);
            QVERIFY(editor->property("activeFocus").toBool());
            // Installing it is noticed, a folder at a time, as elan makes them.
            QVERIFY(QDir(data.path()).mkpath(".elan"));
            QTest::qWait(50);
            QVERIFY(QDir(data.path()).mkpath(".elan/bin"));
            QTest::qWait(50);
            // elan's own lean, which fails until there is a toolchain.
            const QString lean = data.filePath(".elan/bin/lean");
            QVERIFY(write(lean, "#!/bin/sh\n[ -d \"$HOME/.elan/toolchains/one\" ] && exec " FAKE_LEAN
                                "\necho no default toolchain >&2\nexit 1\n"));
            QFile::setPermissions(lean, QFile::ReadOwner | QFile::ExeOwner);
            QTRY_COMPARE(backend.lean(), QString("failed"));
            QVERIFY(QDir(data.path()).mkpath(".elan/toolchains/one"));
            QTRY_COMPARE(backend.lean(), QString("ready"));
            QVERIFY(!setup->isVisible());
        });
    }

    void windowAsksBeforeOverwritingAnotherVersion() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QCOMPARE(editor->property("text").toString(), QString("mine"));
            QVERIFY(write(file, "theirs"));
            type(window, "!");
            QTRY_COMPARE(backend.saveProblem(), QString("changed"));
            QCOMPARE(contents(file), QString("theirs"));
            // Closing would lose the text, so the window stays.
            QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
            QVERIFY(window->isVisible());

            auto *banner = item(window->contentItem(), "saveBanner");
            QVERIFY(banner->isVisible());
            // The refused quit left the keyboard on the first answer.
            QVERIFY(item(banner, "takeTheirs")->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Return);
            QVERIFY(editor->property("activeFocus").toBool());
            QCOMPARE(editor->property("text").toString(), QString("theirs"));
            QVERIFY(backend.saveProblem().isEmpty());
            type(window, "?");
            QTRY_COMPARE(contents(file).size(), 7);
            QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
            QTRY_VERIFY(!window->isVisible());
        });
    }

    void windowKeepsThisTextWhenAsked() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *) {
            QVERIFY(write(file, "theirs"));
            type(window, "!");
            QTRY_COMPARE(backend.saveProblem(), QString("changed"));
            QTest::keyClick(window, Qt::Key_F6);
            QTest::keyClick(window, Qt::Key_Tab);
            QVERIFY(item(window->contentItem(), "keepMine")->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(contents(file), QString("mine!"));
            QVERIFY(backend.saveProblem().isEmpty());
        });
    }

    void windowNeverLosesTheTextToALostFile() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            const auto answer = [&](const char *button) {
                return QMetaObject::invokeMethod(item(window->contentItem(), button), "clicked");
            };
            // Changed to something that can't be loaded: keeping this text is still offered.
            QVERIFY(write(file, QByteArray::fromHex("fffe00")));
            type(window, "!");
            QTRY_COMPARE(backend.saveProblem(), QString("changed"));
            QVERIFY(answer("takeTheirs"));
            QCOMPARE(editor->property("text").toString(), QString("mine!"));
            QCOMPARE(backend.saveProblem(), QString("changed"));
            QVERIFY(item(window->contentItem(), "keepMine")->isVisible());
            // Then deleted: there is nothing to load, so this text is saved.
            QVERIFY(QFile::remove(file));
            QVERIFY(answer("takeTheirs"));
            QCOMPARE(editor->property("text").toString(), QString("mine!"));
            QCOMPARE(contents(file), QString("mine!"));
            QVERIFY(backend.saveProblem().isEmpty());
        });
    }

    void tryingAgainAsksAboutAVersionNobodySaw() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *) {
            QFile::setPermissions(data.path(), QFile::ReadOwner | QFile::ExeOwner);
            type(window, "!");
            QTRY_COMPARE(backend.saveProblem(), QString("failed"));
            // Refused outright, not rewritten in place.
            QCOMPARE(contents(file), QString("mine"));
            QFile::setPermissions(data.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QVERIFY(write(file, "theirs"));
            backend.keepMine();
            QCOMPARE(backend.saveProblem(), QString("changed"));
            QCOMPARE(contents(file), QString("theirs"));
        });
    }

    void typingWithoutAPauseIsSaved() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *) {
            for (int i = 0; i < 12; ++i) {
                type(window, "x");
                QTest::qWait(100);
            }
            QVERIFY(QFile::exists(file));
        });
    }

    void windowSavesAsItCloses() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        // A non-breaking space is the user's, and stays one.
        QVERIFY(write(file, QString("a\u00a0b").toUtf8()));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *) {
            type(window, "c");
            QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
            QVERIFY(!window->isVisible());
            QCOMPARE(contents(file), QString("a\u00a0bc"));
        });
    }

    void editorIndents() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "ab\ncd\nef"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *editor) {
            const auto text = [&] { return editor->property("text").toString(); };
            // Two whole lines: the selection ends where the third begins.
            QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_Down, Qt::ShiftModifier);
            QTest::keyClick(window, Qt::Key_Down, Qt::ShiftModifier);
            QTest::keyClick(window, Qt::Key_Tab);
            QCOMPARE(text(), QString("  ab\n  cd\nef"));
            QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
            QCOMPARE(text(), QString("ab\ncd\nef"));

            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            type(window, "x := by");
            QTest::keyClick(window, Qt::Key_Return);
            type(window, "\\. have h : p \\to");
            QTest::keyClick(window, Qt::Key_Return);
            type(window, "q := by");
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(text(), QString("x := by\n  · have h : p →\n    q := by\n      "));

            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            type(window, "\\. have h : p := by");
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(text(), QString("· have h : p := by\n    "));
        });
    }

    void editorFinishesASymbolTheCursorLeaves() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "\nq"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *editor) {
            QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
            type(window, "x \\al");
            QTest::keyClick(window, Qt::Key_Down);
            QTRY_COMPARE(editor->property("text").toString(), QString("x ∀\nq"));
            QTest::keyClick(window, Qt::Key_Home);
            QTest::keyClick(window, Qt::Key_Tab);
            QCOMPARE(editor->property("text").toString(), QString("x ∀\n  q"));
        });
    }

    void messagesAnswerTheMouseAndTheKeyboard() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "sorry\n" + QByteArray("\n").repeated(80) + "wrong" + QByteArray("\nsorry").repeated(40)));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QTRY_COMPARE(backend.warnings(), 41);
            QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_F8, Qt::ShiftModifier);
            // Around to the last, which both sides scroll to.
            QCOMPARE(backend.lineOf(editor->property("cursorPosition").toInt()), 122);
            auto *list = item(window->contentItem(), "messages");
            QTRY_VERIFY(list->property("contentY").toReal() > 100);
            QTest::keyClick(window, Qt::Key_F8);
            QCOMPARE(backend.lineOf(editor->property("cursorPosition").toInt()), 1);

            QTest::keyClick(window, Qt::Key_F8);
            QTRY_COMPARE(list->property("contentY").toReal() < 100, true);
            // A click on a message's words goes where its card says.
            QTRY_VERIFY(item(list, "messageText"));
            auto *words = item(list, "messageText");
            const int line = words->parentItem()->parentItem()->property("line").toInt();
            QTest::mouseClick(window, Qt::LeftButton, {}, words->mapToScene(QPointF(10, 8)).toPoint());
            QTRY_COMPARE(backend.lineOf(editor->property("cursorPosition").toInt()), line);
            QTRY_VERIFY(editor->property("activeFocus").toBool());
        });
    }

    void typingStaysQuickWithManyMessages() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, QByteArray("example : 1 = 1 := by sorry\n").repeated(1000)));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *) {
            QTRY_COMPARE(backend.warnings(), 1000);
            QElapsedTimer timer;
            timer.start();
            for (int i = 0; i < 20; ++i) {
                type(window, "x");
                QCoreApplication::processEvents();
            }
            const qint64 each = timer.elapsed() / 20;
            qInfo("%lld ms a key", each);
            // It took 2 s a key when each one built every message again.
            QVERIFY(each < 200);
        });
    }

    void messagesKeepTheirCardsWhileTyping() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "\nsorry\nwrong"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *) {
            QTRY_COMPARE(backend.errors(), 1);
            auto *list = item(window->contentItem(), "messages");
            QTRY_VERIFY(item(list, "message"));
            QPointer<QQuickItem> card = item(list, "message");
            const int line = card->property("line").toInt();
            QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_Return);
            // Moved with its text at once, and the same card once Lean has answered.
            QCOMPARE(card->property("line").toInt(), line + 1);
            QTest::qWait(200);
            QVERIFY(card);
            QCOMPARE(card->property("line").toInt(), line + 1);
        });
    }
};

QTEST_MAIN(WindowTests)
#include "window_tests.moc"
