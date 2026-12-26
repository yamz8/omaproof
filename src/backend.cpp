#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSaveFile>
#include <QQuickItem>
#include <QStandardPaths>
#include <QTextBlock>
#include <QTextOption>

#include <algorithm>
#include <cerrno>

#include "highlighter.h"
#include "prose.h"

namespace {
const QString indentUnit = "  ";
}

Backend::Backend(Theme *theme, const QString &file, QObject *parent)
    : QObject(parent), m_theme(theme), m_scratch(file), m_asidePath(file + ".unsaved") {
    connect(&m_server, &LeanServer::stateChanged, this, [this] {
        if (m_server.state() != LeanServer::State::Ready) {
            setDiagnostics({});
            m_goals = {};
            emit goalsChanged();
            setWaiting(true);
        }
        watchForLean();
        emit leanChanged();
    });
    connect(&m_server, &LeanServer::progressChanged, this, &Backend::progressChanged);
    connect(&m_server, &LeanServer::diagnosticsChanged, this, &Backend::setDiagnostics);
    connect(&m_server, &LeanServer::suggested, this, [this](int line, int column, const QList<LeanServer::Suggestion> &offers) {
        // Lean hears of an edit a moment later, and is asked again then.
        if (m_document && m_server.text() == text())
            m_messages.suggest(m_document, line, column, offers);
    });
    connect(&m_server, &LeanServer::goalsChanged, this, [this](const LeanServer::Goals &goals) {
        m_late.stop();
        setWaiting(false);
        if (goals == m_goals)
            return;
        m_goals = goals;
        emit goalsChanged();
    });
    connect(&m_server, &LeanServer::informed, this, [this](const QString &markdown, int line, int column) {
        // An edit since then may have moved it.
        if (!m_document || m_server.text() != text())
            return;
        const auto [code, prose] = splitInfo(markdown);
        emit informed(code, prose, positionAt(line, column));
    });
    connect(&m_abbreviations, &Abbreviations::cursorMoved, this, &Backend::cursorMoved);
    // An install is many changes; look once they pause.
    m_installed.setSingleShot(true);
    m_installed.setInterval(200);
    connect(&m_installs, &QFileSystemWatcher::directoryChanged, &m_installed, qOverload<>(&QTimer::start));
    connect(&m_installs, &QFileSystemWatcher::fileChanged, &m_installed, qOverload<>(&QTimer::start));
    connect(&m_installed, &QTimer::timeout, this, [this] {
        const bool missing = m_server.state() == LeanServer::State::Missing;
        const bool failed = m_server.state() == LeanServer::State::Failed && toolchains() != m_toolchains;
        if ((missing || failed) && !LeanServer::findLean().isEmpty())
            startLean();
        else
            watchForLean();
    });

    // An answer usually comes too soon for the last one to need dimming.
    m_late.setSingleShot(true);
    m_late.setInterval(700);
    connect(&m_late, &QTimer::timeout, this, [this] { setWaiting(true); });
    m_written.setSingleShot(true);
    m_written.setInterval(200);
    connect(&m_file, &QFileSystemWatcher::fileChanged, &m_written, qOverload<>(&QTimer::start));
    connect(&m_file, &QFileSystemWatcher::directoryChanged, &m_written, qOverload<>(&QTimer::start));
    connect(&m_written, &QTimer::timeout, this, &Backend::lookAtFile);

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
                + tr("Type symbols by name: %1").arg("\\to →, \\and ∧, \\forall ∀") + "\n\n"
                "theorem swap (p q : Prop) (h : p ∧ q) : q ∧ p := by\n"
                "  constructor\n"
                "  · exact h.right\n"
                "  · exact h.left\n";
    QString text = m_example;
    switch (m_scratch.load(&text)) {
    case Scratch::Result::NotText:
        setSaveProblem("nottext");
        text.clear();
        break;
    case Scratch::Result::Failed:
        setSaveProblem("unreadable", m_scratch.error());
        text.clear();
        break;
    default:
        break;
    }

    QString mine;
    Scratch aside(m_asidePath);
    if (aside.load(&mine) != Scratch::Result::Ok || !aside.exists())
        return text;
    m_aside = true;
    const QString theirs = m_scratch.exists() ? text.replace("\r\n", "\n") : QString();
    if (m_scratch.exists() && mine == theirs) {
        discard();
        return text;
    }
    m_restored = true;
    m_saved = theirs;
    if (m_scratch.exists())
        setSaveProblem("changed", "restored");
    return mine;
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
    leftToRight(document);
    m_abbreviations.setDocument(m_document);
    m_names.setDocument(m_document);
    m_highlighter = new Highlighter(m_document, m_theme);
    connect(m_document, &QTextDocument::contentsChanged, this, [this] {
        m_messages.moved();
        m_typed = !m_document->isRedoAvailable();
        m_sync.start();
        // Not put off by further typing, or typing without a pause would
        // never be saved.
        if (!m_save.isActive())
            m_save.start();
    });
}

