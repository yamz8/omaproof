#include "messagemodel.h"

#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>

QVariant MessageModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_messages.size())
        return {};
    const Message &message = m_messages[index.row()];
    switch (role) {
    case StartRole: return message.start.position();
    case LineRole: return message.line;
    case SeverityRole: return message.severity;
    case TextRole: return message.text;
    default: return {};
    }
}

QHash<int, QByteArray> MessageModel::roleNames() const {
    return {{StartRole, "start"}, {LineRole, "line"}, {SeverityRole, "severity"}, {TextRole, "message"}};
}

void MessageModel::set(QTextDocument *document, const QList<LeanServer::Diagnostic> &diagnostics) {
    auto cursorAt = [&](int line, int column) {
        QTextCursor cursor(document);
        const QTextBlock block = document->findBlockByNumber(line);
        cursor.setPosition(block.isValid() ? block.position() + std::clamp(column, 0, block.length() - 1)
                                           : document->characterCount() - 1);
        return cursor;
    };
    QList<Message> next;
    for (const auto &d : diagnostics) {
        // Cursors, so a message stays with its text while Lean checks an edit.
        const QTextCursor start = cursorAt(d.startLine, d.startColumn);
        next << Message{start, cursorAt(d.endLine, d.endColumn), d.severity, d.text, start.blockNumber() + 1};
    }
    std::stable_sort(next.begin(), next.end(),
                     [](const Message &a, const Message &b) { return a.start.position() < b.start.position(); });

    // What is the same at the beginning and at the end stays in place.
    const int before = int(m_messages.size()), after = int(next.size()), least = std::min(before, after);
    int head = 0, tail = 0;
    while (head < least && m_messages[head].same(next[head]))
        ++head;
    while (tail < least - head && m_messages[before - 1 - tail].same(next[after - 1 - tail]))
        ++tail;
    if (before - tail > head) {
        beginRemoveRows({}, head, before - tail - 1);
        m_messages.remove(head, before - tail - head);
        endRemoveRows();
    }
    if (after - tail > head) {
        beginInsertRows({}, head, after - tail - 1);
        m_messages = next;
        endInsertRows();
    }
    m_messages = next;
    if (after)
        emit dataChanged(index(0), index(after - 1), {StartRole, LineRole});
}

void MessageModel::moved() {
    int first = -1, last = -1;
    for (int row = 0; row < m_messages.size(); ++row) {
        const int line = m_messages[row].start.blockNumber() + 1;
        if (line == m_messages[row].line)
            continue;
        m_messages[row].line = line;
        first = first < 0 ? row : first;
        last = row;
    }
    if (first >= 0)
        emit dataChanged(index(first), index(last), {StartRole, LineRole});
}

int MessageModel::count(int severity) const {
    return int(std::count_if(m_messages.begin(), m_messages.end(),
                             [&](const Message &message) { return message.severity == severity; }));
}

int MessageModel::start(int row) const {
    return row >= 0 && row < m_messages.size() ? m_messages[row].start.position() : -1;
}

int MessageModel::on(int line) const {
    for (int row = 0; row < m_messages.size(); ++row)
        if (m_messages[row].line == line)
            return row;
    return -1;
}

int MessageModel::from(int position, int direction) const {
    const int size = int(m_messages.size());
    if (direction > 0) {
        for (int row = 0; row < size; ++row)
            if (start(row) > position)
                return row;
        return size ? 0 : -1;
    }
    for (int row = size - 1; row >= 0; --row)
        if (start(row) < position)
            return row;
    return size - 1;
}

QVariantList MessageModel::between(int from, int to) const {
    QVariantList list;
    for (const Message &message : m_messages) {
        const int start = message.start.position();
        if (start < from || start > to)
            continue;
        const QTextBlock block = message.start.block();
        list << QVariantMap{{"start", start}, {"severity", message.severity},
                            {"end", std::min(message.end.position(), block.position() + block.length() - 1)}};
    }
    return list;
}
