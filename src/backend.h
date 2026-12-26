#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QTextCursor>
#include <QTimer>
#include <QVariantList>

#include "abbreviations.h"
#include "leanserver.h"
#include "messagemodel.h"
#include "names.h"
#include "scratch.h"
#include "theme.h"

class Highlighter;

// The scratch file, what Lean says about it, and the edits the editor's keys
// make. The text itself lives in the editor's QTextDocument.
class Backend : public QObject {
    Q_OBJECT
    // "missing", "starting", "ready" or "failed".
    Q_PROPERTY(QString lean READ lean NOTIFY leanChanged)
    Q_PROPERTY(QString leanDetail READ leanDetail NOTIFY leanChanged)
    Q_PROPERTY(bool leanLaunched READ leanLaunched NOTIFY leanChanged)
    // What $OMAPROOF_LEAN names, when it is set.
    Q_PROPERTY(QString chosenLean READ chosenLean NOTIFY leanChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY progressChanged)
    Q_PROPERTY(bool crashed READ crashed NOTIFY progressChanged)
    // The goals shown are of an earlier text or place, or there are none yet.
    Q_PROPERTY(bool waiting READ waiting NOTIFY waitingChanged)
    Q_PROPERTY(bool inProof READ inProof NOTIFY goalsChanged)
    Q_PROPERTY(QStringList goals READ goals NOTIFY goalsChanged)
    Q_PROPERTY(QString expected READ expected NOTIFY goalsChanged)
    Q_PROPERTY(MessageModel *messages READ messages CONSTANT)
    Q_PROPERTY(Names *names READ names CONSTANT)
    Q_PROPERTY(int errors READ errors NOTIFY messagesChanged)
    Q_PROPERTY(int warnings READ warnings NOTIFY messagesChanged)
    // "", "changed" (someone else wrote the file), "nottext" (it isn't UTF-8),
    // "unreadable" or "failed".
    // The detail is why, or for a changed file "nottext" when it can't be loaded
    // and "restored" when the text is from a session that couldn't save it.
    Q_PROPERTY(QString saveProblem READ saveProblem NOTIFY saveProblemChanged)
    Q_PROPERTY(QString saveDetail READ saveDetail NOTIFY saveProblemChanged)

public:
    Backend(Theme *theme, const QString &file, QObject *parent = nullptr);
    ~Backend() override;

    static QString defaultFile();

    QString lean() const;
    QString leanDetail() const { return leanLaunched() ? m_server.detail() : reason(m_server.detail()); }
    bool leanLaunched() const { return m_server.launched(); }
    QString chosenLean() const { return qEnvironmentVariable("OMAPROOF_LEAN"); }
    bool busy() const { return m_server.busy(); }
    bool crashed() const { return m_server.crashed(); }
    bool waiting() const { return m_waiting; }
    bool inProof() const { return m_goals.inProof; }
    QStringList goals() const { return m_goals.goals; }
    QString expected() const { return m_goals.expected; }
    MessageModel *messages() { return &m_messages; }
    Names *names() { return &m_names; }
    int errors() const { return m_messages.count(1); }
    int warnings() const { return m_messages.count(2); }
    QString saveProblem() const { return m_saveProblem; }
    QString saveDetail() const { return reason(m_saveDetail); }

    // The editor hands over its document, sets the text to open with, and
    // says so. In that order the text is colored as it is laid out, once.
    Q_INVOKABLE void attach(QQuickTextDocument *document);
    Q_INVOKABLE QString load();
    Q_INVOKABLE void opened();
    // Where the cursor starts: in the first run's example, inside its proof.
    Q_INVOKABLE int firstPosition() const;

    Q_INVOKABLE void startLean();
    Q_INVOKABLE void setCursor(int position);
    // Saves now. False when the text isn't on disk, and saveProblem says why.
    Q_INVOKABLE bool save();
    Q_INVOKABLE void keepMine();
    // The file as it is on disk, for the editor to show instead.
    Q_INVOKABLE QString takeTheirs();
    // Another look at a file that couldn't be read when the app opened.
    Q_INVOKABLE QString readAgain();
    // Lets go of what isn't saved, as the user leaves without it.
    Q_INVOKABLE void discard();

    // Puts another text in the editor's place, as one edit that can be undone.
    Q_INVOKABLE void replace(const QString &text);