void Backend::opened() {
    m_save.stop();
    watchFile();
    if (m_restored)
        save();
    else
        m_saved = text();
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

// What elan has installed and which one it uses.
QByteArray Backend::toolchains() const {
    const QString elan = qEnvironmentVariable("ELAN_HOME", QDir::homePath() + "/.elan");
    QFile settings(elan + "/settings.toml");
    QByteArray state = settings.open(QIODevice::ReadOnly) ? settings.readAll() : QByteArray();
    return state + QDir(elan + "/toolchains").entryList(QDir::Dirs | QDir::NoDotAndDotDot).join('\n').toUtf8();
}

// While Lean is missing, installing it is noticed as its folder appears. elan's
// own `lean` comes first and fails until a toolchain follows, so a Lean that
// stopped is tried again when elan's toolchains change.
void Backend::watchForLean() {
    if (const QStringList watched = m_installs.directories() + m_installs.files(); !watched.isEmpty())
        m_installs.removePaths(watched);
    const auto state = m_server.state();
    if ((state != LeanServer::State::Missing && state != LeanServer::State::Failed)
        || qEnvironmentVariableIsSet("OMAPROOF_LEAN"))
        return;
    m_toolchains = toolchains();
    const QString home = QDir::homePath(), elan = qEnvironmentVariable("ELAN_HOME", home + "/.elan");
    for (const QString &path : {QFileInfo(elan).absolutePath(), elan, elan + "/bin", elan + "/toolchains",
                                elan + "/settings.toml", home + "/.local/share/mise/shims"})
        if (QFileInfo::exists(path))
            m_installs.addPath(path);
}

void Backend::setCursor(int position) {
    m_cursor = position;
    m_abbreviations.setCursor(position);
    m_names.setCursor(position);
    // Typing is undone a word at a time: the document adds to its last step
    // only while it counts as modified.
    if (m_document && m_typed && position > 1 && m_document->characterAt(position - 1).isSpace()
        && !m_document->characterAt(position - 2).isSpace())
        m_document->setModified(false);
    m_typed = false;
    m_sync.start();
}

void Backend::sync() {
    m_sync.stop();
    if (!m_document)
        return;
    m_server.setText(text());
    const QTextBlock block = m_document->findBlock(m_cursor);
    if (!m_late.isActive())
        m_late.start();
    m_server.requestGoals(std::max(0, block.blockNumber()), std::max(0, m_cursor - block.position()));
    m_names.synced();
}

// The usual reasons in the user's language; the system's own words otherwise.
QString Backend::reason(const QString &system) {
    auto says = [&](int error) { return system.contains(qt_error_string(error)); };
    if (says(EACCES) || says(EPERM))
        return tr("Permission was denied.");
    if (says(ENOSPC) || says(EDQUOT))
        return tr("The disk is full.");
    if (says(EROFS))
        return tr("The disk is read-only.");
    if (says(ENOENT))
        return tr("It can't be found.");
    if (says(EISDIR))
        return tr("There is a folder in its place.");
    return system;
}

void Backend::putAside(const QString &text) {
    QSaveFile file(m_asidePath);
    file.setDirectWriteFallback(false);
    if (file.open(QIODevice::WriteOnly) && file.write(text.toUtf8()) >= 0 && file.commit())
        m_aside = true;
}

void Backend::discard() {
    if (m_aside && QFile::remove(m_asidePath))
        m_aside = false;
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
    // A file deleted meanwhile is written again.
    if (now == m_saved && m_saveProblem.isEmpty() && (!m_scratch.exists() || QFile::exists(m_scratch.path())))
        return true;
    // Someone has to decide about the other version first.
    if (m_saveProblem == "unreadable" || m_saveProblem == "nottext") {
        if (now == m_saved) {
            discard();
            return true;
        }
        putAside(now);
        return false;
    }
    if (m_saveProblem == "changed") {
        // Unless there is no other version any more: it is the same as this
        // one, or gone, and then this one is saved below.
        Scratch disk(m_scratch.path());
        QString theirs;
        const bool loaded = disk.load(&theirs) == Scratch::Result::Ok;
        if (!loaded || (disk.exists() && theirs.replace("\r\n", "\n") != now)) {
            putAside(now);
            return false;
        }
        m_scratch = disk;
        if (disk.exists()) {
            m_saved = now;
            discard();
            setSaveProblem({});
            return true;
        }
    }
    switch (m_scratch.save(now)) {
    case Scratch::Result::Ok:
        m_saved = now;
        discard();
        setSaveProblem({});
        watchFile();
        return true;
    case Scratch::Result::Changed:
        setSaveProblem("changed");
        break;
    default:
        setSaveProblem("failed", m_scratch.error());
        break;
    }
    putAside(now);
    return false;
}

void Backend::keepMine() {
    // Only the version the user was asked about may be overwritten.
    if (m_saveProblem != "changed") {
        save();
        return;
    }
    const QString now = text();
    if (m_scratch.save(now, true) == Scratch::Result::Ok) {
        m_saved = now;
        discard();
        setSaveProblem({});
    } else {
        setSaveProblem("failed", m_scratch.error());
    }
}

QString Backend::takeTheirs() {
    QString theirs;
    const Scratch::Result result = m_scratch.load(&theirs);
    if (result != Scratch::Result::Ok) {
        // The question stands, so keeping this text is still an answer.
        setSaveProblem("changed", result == Scratch::Result::NotText ? QString("nottext") : m_scratch.error());
        return text();
    }
    if (!m_scratch.exists()) {
        // Deleted since: there is nothing to load, and nothing in the way.
        setSaveProblem({});
        m_saved.clear();
        save();
        return text();
    }
    m_saved = theirs.replace("\r\n", "\n");
    discard();
    setSaveProblem({});
    return m_saved;
}

QString Backend::readAgain() {
    QString theirs;
    const Scratch::Result result = m_scratch.load(&theirs);
    const QString now = text();
    if (result != Scratch::Result::Ok) {
        if (result == Scratch::Result::NotText)
            setSaveProblem("nottext");
        else
            setSaveProblem("unreadable", m_scratch.error());
        return now;
    }
    m_saved = theirs.replace("\r\n", "\n");
    // What was typed meanwhile is the user's to weigh against the file.
    if (m_scratch.exists() && !now.isEmpty() && now != m_saved) {
        setSaveProblem("changed");
        return now;
    }
    setSaveProblem({});
    if (m_scratch.exists()) {
        discard();
        return m_saved;
    }
    save();
    return now;
}

void Backend::setWaiting(bool waiting) {
    if (waiting == m_waiting)
        return;
    m_waiting = waiting;
    emit waitingChanged();
}

// Programs replace a file as often as they write into it, so its folder is
// watched along with it.
void Backend::watchFile() {
    for (const QString &path : {m_scratch.path(), QFileInfo(m_scratch.path()).absolutePath()})
        if (QFileInfo::exists(path) && !m_file.files().contains(path) && !m_file.directories().contains(path))
            m_file.addPath(path);
}

// With something unsaved here, the next save finds the other version and asks.
void Backend::lookAtFile() {
    watchFile();
    QString theirs;
    Scratch now(m_scratch.path());
    if (!m_document || !m_saveProblem.isEmpty() || text() != m_saved
        || now.load(&theirs) != Scratch::Result::Ok || !now.exists() || theirs.replace("\r\n", "\n") == m_saved)
        return;
    m_scratch = now;
    m_saved = theirs;
    emit fileChanged(theirs);
}

void Backend::replace(const QString &text) {
    if (!m_document || text == this->text())
        return;
    // TextEdit draws only what is on screen of a long text it was given whole,
    // but of one edited in, every line, unless told.
    if (auto *item = qobject_cast<QQuickItem *>(m_document->parent()))
        item->setFlag(QQuickItem::ItemObservesViewport, true);
    QTextCursor cursor(m_document);
    cursor.select(QTextCursor::Document);
    cursor.insertText(text);
}

int Backend::positionAt(int line, int column) const {
    const QTextBlock block = m_document->findBlockByNumber(line);
    return block.isValid() ? block.position() + std::min(column, block.length() - 1) : m_document->characterCount() - 1;
}

void Backend::setDiagnostics(const QList<LeanServer::Diagnostic> &diagnostics) {
    if (!m_document || (diagnostics.isEmpty() && !m_messages.rowCount()))
        return;
    m_messages.set(m_document, diagnostics);
    emit messagesChanged();
}

QVariantList Backend::marks(int firstLine, int lastLine) const {
    return m_document ? m_messages.between(positionOfLine(firstLine), positionOfLine(lastLine + 1)) : QVariantList();
}

QVariantMap Backend::find(const QString &sought, int from, int direction) const {
    const QString all = text();
    const auto capitals = sought == sought.toLower() ? Qt::CaseInsensitive : Qt::CaseSensitive;
    QList<qsizetype> found;
    if (!sought.isEmpty())
        for (qsizetype at = all.indexOf(sought, 0, capitals); at >= 0; at = all.indexOf(sought, at + sought.size(), capitals))
            found << at;
    if (found.isEmpty())
        return {{"count", 0}};
    qsizetype index = 0;
    if (direction < 0) {
        index = std::lower_bound(found.begin(), found.end(), from) - found.begin() - 1;
        index = index < 0 ? found.size() - 1 : index;
    } else {
        index = std::lower_bound(found.begin(), found.end(), from + direction) - found.begin();
        index = index == found.size() ? 0 : index;
    }
    return {{"count", found.size()}, {"index", index + 1}, {"start", found[index]}, {"end", found[index] + sought.size()}};
}

void Backend::askNames() {
    m_names.ask();
    sync();
}

void Backend::askInfo(int position) {
    if (!m_document)
        return;
    m_server.setText(text());
    // Just after a word is still about it.
    const auto within = [this](int at) { return !m_document->characterAt(at).isSpace() && m_document->characterAt(at) != QChar::ParagraphSeparator; };
    const QTextBlock block = m_document->findBlock(position);
    if (position > block.position() && (!m_document->characterAt(position).isLetterOrNumber()) && within(position - 1)
        && (!within(position) || m_document->characterAt(position - 1).isLetterOrNumber()))
        --position;
    m_server.requestInfo(block.blockNumber(), position - block.position());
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
    // Return on a line of nothing but indentation is done with it.
    if (!cursor.hasSelection() && !before.isEmpty() && block.text().trimmed().isEmpty()) {
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
        cursor.insertText("\n");
        return cursor.position();
    }
    qsizetype spaces = 0;
    while (spaces < before.size() && before[spaces] == ' ')
        ++spaces;
    QString indent = before.left(spaces);
    const QString code = before.trimmed();
    // Under a focused goal's dot, line up with its first tactic.
    if (code.startsWith("· ") || code.startsWith(". "))
        indent += indentUnit;
    // What these end continues on the next line, a step in.
    for (const QString &opener : {QString("by"), QString("where"), QString("do"), QString(":="), QString("=>")})
        if (code == opener || (code.endsWith(opener) && (!opener[0].isLetter() || code[code.size() - opener.size() - 1].isSpace()))) {
            indent += indentUnit;
            break;
        }
    cursor.insertText("\n" + indent);
    return cursor.position();
}

bool Backend::backspace(int start, int end) {
    const QTextBlock block = m_document->findBlock(start);
    const int column = start - block.position();
    if (start != end || column < 2 || !block.text().left(column).trimmed().isEmpty())
        return false;
    QTextCursor cursor(m_document);
    cursor.setPosition(start);
    cursor.setPosition(start - (column % 2 ? 1 : 2), QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    return true;
}

// A selection ending at a line's start doesn't reach into that line.
int Backend::lastLineOf(int start, int end) const {
    const int last = lineOf(end);
    return last > lineOf(start) && positionOfLine(last) == end ? last - 1 : last;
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
    for (int line = lineOf(start), last = lastLineOf(start, end); line <= last; ++line) {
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
    for (int line = lineOf(start), last = lastLineOf(start, end); line <= last; ++line) {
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
    const int first = lineOf(start), last = lastLineOf(start, end);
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

void Backend::leftToRight(QQuickTextDocument *document) {
    QTextOption option = document->textDocument()->defaultTextOption();
    // Setting it lays the whole text out again.
    if (option.textDirection() == Qt::LeftToRight && option.alignment() & Qt::AlignLeft)
        return;
    option.setTextDirection(Qt::LeftToRight);
    option.setAlignment(Qt::AlignLeft);
    document->textDocument()->setDefaultTextOption(option);
}

void Backend::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); }
