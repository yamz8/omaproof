// The app's Lean client against the Lean that is installed.
#include <QTemporaryDir>
#include <QtTest>

#include "leanserver.h"

class RealLeanCheck : public QObject {
    Q_OBJECT

private:
    static bool stopped(const LeanServer &server) { return server.state() == LeanServer::State::Failed; }

private slots:
    void init() { QVERIFY2(!LeanServer::findLean().isEmpty(), "Install Lean to run this check"); }

    void checksAProof() {
        QTemporaryDir dir;
        LeanServer server;
        QList<LeanServer::Diagnostic> diagnostics;
        LeanServer::Goals goals;
        connect(&server, &LeanServer::diagnosticsChanged, [&](const auto &list) { diagnostics = list; });
        connect(&server, &LeanServer::goalsChanged, [&](const auto &now) { goals = now; });
        const QString proof = "theorem swap (p q : Prop) (h : p ∧ q) : q ∧ p := by\n  constructor\n  · exact h.right\n  · exact h.left\n";
        server.start(LeanServer::findLean(), dir.filePath("Scratch.lean"), proof);
        server.requestGoals(1, 13);
        QTRY_VERIFY_WITH_TIMEOUT(goals.goals.size() == 2 || stopped(server), 30000);
        QVERIFY2(!stopped(server), qPrintable(server.detail()));
        QVERIFY2(goals.goals[0].contains("⊢ q"), qPrintable(goals.goals[0]));
        QTRY_VERIFY_WITH_TIMEOUT(!server.busy(), 10000);
        QVERIFY(diagnostics.isEmpty());

        // At the end of the last tactic there is nothing left to prove.
        server.requestGoals(3, 16);
        QTRY_VERIFY_WITH_TIMEOUT(goals.inProof && goals.goals.isEmpty(), 10000);

        // Edits in quick succession, as typing makes them.
        QString text = proof;
        for (const QChar c : QString("\nexample : 1 = 2 := by\n  decide\n")) {
            text += c;
            server.setText(text);
            server.requestGoals(6, 2);
            QTest::qWait(10);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!diagnostics.isEmpty() && !server.busy(), 15000);
        QCOMPARE(diagnostics[0].severity, 1);
        QCOMPARE(diagnostics[0].startLine, 6);
        QTRY_COMPARE_WITH_TIMEOUT(goals.goals, QStringList{"⊢ 1 = 2"}, 10000);

        // The type expected inside a term.
        server.setText("example : Nat := id 3\n");
        server.requestGoals(0, 20);
        QTRY_VERIFY_WITH_TIMEOUT(goals.expected.contains("Nat") && !goals.inProof, 10000);

        // What Lean suggests comes as an edit.
        QList<LeanServer::Suggestion> offers;
        connect(&server, &LeanServer::suggested, [&](int, int, const auto &now) { offers = now; });
        server.setText("example (a b c : Nat) (h : a ≤ b) : a + c ≤ b + c := by\n  exact?\n");
        QTRY_COMPARE_WITH_TIMEOUT(offers.size(), 1, 30000);
        QVERIFY2(offers[0].text.startsWith("exact Nat."), qPrintable(offers[0].text));
        QCOMPARE(offers[0].startLine, 1);
        QCOMPARE(offers[0].endColumn, 8);

        // The names that fit, and what one is.
        QStringList names;
        bool made = false;
        connect(&server, &LeanServer::named, [&](const auto &now, bool making) {
            names.clear();
            for (const auto &name : now)
                names << name.label;
            made = making;
        });
        server.setText("example (a b : Nat) (h : a ≤ b) : a + 1 ≤ b + 1 := Nat.add_le_add_r\n");
        server.requestNames(0, 67);
        QTRY_VERIFY_WITH_TIMEOUT(names.contains("add_le_add_right"), 30000);
        QVERIFY(!made);
        QString told;
        connect(&server, &LeanServer::informed, [&](const QString &text) { told = text; });
        server.setText("example : Nat := Nat.succ 3\n");
        server.requestInfo(0, 22);
        QTRY_VERIFY_WITH_TIMEOUT(!told.isEmpty(), 20000);
        QVERIFY2(told.contains("Nat.succ (n : Nat) : Nat"), qPrintable(told));

        // A changed import starts Lean's worker over.
        server.setText("import Lean\n" + text);
        server.requestGoals(2, 13);
        QTRY_VERIFY_WITH_TIMEOUT(goals.goals.size() == 2, 30000);
        server.setText("import Mathlib\n" + text);
        QTRY_VERIFY_WITH_TIMEOUT(!diagnostics.isEmpty() && diagnostics[0].text.contains("Mathlib"), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!server.busy(), 10000);
        QVERIFY(!server.crashed());
        QCOMPARE(server.state(), LeanServer::State::Ready);
    }

    // With $OMAPROOF_PROJECT naming a Lake project that has Mathlib built.
    void checksAgainstMathlib() {
        const QString project = qEnvironmentVariable("OMAPROOF_PROJECT");
        if (project.isEmpty())
            QSKIP("OMAPROOF_PROJECT names no project with Mathlib");
        LeanServer server;
        LeanServer::Goals goals;
        QList<LeanServer::Diagnostic> diagnostics;
        connect(&server, &LeanServer::goalsChanged, [&](const auto &now) { goals = now; });
        connect(&server, &LeanServer::diagnosticsChanged, [&](const auto &now) { diagnostics = now; });
        const QString text = "import Mathlib\n\nexample (a b : ℝ) : 2 * a * b ≤ a ^ 2 + b ^ 2 := by\n"
                             "  nlinarith [sq_nonneg (a - b)]\n";
        server.start(LeanServer::findLean(), project + "/Scratch.lean", text);
        server.requestGoals(3, 2);
        QTRY_VERIFY_WITH_TIMEOUT(goals.goals.size() == 1, 300000);
        QVERIFY2(goals.goals[0].contains("a b : ℝ"), qPrintable(goals.goals[0]));
        QTRY_VERIFY_WITH_TIMEOUT(!server.busy(), 60000);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.isEmpty() ? QString() : diagnostics[0].text));
        // One that is false is refused.
        server.setText(QString(text).replace("≤", "<"));
        QTRY_VERIFY_WITH_TIMEOUT(!diagnostics.isEmpty() && !server.busy(), 60000);
        QCOMPARE(diagnostics[0].severity, 1);
    }

    void servesALakeProject() {
        QTemporaryDir dir;
        QFile lakefile(dir.filePath("lakefile.toml"));
        QVERIFY(lakefile.open(QIODevice::WriteOnly));
        lakefile.write("name = \"scratch\"\n");
        lakefile.close();
        LeanServer server;
        LeanServer::Goals goals;
        connect(&server, &LeanServer::goalsChanged, [&](const auto &now) { goals = now; });
        server.start(LeanServer::findLean(), dir.filePath("Scratch.lean"), "example : 1 = 1 := by\n  rfl\n");
        server.requestGoals(1, 2);
        QTRY_VERIFY_WITH_TIMEOUT(!goals.goals.isEmpty() || stopped(server), 30000);
        QVERIFY2(!stopped(server), qPrintable(server.detail()));
        QCOMPARE(goals.goals, QStringList{"⊢ 1 = 1"});
    }
};

QTEST_GUILESS_MAIN(RealLeanCheck)
#include "real_lean_check.moc"
