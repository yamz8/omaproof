#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTextBlock>

#include "highlighter.h"

namespace {
const QString indentUnit = "  ";
}

Backend::Backend(Theme *theme, const QString &file, QObject *parent)
    : QObject(parent), m_theme(theme), m_scratch(file) {
    connect(&m_server, &LeanServer::stateChanged, this, [this] {
        if (m_server.state() != LeanServer::State::Ready) {
            setDiagnostics({});
            m_goals = {};
            emit goalsChanged();
        }
        watchForLean();
        emit leanChanged();
    });
    connect(&m_server, &LeanServer::progressChanged, this, &Backend::progressChanged);
    connect(&m_server, &LeanServer::diagnosticsChanged, this, &Backend::setDiagnostics);
    connect(&m_server, &LeanServer::goalsChanged, this, [this](const LeanServer::Goals &goals) {
        if (goals == m_goals)
            return;
        m_goals = goals;
        emit goalsChanged();
    });
    connect(&m_abbreviations, &Abbreviations::cursorMoved, this, &Backend::cursorMoved);
    connect(&m_installs, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!LeanServer::findLean().isEmpty())
            startLean();
        else
            watchForLean();
    });

    // A burst of typing is one edit to Lean, and one write to the disk.
    m_sync.setSingleShot(true);
    m_sync.setInterval(80);
    connect(&m_sync, &QTimer::timeout, this, &Backend::sync);
    m_save.setSingleShot(true);
    m_save.setInterval(600);
    connect(&m_save, &QTimer::timeout, this, &Backend::save);
}

Backend::~Backend() = default;

QString Backend::defaultFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/omaproof/Scratch.lean";
}

QString Backend::lean() const {
    switch (m_server.state()) {
    case LeanServer::State::Missing: return "missing";
    case LeanServer::State::Starting: return "starting";
    case LeanServer::State::Ready: return "ready";
    case LeanServer::State::Failed: break;
    }
    return "failed";
}

QString Backend::load() {
    m_example = "-- " + tr("Put the cursor in a proof to see its goals.") + "\n-- "
                + tr("Type symbols by name: %1").arg("\\to →, \\and ∧, \\N ℕ") + "\n\n"
                "theorem swap (p q : Prop) (h : p ∧ q) : q ∧ p := by\n"
                "  constructor\n"
                "  · exact h.right\n"
                "  · exact h.left\n";
    QString text = m_example;
    switch (m_scratch.load(&text)) {
    case Scratch::Result::NotText:
        setSaveProblem("unreadable", tr("It isn't UTF-8 text."));
        text.clear();
        break;
    case Scratch::Result::Failed:
        setSaveProblem("unreadable", m_scratch.error());
        text.clear();
        break;
    default:
        break;
    }
    return text;
}

int Backend::firstPosition() const {
    const QString now = text();
    if (now != m_example)
        return int(now.size());
    const QString tactic = "constructor";
    return int(now.indexOf(tactic) + tactic.size());
}

void Backend::attach(QQuickTextDocument *document) {
    m_document = document->textDocument();
    m_saved = text();
    m_abbreviations.setDocument(m_document);
    m_highlighter = new Highlighter(m_document, m_theme);
    connect(m_document, &QTextDocument::contentsChanged, this, [this] {
        if (!m_messages.isEmpty())
            emit messagesChanged();
        m_sync.start();
        m_save.start();
    });
}

QString Backend::text() const {
    // toPlainText() would turn non-breaking spaces into plain ones.
    return m_document ? m_document->toRawText().replace(QChar::ParagraphSeparator, '\n') : QString();
}

void Backend::startLean() {
    m_server.start(LeanServer::findLean(), m_scratch.path(), text());
    watchForLean();
    sync();
}

// While Lean is missing, installing it is noticed as its folder appears.
void Backend::watchForLean() {
    if (!m_installs.directories().isEmpty())
        m_installs.removePaths(m_installs.directories());
    if (m_server.state() != LeanServer::State::Missing || qEnvironmentVariableIsSet("OMAPROOF_LEAN"))
        return;
    const QString home = QDir::homePath(), elan = qEnvironmentVariable("ELAN_HOME", home + "/.elan");
    for (const QString &path : {QFileInfo(elan).absolutePath(), elan, elan + "/bin", home + "/.local/share/mise/shims"})
        if (QFileInfo(path).isDir())
            m_installs.addPath(path);
}

