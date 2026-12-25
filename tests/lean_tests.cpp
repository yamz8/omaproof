#include <QTemporaryDir>
#include <QtTest>

#include "leanserver.h"

// The client against tests/fake_lean.cpp, which speaks Lean's protocol.
class LeanTests : public QObject {
    Q_OBJECT

    struct Watched {
        LeanServer server;
        QList<LeanServer::Diagnostic> diagnostics;
        QStringList seen;
        LeanServer::Goals goals;
        Watched() {
            connect(&server, &LeanServer::diagnosticsChanged, [this](const auto &list) {
                diagnostics = list;
                for (const auto &d : list)
                    seen << d.text;
            });
            connect(&server, &LeanServer::goalsChanged, [this](const auto &now) { goals = now; });
        }
    };

    QTemporaryDir m_dir;
    QString file() const { return m_dir.filePath("Scratch.lean"); }

private slots:
    void saysWhenLeanIsMissing() {
        LeanServer server;
        server.start({}, file(), "");
        QCOMPARE(server.state(), LeanServer::State::Missing);
        // Asking without a server is harmless.
        server.setText("x");
        server.requestGoals(0, 0);
    }

    void findsTheLeanItIsTold() {
        qputenv("OMAPROOF_LEAN", FAKE_LEAN);
        QCOMPARE(LeanServer::findLean(), QString(FAKE_LEAN));
        qputenv("OMAPROOF_LEAN", m_dir.filePath("none").toUtf8());
        QVERIFY(LeanServer::findLean().isEmpty());
        qunsetenv("OMAPROOF_LEAN");
    }

    void reportsDiagnosticsForTheLatestTextOnly() {
        Watched lean;
        lean.server.start(FAKE_LEAN, file(), "a\n  sorry");
        QCOMPARE(lean.server.state(), LeanServer::State::Starting);
        QTRY_COMPARE(lean.server.state(), LeanServer::State::Ready);
        QTRY_COMPARE(lean.diagnostics.size(), 1);
        QCOMPARE(lean.diagnostics[0].startLine, 1);
        QCOMPARE(lean.diagnostics[0].startColumn, 2);
        QCOMPARE(lean.diagnostics[0].endColumn, 7);
        QCOMPARE(lean.diagnostics[0].severity, 2);
        QTRY_VERIFY(!lean.server.busy());

        lean.server.setText("wrong");
        QVERIFY(lean.server.busy());
        QTRY_COMPARE(lean.diagnostics.value(0).severity, 1);
        QTRY_VERIFY(!lean.server.busy());
        lean.server.setText("fine");
        QTRY_VERIFY(lean.diagnostics.isEmpty());
        QVERIFY(!lean.seen.contains("stale"));
    }

    void asksForTheGoalsAtAPosition() {
        Watched lean;
        // Asked before the server is up, it is answered once it is.
        lean.server.requestGoals(2, 4);
        lean.server.start(FAKE_LEAN, file(), "by term");
        QTRY_COMPARE(lean.goals.goals, QStringList{"case left\n⊢ line 3 column 4"});
        QVERIFY(lean.goals.inProof);
        QCOMPARE(lean.goals.expected, QString("⊢ Nat"));

        // Only the last of several quick questions matters.
        lean.server.requestGoals(3, 0);
        lean.server.requestGoals(4, 1);
        QTRY_COMPARE(lean.goals.goals, QStringList{"case left\n⊢ line 5 column 1"});

        lean.server.setText("done");
        lean.server.requestGoals(0, 0);
        QTRY_VERIFY(lean.goals.goals.isEmpty() && lean.goals.inProof);
        lean.server.setText("");
        lean.server.requestGoals(0, 0);
        QTRY_VERIFY(!lean.goals.inProof);
    }

    void asksAgainWhenLeanWasInterrupted() {
        Watched lean;
        lean.server.requestGoals(0, 1);
        lean.server.start(FAKE_LEAN, file(), "by busy");
        QTRY_COMPARE(lean.goals.goals, QStringList{"case left\n⊢ line 1 column 1"});
    }

    void saysWhyLeanStoppedAndStartsAgain() {
        Watched lean;
        lean.server.start(FAKE_LEAN, file(), "");
        QTRY_COMPARE(lean.server.state(), LeanServer::State::Ready);
        lean.server.setText("crash");
        QTRY_COMPARE(lean.server.state(), LeanServer::State::Failed);
        QVERIFY(lean.server.detail().endsWith("PANIC at the fake"));
        QVERIFY(!lean.server.busy());
        lean.server.start(FAKE_LEAN, file(), "sorry");
        QTRY_COMPARE(lean.server.state(), LeanServer::State::Ready);
        QTRY_COMPARE(lean.diagnostics.size(), 1);
    }

    void reportsALeanThatWontRun() {
        QFile broken(m_dir.filePath("broken"));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("not a program");
        broken.close();
        broken.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
        LeanServer server;
        server.start(broken.fileName(), file(), "");
        QTRY_COMPARE(server.state(), LeanServer::State::Failed);
    }
};

QTEST_MAIN(LeanTests)
#include "lean_tests.moc"
