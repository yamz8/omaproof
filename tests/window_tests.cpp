#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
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
                    const std::function<void(QQuickWindow *, Backend &, QObject *)> &run, const QByteArray &language = "en") {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", language));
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
            // The refused quit left the keyboard on the answer that loses nothing here.
            QVERIFY(item(banner, "keepMine")->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Tab);
            QVERIFY(item(banner, "takeTheirs")->hasActiveFocus());
            QTest::keyClick(window, Qt::Key_Return);
            QVERIFY(editor->property("activeFocus").toBool());
            QCOMPARE(editor->property("text").toString(), QString("theirs"));
            QVERIFY(backend.saveProblem().isEmpty());
            // What was typed here can still be had back.
            QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(editor->property("text").toString(), QString("mine!"));
            QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(editor->property("text").toString(), QString("theirs"));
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

    void textThatCannotBeSavedComesBack() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean"), aside = file + ".unsaved";
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *) {
            QVERIFY(write(file, "theirs"));
            type(window, "!");
            QTRY_COMPARE(backend.saveProblem(), QString("changed"));
            type(window, "?");
            QTRY_COMPARE(contents(aside), QString("mine!?"));
        });
        // The app ended there, as at a logout, with the question unanswered.
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QCOMPARE(editor->property("text").toString(), QString("mine!?"));
            QCOMPARE(backend.saveProblem(), QString("changed"));
            QCOMPARE(backend.saveDetail(), QString("restored"));
            QCOMPARE(contents(file), QString("theirs"));
            QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
            QVERIFY(window->isVisible());
            backend.keepMine();
            QCOMPARE(contents(file), QString("mine!?"));
            QVERIFY(!QFile::exists(aside));
        });
        // With the file gone nothing is in the way, so it is simply saved.
        QVERIFY(QFile::rename(file, aside));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *, Backend &backend, QObject *) {
            QVERIFY(backend.saveProblem().isEmpty());
            QCOMPARE(contents(file), QString("mine!?"));
            QVERIFY(!QFile::exists(aside));
        });
    }

    void leavingWithoutSavingLeavesNothingBehind() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *) {
            QVERIFY(write(file, "theirs"));
            type(window, "!");
            QTRY_VERIFY(QFile::exists(file + ".unsaved"));
            QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "quitAnyway"), "clicked"));
            QTRY_VERIFY(!window->isVisible());
            QVERIFY(!QFile::exists(file + ".unsaved"));
            QCOMPARE(contents(file), QString("theirs"));
        });
    }

    void aRepairedFileIsReadAgain() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        const QByteArray broken = QByteArray::fromHex("fffe00");
        const auto again = [](QQuickWindow *window) {
            return QMetaObject::invokeMethod(item(window->contentItem(), "keepMine"), "clicked");
        };
        QVERIFY(write(file, broken));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QCOMPARE(backend.saveProblem(), QString("nottext"));
            QVERIFY(again(window));
            QCOMPARE(backend.saveProblem(), QString("nottext"));
            QVERIFY(write(file, "repaired"));
            QVERIFY(again(window));
            QVERIFY(backend.saveProblem().isEmpty());
            QCOMPARE(editor->property("text").toString(), QString("repaired"));
        });
        // What was typed meanwhile is kept until the user picks.
        QVERIFY(write(file, broken));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            type(window, "typed");
            QVERIFY(write(file, "repaired"));
            QVERIFY(again(window));
            QCOMPARE(backend.saveProblem(), QString("changed"));
            QCOMPARE(editor->property("text").toString(), QString("typed"));
            QCOMPARE(contents(file), QString("repaired"));
        });
    }

    void problemsAreExplainedInTheUsersLanguage() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(QDir().mkpath(file));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *, Backend &backend, QObject *) {
            QCOMPARE(backend.saveProblem(), QString("unreadable"));
            QCOMPARE(backend.saveDetail(), QString("There is a folder in its place."));
        });
        QVERIFY(QDir().rmdir(file));
        QVERIFY(write(file, "mine"));
        QVERIFY(QFile::setPermissions(file, QFile::Permissions()));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *, Backend &backend, QObject *) {
            QCOMPARE(backend.saveDetail(), QString("Permission was denied."));
        });
        // A Lean that isn't a program can't be started, for the same reason.
        const QString lean = data.filePath("lean");
        QVERIFY(write(lean, "#!/nowhere/at/all\n"));
        QVERIFY(QFile::setPermissions(lean, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        withWindow(data.filePath("Other.lean"), lean, [&](QQuickWindow *, Backend &backend, QObject *) {
            QTRY_COMPARE(backend.lean(), QString("failed"));
            QCOMPARE(backend.leanDetail(), QString("It can't be found."));
        });
    }

    // What an input method (for Japanese, or a dead key) sends: text being
    // composed, which isn't in the document yet, and then the text itself.
    void inputMethodsCompose() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "-- "));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *, Backend &, QObject *editor) {
            const auto compose = [&](const QString &preedit, const QString &commit = {}) {
                QInputMethodEvent event(preedit, {});
                event.setCommitString(commit);
                QCoreApplication::sendEvent(editor, &event);
            };
            compose("に");
            compose("にほ");
            // An autosave in the middle writes none of it.
            QTest::qWait(900);
            QCOMPARE(contents(file), QString("-- "));
            compose({}, "日本");
            QTRY_COMPARE(contents(file), QString("-- 日本"));
            // Symbols by name work through one too, key by key.
            for (const QChar c : QString(" \\to "))
                compose({}, c);
            QTRY_COMPARE(contents(file), QString("-- 日本 → "));
            compose("x");
            compose({});
            QCOMPARE(editor->property("text").toString(), QString("-- 日本 → "));
            // Between characters like the ones typed, and over a selection.
            editor->setProperty("text", "\\o x");
            editor->setProperty("cursorPosition", 0);
            for (const QChar c : QString("\\to "))
                compose({}, c);
            QTRY_COMPARE(editor->property("text").toString(), QString("→ \\o x"));
            QVERIFY(QMetaObject::invokeMethod(editor, "select", Q_ARG(int, 5), Q_ARG(int, 6)));
            for (const QChar c : QString("\\N "))
                compose({}, c);
            QTRY_COMPARE(editor->property("text").toString(), QString("→ \\o ℕ "));
            editor->setProperty("text", "-- 日本 → ");
            QCOMPARE(editor->property("text").toString(), QString("-- 日本 → "));
        });
    }

    void codeReadsLeftToRightInEveryLanguage() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        // The comment is Arabic, and long enough to push the code off the left
        // edge were it laid out from the right.
        QVERIFY(write(file, "-- برهان\n  · rfl\nexample"));
        const auto restore = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QCOMPARE(QGuiApplication::layoutDirection(), Qt::RightToLeft);
            const auto x = [](QObject *text, int position) {
                QRectF at;
                QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, at), Q_ARG(int, position));
                return at.x();
            };
            // The indentation is there, and the dot before its tactic.
            const int line = 9;
            const auto inOrder = [&] {
                return x(editor, line) < x(editor, line + 2) && x(editor, line + 2) < x(editor, line + 4)
                    && x(editor, 0) == x(editor, line) && x(editor, 0) < x(editor, 2);
            };
            QVERIFY(inOrder());
            type(window, "s");
            QVERIFY(inOrder());
            // A goal of nothing but symbols, too.
            editor->setProperty("text", "-- برهان\nexample : 1 = 1 := by\n  decide");
            editor->setProperty("cursorPosition", 38);
            QTRY_VERIFY(!backend.goals().isEmpty());
            auto *goal = item(window->contentItem(), "goal");
            goal->setProperty("text", "⊢ 1 = 2");
            QVERIFY(x(goal, 0) < x(goal, 6));
        }, "ar");
    }

    void anotherProgramsVersionLoadsWhenNothingIsUnsaved() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "one"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QVERIFY(write(file, "two"));
            QTRY_COMPARE(editor->property("text").toString(), QString("two"));
            // Replaced rather than written into, as editors do it, and again.
            QVERIFY(write(file + "~", "three") && QFile::remove(file) && QFile::rename(file + "~", file));
            QTRY_COMPARE(editor->property("text").toString(), QString("three"));
            QVERIFY(backend.saveProblem().isEmpty());
            QTest::keyClick(window, Qt::Key_End);
            type(window, "!");
            QTRY_COMPARE(contents(file), QString("three!"));
            QVERIFY(backend.saveProblem().isEmpty());
        });
    }

    void theEditorAnswersItsOtherKeys() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, QByteArray("short\n").repeated(200)));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            const auto line = [&] { return backend.lineOf(editor->property("cursorPosition").toInt()); };
            auto *flick = editor->parent()->parent();
            QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_PageDown);
            const int page = line();
            QVERIFY(page > 10 && page < 60);
            QTest::keyClick(window, Qt::Key_PageDown, Qt::ShiftModifier);
            QCOMPARE(editor->property("selectedText").toString().count(QChar('\n')), line() - page);
            QTest::keyClick(window, Qt::Key_PageUp);
            QTest::keyClick(window, Qt::Key_PageUp);
            QCOMPARE(line(), 1);
            for (int i = 0; i < 12; ++i)
                QTest::keyClick(window, Qt::Key_PageDown);
            QCOMPARE(line(), 201);

            // A long line scrolls sideways, and the next one back.
            type(window, QString(100, 'x'));
            QTRY_VERIFY(flick->property("contentX").toReal() > 0);
            QTest::keyClick(window, Qt::Key_Return);
            type(window, "  ab");
            QTRY_COMPARE(flick->property("contentX").toReal(), 0.0);

            // Two Returns end the indentation; Backspace takes a step of it.
            editor->setProperty("text", "x := by");
            QTest::keyClick(window, Qt::Key_End);
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(editor->property("text").toString(), QString("x := by\n  "));
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(editor->property("text").toString(), QString("x := by\n\n"));
            type(window, "   ");
            QTest::keyClick(window, Qt::Key_Backspace);
            QCOMPARE(editor->property("text").toString(), QString("x := by\n\n  "));
            QTest::keyClick(window, Qt::Key_Backspace);
            QCOMPARE(editor->property("text").toString(), QString("x := by\n\n"));
        });
    }

    void goalsSayWhenTheyAreOld() {
        QTemporaryDir data;
        withWindow(data.filePath("Scratch.lean"), FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QTRY_VERIFY(!backend.waiting());
            // Never answered.
            editor->setProperty("text", "slow := by");
            QTRY_VERIFY(backend.waiting());
            QVERIFY(!backend.goals().isEmpty());
            backend.startLean();
            QTRY_COMPARE(backend.lean(), QString("ready"));
            QCOMPARE(item(window->contentItem(), "noGoals")->property("text").toString(), QString("Checking…"));
            editor->setProperty("text", "quick := by");
            QTRY_VERIFY(!backend.waiting() && !backend.goals().isEmpty());
        });
    }

    void typingRightAfterTheHelpIsHeard() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, ""));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *editor) {
            QTest::keyClick(window, Qt::Key_F1);
            QTRY_VERIFY(window->findChild<QObject *>("help")->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_Escape);
            type(window, "abc");
            QCOMPARE(editor->property("text").toString(), QString("abc"));
        });
    }

    void suggestionsAreUsed() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "a\n  hint? now\n  many?"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QTRY_COMPARE(backend.suggestionOn(2), 0);
            QCOMPARE(backend.suggestionOn(1), -1);
            // The cursor is on the last line, whose message offers two.
            QTRY_COMPARE(backend.suggestionOn(3), 1);
            const auto offers = [&](int row) {
                return backend.messages()->data(backend.messages()->index(row), MessageModel::SuggestionsRole).toStringList();
            };
            QCOMPARE(offers(0), QStringList{"exact one"});
            QCOMPARE(offers(1), (QStringList{"exact one", "exact two"}));
            auto *button = item(window->contentItem(), "useSuggestion");
            QTRY_VERIFY((button = item(window->contentItem(), "useSuggestion")));
            QCOMPARE(button->property("text").toString(), QString("Use this"));
            QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene({5, 5}).toPoint());
            QCOMPARE(editor->property("text").toString(), QString("a\n  exact one\n  many?"));
            QVERIFY(editor->property("activeFocus").toBool());
            QCOMPARE(editor->property("cursorPosition").toInt(), 13);
            QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(editor->property("text").toString(), QString("a\n  hint? now\n  many?"));
            QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
            QTRY_COMPARE(offers(1).size(), 2);
            QTest::keyClick(window, Qt::Key_Period, Qt::ControlModifier);
            QCOMPARE(editor->property("text").toString(), QString("a\n  hint? now\n  exact one"));
            // An offer for text that is no longer there is not made use of.
            QTRY_COMPARE(backend.suggestionOn(2), 0);
            editor->setProperty("cursorPosition", 7);
            type(window, "x");
            backend.useSuggestion(0, 0);
            QCOMPARE(editor->property("text").toString(), QString("a\n  hinxt? now\n  exact one"));
        });
    }

    void findsText() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "foo → Foo\nbar foo"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *editor) {
            const auto start = [&] { return editor->property("selectionStart").toInt(); };
            const auto count = [&] { return item(window->contentItem(), "findCount")->property("text").toString(); };
            editor->setProperty("cursorPosition", 0);
            QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
            type(window, "foo");
            QCOMPARE(start(), 0);
            QCOMPARE(count(), QString("1 of 3"));
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(start(), 6);
            QTest::keyClick(window, Qt::Key_F3);
            QTest::keyClick(window, Qt::Key_F3);
            QCOMPARE(start(), 0);
            QTest::keyClick(window, Qt::Key_F3, Qt::ShiftModifier);
            QCOMPARE(start(), 14);
            // A capital asks for that one.
            QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
            type(window, "Foo");
            QCOMPARE(count(), QString("1 of 1"));
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            type(window, "\\to ");
            QTRY_COMPARE(item(window->contentItem(), "findField")->property("text").toString(), QString("→ "));
            QTRY_COMPARE(count(), QString("1 of 1"));
            QCOMPARE(start(), 4);
            type(window, "nowhere");
            QCOMPARE(count(), QString("No matches"));
            // Nothing sought got into the text, and Escape goes back to it.
            QTest::keyClick(window, Qt::Key_Escape);
            QVERIFY(!item(window->contentItem(), "findBar")->isVisible());
            QVERIFY(editor->property("activeFocus").toBool());
            QCOMPARE(editor->property("text").toString(), QString("foo → Foo\nbar foo"));
        });
    }

    // The real program, ended as a logout ends it, with a question open.
    void aLogoutIsNotHeldUp() {
        QTemporaryDir data;
        QVERIFY(QDir(data.path()).mkpath("omaproof"));
        const QString file = data.filePath("omaproof/Scratch.lean");
        QVERIFY(write(file, "theirs") && write(file + ".unsaved", "mine"));
        QProcess app;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert("HOME", data.path());
        environment.insert("XDG_DATA_HOME", data.path());
        environment.insert("OMAPROOF_LEAN", FAKE_LEAN);
        environment.insert("QT_QPA_PLATFORM", "offscreen");
        environment.insert("QT_QUICK_BACKEND", "software");
        app.setProcessEnvironment(environment);
        app.start(OMAPROOF, QStringList());
        QVERIFY(app.waitForStarted());
        QTest::qWait(1500);
        QCOMPARE(app.state(), QProcess::Running);
        app.terminate();
        QVERIFY(app.waitForFinished(4000));
        QCOMPARE(app.exitStatus(), QProcess::NormalExit);
        QCOMPARE(app.exitCode(), 0);
        QCOMPARE(contents(file), QString("theirs"));
        QCOMPARE(contents(file + ".unsaved"), QString("mine"));
    }

    void undoingAnEditDoesNotAnswerForTheUser() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean"), aside = file + ".unsaved";
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QVERIFY(write(file, "theirs"));
            type(window, "!");
            QTRY_COMPARE(contents(aside), QString("mine!"));
            QTest::keyClick(window, Qt::Key_Backspace);
            QTRY_COMPARE(contents(aside), QString("mine"));
            QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
            QVERIFY(window->isVisible());
            // Once both are the same there is nothing left to ask.
            QVERIFY(write(file, "mine?"));
            editor->setProperty("text", "mine?");
            QTRY_VERIFY(backend.saveProblem().isEmpty());
            QVERIFY(!QFile::exists(aside));
        });
        // Text typed beside an unreadable file and taken back stays away.
        QVERIFY(write(file, QByteArray::fromHex("fffe00")));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *) {
            type(window, "ab");
            QTRY_COMPARE(contents(aside), QString("ab"));
        });
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            // It comes back even though the file still can't be read.
            QCOMPARE(editor->property("text").toString(), QString("ab"));
            QCOMPARE(backend.saveProblem(), QString("nottext"));
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_Delete);
            QTRY_VERIFY(!QFile::exists(aside));
        });
    }

    void loadingTheFileLetsGoOfTheOtherText() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "theirs") && write(file + ".unsaved", "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *editor) {
            QCOMPARE(editor->property("text").toString(), QString("mine"));
            QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "takeTheirs"), "clicked"));
            QCOMPARE(editor->property("text").toString(), QString("theirs"));
            QVERIFY(!QFile::exists(file + ".unsaved"));
        });
    }

    void aDeletedFileIsWrittenOnTheWayOut() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "mine"));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &, QObject *) {
            QVERIFY(QFile::remove(file));
            QTest::qWait(300);
            QTest::keyClick(window, Qt::Key_Q, Qt::ControlModifier);
            QVERIFY(!window->isVisible());
            QCOMPARE(contents(file), QString("mine"));
        });
    }

    void findKeepsTheKeyboard() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, "alpha → beta → c"));
        QVERIFY(QFile::setPermissions(file, QFile::ReadOwner));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *editor) {
            QTest::keyClick(window, Qt::Key_End);
            type(window, "!");
            QTRY_COMPARE(backend.saveProblem(), QString("failed"));
            QCOMPARE(backend.saveDetail(), QString("Permission was denied."));
            QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
            type(window, "bet");
            QVERIFY(QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner));
            QVERIFY(backend.save());
            type(window, "a");
            QCOMPARE(editor->property("text").toString(), QString("alpha → beta → c!"));
            QCOMPARE(item(window->contentItem(), "findField")->property("text").toString(), QString("beta"));
            // Return at the end of a symbol's name shows the first, not the second.
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::keyClick(window, Qt::Key_Home);
            QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
            type(window, "\\to");
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(item(window->contentItem(), "findCount")->property("text").toString(), QString("1 of 2"));
            QTest::keyClick(window, Qt::Key_Return);
            QCOMPARE(item(window->contentItem(), "findCount")->property("text").toString(), QString("2 of 2"));
        });
    }

    void messagesFollowTheCursor() {
        QTemporaryDir data;
        const QString file = data.filePath("Scratch.lean");
        QVERIFY(write(file, QByteArray("sorry\n").repeated(60)));
        withWindow(file, FAKE_LEAN, [&](QQuickWindow *window, Backend &backend, QObject *) {
            QTRY_COMPARE(backend.warnings(), 60);
            auto *list = item(window->contentItem(), "messages");
            QTest::keyClick(window, Qt::Key_Home, Qt::ControlModifier);
            QTRY_VERIFY(list->property("contentY").toReal() < 5);
            QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_Up);
            QTRY_VERIFY(list->property("contentY").toReal() > 500);
        });
    }

    void aSuggestionStaysWithItsMessage() {
        QTextDocument document;
        document.setPlainText("one hint\ntwo\nsix hint");
        const LeanServer::Diagnostic low{2, 4, 2, 8, 3, "Try this: x"}, high{0, 4, 0, 8, 3, "Try this: x"};
        MessageModel model;
        model.set(&document, {low});
        model.suggest(&document, 2, 4, {LeanServer::Suggestion{2, 4, 2, 8, "done"}});
        // The same words higher up are not the ones that offer was for.
        model.set(&document, {high, low});
        QCOMPARE(model.use(0, 0), -1);
        QVERIFY(model.use(1, 0) > 0);
        QCOMPARE(document.toPlainText(), QString("one hint\ntwo\nsix done"));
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