    Q_INVOKABLE int lineOf(int position) const;
    Q_INVOKABLE int positionOfLine(int line) const;
    Q_INVOKABLE int lineCount() const;

    // Each returns where the cursor goes, or -1 to leave it alone.
    Q_INVOKABLE int newline(int start, int end);
    // Takes away one step of indentation; false when that isn't what is before the cursor.
    Q_INVOKABLE bool backspace(int start, int end);
    Q_INVOKABLE int tab(int start, int end);
    Q_INVOKABLE void outdent(int start, int end);
    Q_INVOKABLE void toggleComment(int start, int end);
    // The next (1) or previous (-1) message's row, and where a row's text is.
    Q_INVOKABLE int messageFrom(int position, int direction) const { return m_messages.from(position, direction); }
    Q_INVOKABLE int messageStart(int row) const { return m_messages.start(row); }
    // The first message on a line, or -1.
    Q_INVOKABLE int messageOn(int line) const { return m_messages.on(line); }
    Q_INVOKABLE void askNames();
    // What the name or the tactic there is; `informed` has the answer.
    Q_INVOKABLE void askInfo(int position);
    // Makes an edit Lean suggests; where the cursor goes, or -1.
    Q_INVOKABLE int useSuggestion(int row, int suggestion) { return m_messages.use(row, suggestion); }
    Q_INVOKABLE int suggestionOn(int line) const { return m_messages.offerOn(line); }

    // The match at or after a position (0), or the one after (1) or before (-1)
    // it, going around: its start and end, its place among them all, and how
    // many there are. Capitals matter only when there are some in the text sought.
    Q_INVOKABLE QVariantMap find(const QString &sought, int from, int direction) const;
    // Symbols by name in the field for what to find, too.
    Q_INVOKABLE void attachFind(QQuickTextDocument *document) { m_findAbbreviations.setDocument(document->textDocument()); }
    Q_INVOKABLE void setFindCursor(int position) { m_findAbbreviations.setCursor(position); }
    Q_INVOKABLE bool finishFind() { return m_findAbbreviations.finish(); }

    // What to mark in the lines on screen.
    Q_INVOKABLE QVariantList marks(int firstLine, int lastLine) const;

    // Lays code out left to right. TextEdit gives a whole text the direction of
    // its first letters, or of the desktop, again at every change; so a comment
    // in Arabic would turn the code below it around unless this follows each.
    Q_INVOKABLE static void leftToRight(QQuickTextDocument *document);

    Q_INVOKABLE void copy(const QString &text);

signals:
    void leanChanged();
    void progressChanged();
    void goalsChanged();
    void waitingChanged();
    // Another program wrote the file, and there was nothing unsaved here.
    void fileChanged(const QString &text);
    void messagesChanged();
    void saveProblemChanged();
    void cursorMoved(int position);
    // Its type, and what is written about it as HTML; both empty for nothing.
    void informed(const QString &code, const QString &prose, int position);

private:
    QString text() const;
    int positionAt(int line, int column) const;
    int lastLineOf(int start, int end) const;
    void sync();
    static QString reason(const QString &system);
    void setWaiting(bool waiting);
    void watchFile();
    void lookAtFile();
    void putAside(const QString &text);
    void setSaveProblem(const QString &problem, const QString &detail = {});
    void setDiagnostics(const QList<LeanServer::Diagnostic> &diagnostics);
    void watchForLean();
    QByteArray toolchains() const;

    Theme *m_theme;
    Scratch m_scratch;
    LeanServer m_server;
    LeanServer::Goals m_goals;
    Abbreviations m_abbreviations, m_findAbbreviations;
    Names m_names{&m_server, &m_abbreviations};
    Highlighter *m_highlighter = nullptr;
    QPointer<QTextDocument> m_document;
    MessageModel m_messages;
    QString m_saved, m_example;
    // Text that can't be saved waits in a file of its own, for the next launch
    // to bring back should this one end before the user has decided.
    QString m_asidePath;
    bool m_aside = false, m_restored = false;
    int m_cursor = 0;
    bool m_waiting = true, m_typed = false;
    QTimer m_sync, m_save, m_installed, m_late, m_written;
    QFileSystemWatcher m_file;
    QByteArray m_toolchains;
    QFileSystemWatcher m_installs;
    QString m_saveProblem, m_saveDetail;
};