void Backend::setCursor(int position) {
    m_cursor = position;
    m_sync.start();
}

void Backend::sync() {
    m_sync.stop();
    if (!m_document)
        return;
    m_server.setText(text());
    const QTextBlock block = m_document->findBlock(m_cursor);
    m_server.requestGoals(std::max(0, block.blockNumber()), std::max(0, m_cursor - block.position()));
}

void Backend::setSaveProblem(const QString &problem, const QString &detail) {
    if (problem == m_saveProblem && detail == m_saveDetail)
        return;
    m_saveProblem = problem;
    m_saveDetail = detail;
    emit saveProblemChanged();
}

bool Backend::save() {
    m_save.stop();
    const QString now = text();
    if (now == m_saved && m_saveProblem.isEmpty())
        return true;
    // Someone has to decide about the other version first.
    if (m_saveProblem == "changed" || m_saveProblem == "unreadable")
        return now == m_saved;
    switch (m_scratch.save(now)) {
    case Scratch::Result::Ok:
        m_saved = now;
        setSaveProblem({});
        return true;
    case Scratch::Result::Changed:
        setSaveProblem("changed");
        return false;
    default:
        setSaveProblem("failed", m_scratch.error());
        return false;
    }
}

void Backend::keepMine() {
    const QString now = text();
    if (m_scratch.save(now, true) == Scratch::Result::Ok) {
        m_saved = now;
        setSaveProblem({});
    } else {
        setSaveProblem("failed", m_scratch.error());
    }
}

QString Backend::takeTheirs() {
    QString theirs;
    const Scratch::Result result = m_scratch.load(&theirs);
    if (result != Scratch::Result::Ok) {
        setSaveProblem("unreadable", result == Scratch::Result::NotText ? tr("It isn't UTF-8 text.") : m_scratch.error());
        return text();
    }
    m_saved = theirs.replace("\r\n", "\n");
    setSaveProblem({});
    return m_saved;
}

int Backend::count(int severity) const {
    return int(std::count_if(m_messages.begin(), m_messages.end(),
                             [&](const Message &message) { return message.severity == severity; }));
}

int Backend::positionAt(int line, int column) const {
    const QTextBlock block = m_document->findBlockByNumber(line);
    return block.isValid() ? block.position() + std::min(column, block.length() - 1) : m_document->characterCount() - 1;
}

void Backend::setDiagnostics(const QList<LeanServer::Diagnostic> &diagnostics) {
    if (!m_document || (diagnostics.isEmpty() && m_messages.isEmpty()))
        return;
    m_messages.clear();
    for (const auto &diagnostic : diagnostics) {
        // Cursors, so a message stays with its text while Lean checks an edit.
        Message message{QTextCursor(m_document), QTextCursor(m_document), diagnostic.severity, diagnostic.text};
        message.start.setPosition(positionAt(diagnostic.startLine, diagnostic.startColumn));
        message.end.setPosition(positionAt(diagnostic.endLine, diagnostic.endColumn));
        m_messages << message;
    }
    std::stable_sort(m_messages.begin(), m_messages.end(),
                     [](const Message &a, const Message &b) { return a.start.position() < b.start.position(); });
    emit messagesChanged();
}

QVariantList Backend::messages() const {
    QVariantList list;
    for (const Message &message : m_messages) {
        const QTextBlock block = message.start.block();
        // Only the first line of a long range is underlined.
        const int end = std::min(message.end.position(), block.position() + block.length() - 1);
        list << QVariantMap{{"start", message.start.position()}, {"end", end},
                            {"line", block.blockNumber() + 1}, {"column", message.start.positionInBlock() + 1},
                            {"severity", message.severity}, {"text", message.text}};
    }
    return list;
}

int Backend::messageFrom(int position, int direction) const {
    if (m_messages.isEmpty())
        return -1;
    if (direction > 0) {
        for (const Message &message : m_messages)
            if (message.start.position() > position)
                return message.start.position();
        return m_messages.first().start.position();
    }
    for (auto it = m_messages.rbegin(); it != m_messages.rend(); ++it)
        if (it->start.position() < position)
            return it->start.position();
    return m_messages.last().start.position();
}

