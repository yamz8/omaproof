#include <QFile>
#include <QQuickTextDocument>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest>

#include "abbreviations.h"
#include "prose.h"
#include "highlighter.h"
#include "scratch.h"

namespace {

// Types into a document the way an editor does: a character at a time, with
// the events in between that queued expansions wait for.
struct Typist {
    QTextDocument document;
    Abbreviations abbreviations;
    QTextCursor cursor{&document};
    Typist() {
        // A document reports its changes only once it has a layout, as an editor's does.
        document.documentLayout();
        abbreviations.setDocument(&document);
        QObject::connect(&abbreviations, &Abbreviations::cursorMoved, [this](int p) { cursor.setPosition(p); });
    }
    QString type(const QString &text, bool fast = false) {
        for (const QChar c : text) {
            cursor.insertText(c);
            if (!fast)
                QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        return document.toPlainText();
    }
};

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

} // namespace

class EditingTests : public QObject {
    Q_OBJECT

private slots:
    void abbreviationsExpand_data() {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("becomes");
        QTest::newRow("space ends it") << "p \\to q" << "p → q";
        QTest::newRow("forall") << "\\forall x" << "∀ x";
        QTest::newRow("naturals") << "x : \\N)" << "x : ℕ)";
        QTest::newRow("two in a row") << "\\to\\and " << "→∧ ";
        QTest::newRow("shortest name it begins") << "\\alp " << "α ";
        QTest::newRow("set difference") << "A \\ B" << "A \\ B";
        QTest::newRow("unknown") << "\\@@ x" << "\\@@ x";
        QTest::newRow("not typed after a backslash") << "to and" << "to and";
        QTest::newRow("a newline ends it") << "\\to\nq" << "→\nq";
        QTest::newRow("brackets keep the cursor inside") << "\\<>x" << "⟨x⟩";
    }
    void abbreviationsExpand() {
        QFETCH(QString, typed);
        QFETCH(QString, becomes);
        Typist slow;
        QCOMPARE(slow.type(typed), becomes);
        if (!typed.contains("<>")) {
            Typist fast;
            QCOMPARE(fast.type(typed, true), becomes);
        }
    }

    void abbreviationsReplaceASelection() {
        for (const QString &selected : {QString("X"), QString("XYZ")}) {
            Typist typist;
            typist.type("a " + selected);
            typist.cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, int(selected.size()));
            QCOMPARE(typist.type("\\to b"), QString("a → b"));
        }
    }

    void abbreviationsTieAsTheTableOrders() {
        const Abbreviations table;
        QCOMPARE(table.symbol("bi"), QString("⇔"));
        QCOMPARE(table.symbol("="), QString("≠"));
        QCOMPARE(table.symbol("["), QString("[$CURSOR]"));
        QCOMPARE(table.symbol("\\"), QString("\\"));
        QCOMPARE(table.symbol("\"a"), QString("ä"));
    }

    void abbreviationsFinishOnDemand() {
        Typist typist;
        typist.type("a \\to");
        QVERIFY(typist.abbreviations.finish());
        QCOMPARE(typist.document.toPlainText(), QString("a →"));
        QVERIFY(!typist.abbreviations.finish());
    }

    void documentationIsShownAsTextOnly() {
        const auto [code, prose] = splitInfo("```lean\nNat : Type\n```\n***\nThe *numbers*, `a < b`.\n\n- one\n- [two](http://x)\n\n"
                                             "![pic](http://y/z.png) <img src=\"http://y\">\n```lean\n  x\n```\n***\n*import Init*");
        QCOMPARE(code, QString("Nat : Type"));
        QVERIFY2(prose.contains("a &lt; b") && prose.contains("• one") && prose.contains("• two"), qPrintable(prose));
        QVERIFY2(!prose.contains("<img") && !prose.contains("http://y/z") && !prose.contains("href") && !prose.contains("Init"), qPrintable(prose));
        QVERIFY(prose.contains(">  x</span>"));
        // A tactic has no type, only words.
        QCOMPARE(splitInfo("Closes `it`.").first, QString());
        QCOMPARE(splitInfo("").second, QString());
    }

    void abbreviationsUndoToWhatWasTyped() {
        Typist typist;
        typist.type("\\to ");
        typist.document.undo();
        QCoreApplication::processEvents();
        QCOMPARE(typist.document.toPlainText(), QString("\\to "));
    }

