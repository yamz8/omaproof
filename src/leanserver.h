#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QProcess>
#include <QStringList>

// Talks to Lean's own language server (`lean --server`, or `lake serve` in a
// Lake project) over stdio: LSP, plus Lean's requests for the goals at a
// position. It holds one document and knows nothing of the window.
class LeanServer : public QObject {
    Q_OBJECT

public:
    enum class State { Missing, Starting, Ready, Failed };

    // Zero-based lines and UTF-16 columns, as LSP counts them, which is how
    // QTextDocument counts too.
    struct Diagnostic {
        int startLine = 0, startColumn = 0, endLine = 0, endColumn = 0;
        int severity = 1; // 1 error, 2 warning, 3 information, 4 hint
        QString text;
    };

    // The goals at a position. Outside a tactic proof there are none to speak
    // of, which isn't the same as a proof with none left.
    struct Goals {
        bool inProof = false;
        QStringList goals;
        QString expected;
        bool operator==(const Goals &o) const {
            return inProof == o.inProof && goals == o.goals && expected == o.expected;
        }
    };

    // An edit Lean offers with a "Try this" message.
    struct Suggestion {
        int startLine = 0, startColumn = 0, endLine = 0, endColumn = 0;
        QString text;
    };

    // A name that could go where the cursor is, with what Lean needs to be
    // asked more about it.
    struct Name {
        QString label;
        QJsonObject item;
    };

    explicit LeanServer(QObject *parent = nullptr);
    ~LeanServer() override;

    // Lean's executable: $OMAPROOF_LEAN if set, else on the PATH, else where
    // elan and mise put it, since the launcher's PATH may have neither.
    static QString findLean();

    // Starts, or starts over, on the file's text.
    void start(const QString &lean, const QString &file, const QString &text);
    void setText(const QString &text);
    void requestGoals(int line, int column);
    // One at a time, the last asked for next: with a library such as Mathlib the
    // first answer takes Lean minutes, which a cancelled request would lose.
    void requestNames(int line, int column);
    // The answer on its way is no longer wanted.
    void forgetNames();
    void requestNameDetail(const Name &name);
    // What the name or the tactic at a position is.
    void requestInfo(int line, int column);

    // The text Lean's answers are about.
    QString text() const { return m_text; }
    State state() const { return m_state; }
    // What Lean last said on stderr: a download's progress, or why it stopped.
    QString detail() const { return m_detail; }
    // False when the program itself couldn't be run.
    bool launched() const { return m_launched; }
    bool busy() const { return m_busy; }
    // Lean's worker crashed on the text; the next edit starts a new one.
    bool crashed() const { return m_crashed; }

signals:
    void stateChanged();
    void progressChanged();
    void diagnosticsChanged(const QList<LeanServer::Diagnostic> &diagnostics);
    // What Lean offers for the message that starts there.
    void suggested(int line, int column, const QList<LeanServer::Suggestion> &suggestions);
    void goalsChanged(const LeanServer::Goals &goals);
    // `made`: a name is being made up there, or Lean can't tell yet.
    void named(const QList<LeanServer::Name> &names, bool made);
    void nameDetailed(const QString &label, const QString &detail);
    // In Markdown, about the text from the line and column on; empty for nothing.
    void informed(const QString &markdown, int line, int column);

private:
    // Lets the running server go; `wait` until it has, when the app quits.
    void stop(bool wait = false);
    void setState(State state, const QString &detail = {});
    void setProgress(bool busy, bool crashed);
    void newVersion();
    int request(const QString &method, const QJsonObject &params);
    void notify(const QString &method, const QJsonObject &params);
    void send(QJsonObject message);
    void read();
    void readErrors();
    void handle(const QJsonObject &message);
    void openDocument();
    void askSuggestions(const QList<Diagnostic> &diagnostics);
    void readSuggestions(int line, int column, const QJsonArray &actions);
    void askGoals();
    void cancelGoals();
    void cancel(int *id);
    QJsonObject at(int line, int column) const;

    QProcess *m_process = nullptr;
    State m_state = State::Missing;
    QString m_detail;
    QByteArray m_buffer, m_errors;
    QString m_uri, m_text;
    int m_version = 0, m_nextId = 0;
    int m_initializeId = -1, m_goalId = -1, m_termId = -1, m_namesId = -1, m_detailId = -1, m_infoId = -1;
    // Requests for this version's suggestions and where their messages start,
    // and the messages asked about.
    QHash<int, QPair<int, int>> m_suggestionIds;
    QSet<QString> m_asked;
    bool m_namesWanted = false;
    QPair<int, int> m_askedNames{-1, -1}, m_nextNames{-1, -1};
    int m_line = 0, m_column = 0;
    bool m_wantsGoals = false, m_launched = true;
    Goals m_pending;
    bool m_busy = false, m_crashed = false;
    // Lean calls a bad import fatal, as it does a crash; only the import comes
    // with an error to show.
    bool m_fatal = false, m_explained = false;
};
