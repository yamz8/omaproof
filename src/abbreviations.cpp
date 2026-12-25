#include "abbreviations.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

static const QString cursorMark = "$CURSOR";

Abbreviations::Abbreviations(QObject *parent) : QObject(parent) {
    QFile file(":/abbreviations.json");
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject table = QJsonDocument::fromJson(file.readAll()).object();
        for (auto it = table.begin(); it != table.end(); ++it)
            m_table.insert(it.key(), it.value().toString());
    }
}

void Abbreviations::setDocument(QTextDocument *document) {
    if (m_document)
        m_document->disconnect(this);
    clear();
    m_document = document;
    connect(document, &QTextDocument::contentsChange, this, &Abbreviations::changed);
}

bool Abbreviations::begins(const QString &name) const {
    // The map is sorted, so the first key from the name on begins with it, if any does.
    const auto it = m_table.lowerBound(name);
    return it != m_table.end() && it.key().startsWith(name);
}

QString Abbreviations::symbol(const QString &name) const {
    if (name.isEmpty())
        return {};
    QString best;
    for (auto it = m_table.lowerBound(name); it != m_table.end() && it.key().startsWith(name); ++it)
        if (best.isEmpty() || it.key().size() < best.size())
            best = it.key();
    return m_table.value(best);
}

void Abbreviations::clear() {
    m_start = {};
    m_end = -1;
}

QString Abbreviations::typed() const {
    QTextCursor cursor(m_start);
    cursor.setPosition(m_start.position() + 1);
    cursor.setPosition(m_end, QTextCursor::KeepAnchor);
    return cursor.selectedText();
}

void Abbreviations::changed(int position, int removed, int added) {
    // The highlighter reports its recoloring as text replaced by itself.
    if (m_editing || (removed == added && added != 1))
        return;
    const bool typing = removed == 0 && added == 1 && !m_document->isRedoAvailable();
    if (m_start.isNull()) {
        if (!typing || m_document->characterAt(position) != '\\')
            return;
        m_start = QTextCursor(m_document);
        m_start.setPosition(position);
        m_start.setKeepPositionOnInsert(true);
        m_end = position + 1;
    } else if (typing && position == m_end) {
        m_end = position + 1;
        // The document can't be edited while it reports a change.
        if (!m_queued) {
            m_queued = true;
            QMetaObject::invokeMethod(this, &Abbreviations::process, Qt::QueuedConnection);
        }
    } else if (added == 0 && position + removed == m_end && position > m_start.position()) {
        m_end = position; // Backspace within the name.
    } else {
        clear();
        // Typing elsewhere may itself begin a new one.
        if (typing)
            changed(position, removed, added);
    }
}

void Abbreviations::process() {
    m_queued = false;
    while (!m_start.isNull()) {
        const QString name = typed();
        if (name.isEmpty())
            return;
        if (begins(name)) {
            const auto it = m_table.lowerBound(name);
            const auto next = std::next(it);
            if (it.key() == name && (next == m_table.end() || !next.key().startsWith(name)))
                expand(name.size());
            return;
        }
        qsizetype length = name.size() - 1;
        while (length > 0 && !begins(name.left(length)))
            --length;
        const int rest = m_end - (m_start.position() + 1 + length);
        const int end = m_end;
        const int before = m_document->characterCount();
        if (length > 0)
            expand(length);
        else
            clear();
        // What ended the name may be the next one's backslash.
        const int shifted = end + m_document->characterCount() - before;
        if (name.size() == length || m_document->characterAt(shifted - rest) != '\\')
            return;
        m_start = QTextCursor(m_document);
        m_start.setPosition(shifted - rest);
        m_start.setKeepPositionOnInsert(true);
        m_end = shifted;
    }
}

bool Abbreviations::finish() {
    if (m_start.isNull())
        return false;
    const QString name = typed();
    if (name.isEmpty() || !begins(name)) {
        clear();
        return false;
    }
    expand(name.size());
    return true;
}

void Abbreviations::expand(int length) {
    const int start = m_start.position();
    QTextCursor cursor(m_document);
    cursor.setPosition(start + 1);
    cursor.setPosition(start + 1 + length, QTextCursor::KeepAnchor);
    QString text = symbol(cursor.selectedText());
    const qsizetype mark = text.indexOf(cursorMark);
    text.remove(cursorMark);
    cursor.setPosition(start);
    cursor.setPosition(start + 1 + length, QTextCursor::KeepAnchor);
    const bool atEnd = m_end == start + 1 + length;
    clear();
    m_editing = true;
    cursor.insertText(text);
    m_editing = false;
    if (mark >= 0 && atEnd)
        emit cursorMoved(start + mark);
}
