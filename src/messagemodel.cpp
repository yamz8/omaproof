#include "messagemodel.h"

#include <QHash>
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
    case SuggestionsRole: {
        QStringList texts;
        for (const Offer &offer : message.offers)
            texts << offer.text.simplified();
        return texts;
    }
    default: return {};
    }
}

QHash<int, QByteArray> MessageModel::roleNames() const {
    return {{StartRole, "start"}, {LineRole, "line"}, {SeverityRole, "severity"}, {TextRole, "message"}, {SuggestionsRole, "suggestions"}};
}

static QTextCursor cursorIn(QTextDocument *document, int line, int column) {
    QTextCursor cursor(document);
    const QTextBlock block = document->findBlockByNumber(line);
    cursor.setPosition(block.isValid() ? block.position() + std::clamp(column, 0, block.length() - 1)
                                       : document->characterCount() - 1);
    return cursor;
}

void MessageModel::set(QTextDocument *document, const QList<LeanServer::Diagnostic> &diagnostics) {
    auto cursorAt = [&](int line, int column) { return cursorIn(document, line, column); };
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
    // Lean is asked for its offers again; until then the ones here will do.
    // Each goes by its place, as the same words elsewhere offer another edit.
    QHash<int, const Message *> offering;
    for (const Message &old : std::as_const(m_messages))
        if (!old.offers.isEmpty())
            offering.insert(old.start.position(), &old);
    if (!offering.isEmpty())
        for (Message &message : next)
            if (const Message *old = offering.value(message.start.position()); old && old->same(message))
                message.offers = old->offers;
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
        emit dataChanged(index(0), index(after - 1), {StartRole, LineRole, SuggestionsRole});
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

void MessageModel::suggest(QTextDocument *document, int line, int column, const QList<LeanServer::Suggestion> &suggestions) {
    const int position = cursorIn(document, line, column).position();
    for (int row = 0; row < m_messages.size(); ++row) {
        if (start(row) != position || !m_messages[row].text.contains("Try this"))
            continue;
        QList<Offer> offers;
        for (const auto &s : suggestions) {
            QTextCursor place = cursorIn(document, s.startLine, s.startColumn);
            place.setPosition(cursorIn(document, s.endLine, s.endColumn).position(), QTextCursor::KeepAnchor);
            offers << Offer{place, place.selectedText(), s.text};
        }
        m_messages[row].offers = offers;
        emit dataChanged(index(row), index(row), {SuggestionsRole});
    }
}

int MessageModel::use(int row, int suggestion) {
    if (row < 0 || row >= m_messages.size() || suggestion < 0 || suggestion >= m_messages[row].offers.size())
        return -1;
    // A copy: the edit changes the messages.
    Offer offer = m_messages[row].offers[suggestion];
    if (offer.place.selectedText() != offer.replaces || offer.replaces.isEmpty())
        return -1;
    offer.place.insertText(offer.text);
    return offer.place.position();
}

int MessageModel::offerOn(int line) const {
    for (int row = 0; row < m_messages.size(); ++row)
        if (m_messages[row].line == line && !m_messages[row].offers.isEmpty())
            return row;
    return -1;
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
