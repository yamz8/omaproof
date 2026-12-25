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
    Q_PROPERTY(bool inProof READ inProof NOTIFY goalsChanged)
    Q_PROPERTY(QStringList goals READ goals NOTIFY goalsChanged)
    Q_PROPERTY(QString expected READ expected NOTIFY goalsChanged)
    Q_PROPERTY(MessageModel *messages READ messages CONSTANT)
    Q_PROPERTY(int errors READ errors NOTIFY messagesChanged)
    Q_PROPERTY(int warnings READ warnings NOTIFY messagesChanged)
    // "", "changed" (someone else wrote the file), "nottext" (it isn't UTF-8),
    // "unreadable" or "failed".
    // The detail is the system's word on it, or "nottext" for a changed file that
    // can't be loaded.
    Q_PROPERTY(QString saveProblem READ saveProblem NOTIFY saveProblemChanged)
    Q_PROPERTY(QString saveDetail READ saveDetail NOTIFY saveProblemChanged)

public:
    Backend(Theme *theme, const QString &file, QObject *parent = nullptr);
    ~Backend() override;

    static QString defaultFile();

    QString lean() const;
    QString leanDetail() const { return m_server.detail(); }
    bool leanLaunched() const { return m_server.launched(); }
    QString chosenLean() const { return qEnvironmentVariable("OMAPROOF_LEAN"); }
    bool busy() const { return m_server.busy(); }
    bool crashed() const { return m_server.crashed(); }
    bool inProof() const { return m_goals.inProof; }
    QStringList goals() const { return m_goals.goals; }
    QString expected() const { return m_goals.expected; }
    MessageModel *messages() { return &m_messages; }
    int errors() const { return m_messages.count(1); }
    int warnings() const { return m_messages.count(2); }
    QString saveProblem() const { return m_saveProblem; }
    QString saveDetail() const { return m_saveDetail; }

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

    Q_INVOKABLE int lineOf(int position) const;
    Q_INVOKABLE int positionOfLine(int line) const;
    Q_INVOKABLE int lineCount() const;

    // Each returns where the cursor goes, or -1 to leave it alone.
    Q_INVOKABLE int newline(int start, int end);
    Q_INVOKABLE int tab(int start, int end);
    Q_INVOKABLE void outdent(int start, int end);
    Q_INVOKABLE void toggleComment(int start, int end);
    // The next (1) or previous (-1) message's row, and where a row's text is.
    Q_INVOKABLE int messageFrom(int position, int direction) const { return m_messages.from(position, direction); }
    Q_INVOKABLE int messageStart(int row) const { return m_messages.start(row); }
    // What to mark in the lines on screen.
    Q_INVOKABLE QVariantList marks(int firstLine, int lastLine) const;

    Q_INVOKABLE void copy(const QString &text);

signals:
    void leanChanged();
    void progressChanged();
    void goalsChanged();
    void messagesChanged();
    void saveProblemChanged();
    void cursorMoved(int position);

private:
    QString text() const;
    int positionAt(int line, int column) const;
    int lastLineOf(int start, int end) const;
    void sync();
    void setSaveProblem(const QString &problem, const QString &detail = {});
    void setDiagnostics(const QList<LeanServer::Diagnostic> &diagnostics);
    void watchForLean();
    QByteArray toolchains() const;

    Theme *m_theme;
    Scratch m_scratch;
    LeanServer m_server;
    LeanServer::Goals m_goals;
    Abbreviations m_abbreviations;
    Highlighter *m_highlighter = nullptr;
    QPointer<QTextDocument> m_document;
    MessageModel m_messages;
    QString m_saved, m_example;
    int m_cursor = 0;
    QTimer m_sync, m_save, m_installed;
    QByteArray m_toolchains;
    QFileSystemWatcher m_installs;
    QString m_saveProblem, m_saveDetail;
};
