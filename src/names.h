#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTextDocument>
#include <QTimer>

#include "abbreviations.h"
#include "leanserver.h"

// The names Lean knows that continue the word being typed. The list comes by
// itself where a name is used, not where one is being made up, and only a key
// meant for it takes a name from it.
class Names : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open NOTIFY changed)
    Q_PROPERTY(QStringList list READ list NOTIFY changed)
    Q_PROPERTY(int index READ index NOTIFY changed)
    // The type of the chosen one, or what it does.
    Q_PROPERTY(QString detail READ detail NOTIFY detailChanged)
    // Where the word begins.
    Q_PROPERTY(int start READ start NOTIFY changed)

public:
    Names(LeanServer *server, const Abbreviations *symbols, QObject *parent = nullptr);

    void setDocument(QTextDocument *document);
    void setCursor(int position);
    // Lean has the text as it is now, so it can be asked.
    void synced();

    bool open() const { return !m_list.isEmpty(); }
    QStringList list() const { return m_list; }
    int index() const { return m_index; }
    QString detail() const { return m_detail; }
    int start() const { return m_start; }

    // Asks for the names here, whatever is before the cursor. The next sync does it.
    void ask();
    // Keys can come faster than the list follows the text; this catches it up,
    // for a key that is about to act on the list.
    Q_INVOKABLE void settle();
    Q_INVOKABLE void move(int by);
    // Whether the user went to a name, so that Return takes it.
    Q_INVOKABLE bool chosen() const { return open() && m_chosen; }
    // Writes the name; where the cursor goes, or -1.
    Q_INVOKABLE int take(int index);
    Q_INVOKABLE void close();
    // Closes it, until another word is begun.
    Q_INVOKABLE void dismiss();

    // Those that match what is typed, the likeliest first.
    static QList<LeanServer::Name> match(const QList<LeanServer::Name> &names, const QString &typed, int most);

signals:
    void changed();
    void detailChanged();

private:
    struct Word {
        int start = 0;     // Of the part after the last dot.
        QString part;      // That part, up to the cursor.
        bool dotted = false, more = false; // More of it follows the cursor.
        QChar before;      // What is before the dot.
        bool number = false; // What is before the dot is one.
    };
    Word word() const;
    void look();
    void filter();
    void show(const QList<LeanServer::Name> &names);
    void askDetail();

    LeanServer *m_server;
    const Abbreviations *m_symbols;
    QPointer<QTextDocument> m_document;
    QTimer m_look;
    int m_cursor = 0, m_count = 0;
    bool m_edited = false, m_typed = false, m_taking = false;
    // The word asked about, as it was then, and Lean's answer.
    int m_start = -1, m_dismissed = -1;
    QString m_asked;
    bool m_wanted = false, m_answered = false, m_explicit = false;
    QList<LeanServer::Name> m_names, m_shown;
    QStringList m_list;
    int m_index = 0;
    bool m_chosen = false;
    QString m_detail;
};
