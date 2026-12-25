#pragma once

#include <QAbstractListModel>
#include <QTextCursor>

#include "leanserver.h"

// Lean's messages, in the order of the text. An edit moves them and a new
// check replaces only those that differ, so the window keeps what it shows
// (and a selection in it) rather than building it again on every key.
class MessageModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { StartRole = Qt::UserRole + 1, LineRole, SeverityRole, TextRole };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_messages.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void set(QTextDocument *document, const QList<LeanServer::Diagnostic> &diagnostics);
    // The text changed, and the messages' lines with it.
    void moved();

    int count(int severity) const;
    int start(int row) const;
    // The next (1) or previous (-1) message from a position, going around; -1 without any.
    int from(int position, int direction) const;
    int on(int line) const;
    // Start, end and severity of those that begin between two positions. Only
    // the first line of a long range counts.
    QVariantList between(int from, int to) const;

private:
    struct Message {
        QTextCursor start, end;
        int severity = 1;
        QString text;
        int line = 0;
        bool same(const Message &o) const { return severity == o.severity && text == o.text; }
    };

    QList<Message> m_messages;
};