int Backend::lineOf(int position) const {
    return m_document ? std::max(0, m_document->findBlock(position).blockNumber()) + 1 : 1;
}

int Backend::positionOfLine(int line) const {
    return m_document ? positionAt(line - 1, 0) : 0;
}

int Backend::lineCount() const { return m_document ? m_document->blockCount() : 1; }

int Backend::newline(int start, int end) {
    QTextCursor cursor(m_document);
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    // Finishing an abbreviation moves the text, and the cursor with it.
    m_abbreviations.finish();
    start = cursor.selectionStart();
    const QTextBlock block = m_document->findBlock(start);
    const QString before = block.text().left(start - block.position());
    qsizetype spaces = 0;
    while (spaces < before.size() && before[spaces] == ' ')
        ++spaces;
    QString indent = before.left(spaces);
    const QString code = before.trimmed();
    // What these end continues on the next line, a step in.
    for (const QString &opener : {QString("by"), QString("where"), QString("do"), QString(":="), QString("=>")})
        if (code == opener || (code.endsWith(opener) && (!opener[0].isLetter() || code[code.size() - opener.size() - 1].isSpace()))) {
            indent += indentUnit;
            break;
        }
    // Under a focused goal's dot, line up with its first tactic.
    if (indent.size() == spaces && (code.startsWith("· ") || code.startsWith(". ")))
        indent += indentUnit;
    cursor.insertText("\n" + indent);
    return cursor.position();
}

int Backend::tab(int start, int end) {
    if (start == end && m_abbreviations.finish())
        return -1;
    QTextCursor cursor(m_document);
    if (lineOf(start) == lineOf(end)) {
        cursor.setPosition(start);
        cursor.setPosition(end, QTextCursor::KeepAnchor);
        cursor.insertText(indentUnit);
        return cursor.position();
    }
    cursor.beginEditBlock();
    for (int line = lineOf(start), last = lineOf(end); line <= last; ++line) {
        if (m_document->findBlockByNumber(line - 1).length() <= 1)
            continue;
        cursor.setPosition(positionOfLine(line));
        cursor.insertText(indentUnit);
    }
    cursor.endEditBlock();
    return -1;
}

void Backend::outdent(int start, int end) {
    QTextCursor cursor(m_document);
    cursor.beginEditBlock();
    for (int line = lineOf(start), last = lineOf(end); line <= last; ++line) {
        const QTextBlock block = m_document->findBlockByNumber(line - 1);
        int spaces = 0;
        while (spaces < indentUnit.size() && spaces < block.length() - 1 && block.text()[spaces] == ' ')
            ++spaces;
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + spaces, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    }
    cursor.endEditBlock();
}

void Backend::toggleComment(int start, int end) {
    int last = lineOf(end);
    const int first = lineOf(start);
    // A selection ending at a line's start doesn't reach into that line.
    if (last > first && positionOfLine(last) == end)
        --last;
    bool commented = true;
    int indent = INT_MAX;
    for (int line = first; line <= last; ++line) {
        const QString text = m_document->findBlockByNumber(line - 1).text();
        const QString code = text.trimmed();
        if (code.isEmpty())
            continue;
        commented = commented && code.startsWith("--");
        indent = std::min(indent, int(text.indexOf(code)));
    }
    if (indent == INT_MAX)
        return;
    QTextCursor cursor(m_document);
    cursor.beginEditBlock();
    for (int line = first; line <= last; ++line) {
        const QTextBlock block = m_document->findBlockByNumber(line - 1);
        const QString text = block.text();
        if (text.trimmed().isEmpty())
            continue;
        if (commented) {
            const int at = int(text.indexOf("--"));
            cursor.setPosition(block.position() + at);
            cursor.setPosition(block.position() + at + (text.mid(at + 2, 1) == " " ? 3 : 2), QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        } else {
            cursor.setPosition(block.position() + indent);
            cursor.insertText("-- ");
        }
    }
    cursor.endEditBlock();
}

void Backend::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); }
