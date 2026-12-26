#pragma once

#include <QMap>
#include <QObject>
#include <QPointer>
#include <QTextCursor>
#include <QTextDocument>

// Turns \forall into ∀ as it is typed, with the table and the habits of Lean's
// VS Code extension: at once when nothing longer could follow, otherwise at
// the first character that can't belong to the name.
//
// It follows the document rather than the keyboard, since an input method
// delivers text without key presses.
class Abbreviations : public QObject {
    Q_OBJECT

public:
    explicit Abbreviations(QObject *parent = nullptr);

    void setDocument(QTextDocument *document);
    // Expands what has been typed so far, as Tab and Enter do. False when no
    // abbreviation is being typed.
    bool finish();
    // Whether a name is being typed.
    bool active() const { return !m_start.isNull(); }
    // Leaving a name finishes it too.
    void setCursor(int position);

    // The symbol for a name: its own, or that of the shortest name it begins.
    QString symbol(const QString &name) const;
    bool begins(const QString &name) const;

signals:
    // An expansion such as ⟨⟩ leaves the cursor between its brackets.
    void cursorMoved(int position);

private:
    void changed(int position, int removed, int added);
    void remember(int position);
    void narrow(int *position, int *removed, int *added) const;
    void process();
    void expand(int length, bool moveCursor = true);
    void clear();
    QString typed() const;

    struct Entry {
        QString symbol;
        int order; // Its place in the table, which settles a tie.
    };
    QMap<QString, Entry> m_table;
    QPointer<QTextDocument> m_document;
    // The backslash, kept in place by the document as text before it changes.
    QTextCursor m_start;
    // The line last typed in, as it was then.
    QString m_line;
    int m_lineStart = 0;
    int m_end = -1, m_cursor = 0;
    bool m_editing = false, m_queued = false;
};
