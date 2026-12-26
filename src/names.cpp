#include "names.h"

#include <QSet>
#include <QTextBlock>
#include <QTextCursor>

#include <algorithm>

namespace {
constexpr int most = 60;

bool inName(QChar c) {
    return c.isLetterOrNumber() || c.isSurrogate() || c == '_' || c == '\'' || c == '!' || c == '?';
}
}

Names::Names(LeanServer *server, QObject *parent) : QObject(parent), m_server(server) {
    // Once the edit and the cursor's move that follows it are both through.
    m_look.setSingleShot(true);
    m_look.setInterval(0);
    connect(&m_look, &QTimer::timeout, this, &Names::look);
    connect(server, &LeanServer::named, this, [this](const QList<LeanServer::Name> &names, bool made) {
        if (m_start < 0 || m_answered || m_wanted)
            return;
        const Word now = word();
        if (now.start != m_start || !now.part.startsWith(m_asked))
            return;
        m_answered = true;
        // Where a name is being made up, those there are would be in the way.
        m_names = made && !m_explicit ? QList<LeanServer::Name>() : names;
        if (made && !m_explicit)
            m_answered = false;
        filter();
    });
    connect(server, &LeanServer::nameDetailed, this, [this](const QString &label, const QString &detail) {
        if (!open() || m_shown[m_index].label != label || detail == m_detail)
            return;
        m_detail = detail;
        emit detailChanged();
    });
}

void Names::setDocument(QTextDocument *document) {
    m_document = document;
    m_count = document->characterCount();
    connect(document, &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
        const int count = m_document->characterCount();
        // The highlighter reports its recoloring as a change, too.
        if (count == m_count && removed == added && added != 1)
            return;
        // Not what an undo or a redo brings back.
        m_typed = count == m_count + 1 && !m_document->isRedoAvailable() && !m_taking;
        m_count = count;
        m_edited = true;
        m_look.start();
    });
}

void Names::setCursor(int position) {
    m_cursor = position;
    if (m_document)
        m_look.start();
}

Names::Word Names::word() const {
    Word word;
    const QTextBlock block = m_document->findBlock(m_cursor);
    const QString line = block.text();
    const int end = std::clamp(m_cursor - block.position(), 0, int(line.size()));
    int from = end;
    while (from > 0 && inName(line[from - 1]))
        --from;
    word.start = block.position() + from;
    word.part = line.mid(from, end - from);
    word.more = end < line.size() && inName(line[end]);
    word.dotted = from > 0 && line[from - 1] == '.';
    const int before = from - (word.dotted ? 2 : 1);
    word.before = before >= 0 ? line[before] : QChar(' ');
    return word;
}

void Names::look() {
    if (!m_document)
        return;
    const bool edited = std::exchange(m_edited, false), typed = std::exchange(m_typed, false);
    const Word now = word();
    if (now.start != m_dismissed)
        m_dismissed = -1;
    if (!edited) {
        // The cursor went elsewhere.
        if (m_start >= 0 && (now.start != m_start || now.more || !now.part.startsWith(m_asked)))
            close();
        return;
    }
    const bool same = m_start == now.start && now.part.startsWith(m_asked) && !now.more;
    if (same && m_answered) {
        filter();
        return;
    }
    if (same && m_wanted)
        return;
    // One letter says too little, and a number is no name. A symbol's name
    // follows a backslash.
    const bool begun = now.dotted ? (inName(now.before) && !now.before.isDigit()) || now.before == ')' || now.before == QChar(0x27E9)
                                  : now.part.size() >= 2;
    const bool wants = begun && !now.more && now.before != '\\' && (now.part.isEmpty() || !now.part[0].isDigit());
    // Taking letters away keeps an open list, and doesn't bring one.
    if (!wants || now.start == m_dismissed || !(typed || (m_start == now.start && open()))) {
        close();
        return;
    }
    if (m_start != now.start)
        close();
    m_start = now.start;
    m_wanted = true;
    m_answered = m_explicit = false;
    m_asked = now.part;
}