    void abbreviationsLeavePastedTextAlone() {
        Typist typist;
        typist.cursor.insertText("\\to and \\and ");
        QCoreApplication::processEvents();
        QCOMPARE(typist.document.toPlainText(), QString("\\to and \\and "));
        typist.type("x ");
        QCOMPARE(typist.document.toPlainText(), QString("\\to and \\and x "));
    }

    void abbreviationsSurviveABackspace() {
        Typist typist;
        typist.type("\\ta");
        typist.cursor.deletePreviousChar();
        QCOMPARE(typist.type("o "), QString("→ "));
    }

    void scratchRoundTrips() {
        QTemporaryDir dir;
        Scratch scratch(dir.filePath("new/Scratch.lean"));
        QString text = "example";
        QCOMPARE(scratch.load(&text), Scratch::Result::Ok);
        QCOMPARE(text, QString("example"));
        QCOMPARE(scratch.save("∀ x\u00a0y\n"), Scratch::Result::Ok);
        QCOMPARE(contents(scratch.path()), QString("∀ x\u00a0y\n").toUtf8());
        Scratch again(scratch.path());
        QCOMPARE(again.load(&text), Scratch::Result::Ok);
        QCOMPARE(text, QString("∀ x\u00a0y\n"));
    }

    void scratchNeverOverwritesWhatItHasNotRead() {
        QTemporaryDir dir;
        const QString path = dir.filePath("Scratch.lean");
        Scratch scratch(path);
        QString text;
        QCOMPARE(scratch.load(&text), Scratch::Result::Ok);
        QVERIFY(write(path, "theirs"));
        QCOMPARE(scratch.save("mine"), Scratch::Result::Changed);
        QCOMPARE(contents(path), QByteArray("theirs"));
        QCOMPARE(scratch.save("mine", true), Scratch::Result::Ok);
        QCOMPARE(contents(path), QByteArray("mine"));
        QCOMPARE(scratch.save("more"), Scratch::Result::Ok);
    }

    void scratchReportsWhatItCannotDo() {
        QTemporaryDir dir;
        const QString path = dir.filePath("Scratch.lean");
        QVERIFY(write(path, QByteArray::fromHex("fffe00626164")));
        Scratch binary(path);
        QString text;
        QCOMPARE(binary.load(&text), Scratch::Result::NotText);

        QVERIFY(write(dir.filePath("file"), "x"));
        Scratch nowhere(dir.filePath("file/Scratch.lean"));
        QCOMPARE(nowhere.save("text"), Scratch::Result::Failed);
        QVERIFY(!nowhere.error().isEmpty());
    }

    void highlighterColorsLean() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QTextDocument document;
        Highlighter highlighter(&document, &theme);
        document.setPlainText("theorem a : 12 := by -- by\n/- by /- by -/\nby -/ exact h.left \"by\nby\" sorry");
        highlighter.rehighlight();
        auto colorAt = [&](int line, const QString &word, int from = 0) {
            const QTextBlock block = document.findBlockByNumber(line);
            const qsizetype at = block.text().indexOf(word, from);
            for (const auto &range : block.layout()->formats())
                if (range.start <= at && at < range.start + range.length)
                    return range.format.foreground().color();
            return QColor();
        };
        const auto color = [&](const char *key) { return theme.colors().value(key).value<QColor>(); };
        QCOMPARE(colorAt(0, "theorem"), color("accent"));
        QCOMPARE(colorAt(0, "12"), color("cyan"));
        QCOMPARE(colorAt(0, "by"), color("accent"));
        QCOMPARE(colorAt(0, "by", 23), theme.secondary());
        // The nested comment closed, the outer one didn't.
        QCOMPARE(colorAt(2, "by"), theme.secondary());
        QCOMPARE(colorAt(2, "exact"), color("accent"));
        QVERIFY(!colorAt(2, "left").isValid());
        QCOMPARE(colorAt(3, "by"), color("green"));
        QCOMPARE(colorAt(3, "sorry"), color("red"));

        document.setPlainText("def c := '\"' by\ndef d := '\\'' by\ndef r := r\"C:\\\" by\n"
                              "def s := r#\"a\"b\"# by\ndef «by» h' := by");
        highlighter.rehighlight();
        for (int line = 0; line < 4; ++line)
            QVERIFY2(colorAt(line, "by") == color("accent"), qPrintable(document.findBlockByNumber(line).text() + colorAt(line, "by").name()));
        QCOMPARE(colorAt(3, "b\"#"), color("green"));
        QVERIFY(!colorAt(4, "by").isValid());
        QCOMPARE(colorAt(4, "by", 10), color("accent"));
    }
};

QTEST_MAIN(EditingTests)
#include "editing_tests.moc"