void Names::ask() {
    if (!m_document)
        return;
    close();
    const Word now = word();
    m_dismissed = -1;
    m_start = now.start;
    m_asked = now.part;
    m_wanted = m_explicit = true;
}

void Names::synced() {
    if (m_look.isActive()) {
        m_look.stop();
        look();
    }
    if (!m_wanted || m_start < 0)
        return;
    m_wanted = false;
    m_asked = word().part;
    const QTextBlock block = m_document->findBlock(m_cursor);
    m_server->requestNames(block.blockNumber(), m_cursor - block.position());
}

QList<LeanServer::Name> Names::match(const QList<LeanServer::Name> &names, const QString &typed, int count) {
    struct Rank {
        int kind;
        qsizetype size;
        const LeanServer::Name *name;
    };
    QList<Rank> ranks;
    QSet<QString> seen;
    for (const LeanServer::Name &name : names) {
        const QString &label = name.label;
        const qsizetype last = label.lastIndexOf('.') + 1;
        int kind = 0;
        if (!typed.isEmpty()) {
            const qsizetype at = label.indexOf(typed, 0, Qt::CaseInsensitive);
            if (at < 0)
                continue;
            if (label.startsWith(typed))
                kind = 0;
            else if (at == 0)
                kind = 1;
            else if (label.mid(last).startsWith(typed))
                kind = 2;
            else if (label.contains("_" + typed) || label.contains("." + typed))
                kind = 3;
            else
                kind = 4;
        }
        if (seen.contains(label))
            continue;
        seen << label;
        ranks << Rank{kind, label.size(), &name};
    }
    const auto before = [](const Rank &a, const Rank &b) {
        return a.kind != b.kind ? a.kind < b.kind : a.size != b.size ? a.size < b.size : a.name->label < b.name->label;
    };
    const auto end = ranks.begin() + std::min<qsizetype>(count, ranks.size());
    std::partial_sort(ranks.begin(), end, ranks.end(), before);
    QList<LeanServer::Name> found;
    for (auto it = ranks.begin(); it != end; ++it)
        found << *it->name;
    return found;
}

void Names::filter() {
    const QString typed = word().part;
    QList<LeanServer::Name> found = match(m_names, typed, most);
    // Nothing is left to say once the only one is written out.
    if (found.size() == 1 && found[0].label == typed)
        found.clear();
    show(found);
}

void Names::show(const QList<LeanServer::Name> &names) {
    if (names.isEmpty() && m_list.isEmpty())
        return;
    // Stay with the name the user went to.
    const QString chosen = m_chosen && open() ? m_list[m_index] : QString();
    m_shown = names;
    m_list.clear();
    for (const LeanServer::Name &name : names)
        m_list << name.label;
    const qsizetype kept = chosen.isEmpty() ? -1 : m_list.indexOf(chosen);
    m_chosen = kept >= 0;
    m_index = std::max(0, int(kept));
    emit changed();
    askDetail();
}

void Names::askDetail() {
    if (!m_detail.isEmpty()) {
        m_detail.clear();
        emit detailChanged();
    }
    if (open())
        m_server->requestNameDetail(m_shown[m_index]);
}

void Names::move(int by) {
    if (!open())
        return;
    m_index = std::clamp(m_index + by, 0, int(m_list.size()) - 1);
    m_chosen = true;
    emit changed();
    askDetail();
}

int Names::take(int index) {
    if (index < 0 || index >= m_list.size() || !m_document || m_start > m_cursor)
        return -1;
    const QString name = m_list[index];
    QTextCursor cursor(m_document);
    cursor.setPosition(m_start);
    cursor.setPosition(m_cursor, QTextCursor::KeepAnchor);
    close();
    m_taking = true;
    cursor.insertText(name);
    m_taking = false;
    return cursor.position();
}

void Names::dismiss() {
    const int start = m_start;
    close();
    m_dismissed = start;
}

void Names::close() {
    m_server->forgetNames();
    m_start = -1;
    m_wanted = m_answered = m_explicit = false;
    m_asked.clear();
    m_names.clear();
    show({});
}
