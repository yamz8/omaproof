#include "leanserver.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <utility>

LeanServer::LeanServer(QObject *parent) : QObject(parent) {}

LeanServer::~LeanServer() { stop(true); }

QString LeanServer::findLean() {
    if (qEnvironmentVariableIsSet("OMAPROOF_LEAN")) {
        const QFileInfo chosen(qEnvironmentVariable("OMAPROOF_LEAN"));
        return chosen.isFile() && chosen.isExecutable() ? chosen.absoluteFilePath() : QString();
    }
    if (const QString lean = QStandardPaths::findExecutable("lean"); !lean.isEmpty())
        return lean;
    const QString home = QDir::homePath();
    return QStandardPaths::findExecutable("lean", {qEnvironmentVariable("ELAN_HOME", home + "/.elan") + "/bin",
                                                   home + "/.local/share/mise/shims"});
}

void LeanServer::start(const QString &lean, const QString &file, const QString &text) {
    stop();
    m_uri = QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded);
    m_text = text;
    m_version = 0;
    setProgress(false, false);
    if (lean.isEmpty()) {
        setState(State::Missing);
        return;
    }

    // A folder made into a Lake project (to use Mathlib, say) is served by
    // lake, which knows where the project's dependencies are.
    const QDir folder = QFileInfo(file).absoluteDir();
    const bool project = folder.exists("lakefile.toml") || folder.exists("lakefile.lean");
    // On the first run nothing is saved yet, so there may be no folder to run in.
    QDir().mkpath(folder.path());
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(folder.path());
    connect(m_process, &QProcess::readyReadStandardOutput, this, &LeanServer::read);
    connect(m_process, &QProcess::readyReadStandardError, this, &LeanServer::readErrors);
    m_launched = true;
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        m_launched = false;
        setState(State::Failed, m_process->errorString());
    });
    connect(m_process, &QProcess::finished, this, [this] {
        readErrors();
        setProgress(false, false);
        setState(State::Failed, QString::fromUtf8(m_errors).trimmed());
    });
    setState(State::Starting);
    if (project)
        m_process->start(QFileInfo(lean).absolutePath() + "/lake", {"serve"});
    else
        m_process->start(lean, {"--server"});

    m_initializeId = request("initialize", {
        {"processId", QCoreApplication::applicationPid()},
        {"clientInfo", QJsonObject{{"name", "omaproof"}}},
        {"rootUri", QUrl::fromLocalFile(folder.path()).toString(QUrl::FullyEncoded)},
        {"capabilities", QJsonObject{{"textDocument", QJsonObject{{"publishDiagnostics", QJsonObject{{"versionSupport", true}}}}}}},
    });
}

void LeanServer::stop(bool wait) {
    if (!m_process)
        return;
    QProcess *process = m_process;
    process->disconnect(this);
    if (process->state() == QProcess::NotRunning) {
        process->deleteLater();
    } else {
        // Lean's workers go when their server's input closes; killing it
        // outright is only for one that doesn't listen.
        if (m_state == State::Ready) {
            request("shutdown", {});
            notify("exit", {});
        }
        process->closeWriteChannel();
        if (wait) {
            if (!process->waitForFinished(500)) {
                process->kill();
                process->waitForFinished(500);
            }
            delete process;
        } else {
            connect(process, &QProcess::finished, process, &QObject::deleteLater);
            connect(process, &QProcess::errorOccurred, process, &QObject::deleteLater);
            QTimer::singleShot(1000, process, &QProcess::kill);
        }
    }
    m_process = nullptr;
    m_buffer.clear();
    m_errors.clear();
    m_initializeId = m_goalId = m_termId = m_namesId = m_detailId = m_infoId = -1;
    m_suggestionIds.clear();
    forgetNames();
}

void LeanServer::setState(State state, const QString &detail) {
    if (state == m_state && detail == m_detail)
        return;
    m_state = state;
    m_detail = detail;
    emit stateChanged();
}

void LeanServer::setProgress(bool busy, bool crashed) {
    if (busy == m_busy && crashed == m_crashed)
        return;
    m_busy = busy;
    m_crashed = crashed;
    emit progressChanged();
}

void LeanServer::newVersion() {
    ++m_version;
    m_suggestionIds.clear();
    m_asked.clear();
    m_fatal = m_explained = false;
}

void LeanServer::setText(const QString &text) {
    if (text == m_text)
        return;
    m_text = text;
    if (m_state != State::Ready)
        return;
    // Lean compares the new text with the old itself and keeps what it can,
    // so the whole text is as good as the edits.
    newVersion();
    notify("textDocument/didChange", {
        {"textDocument", QJsonObject{{"uri", m_uri}, {"version", m_version}}},
        {"contentChanges", QJsonArray{QJsonObject{{"text", m_text}}}},
    });
    setProgress(true, false);
}

void LeanServer::openDocument() {
    newVersion();
    notify("textDocument/didOpen", {{"textDocument", QJsonObject{
        {"uri", m_uri}, {"languageId", "lean4"}, {"version", m_version}, {"text", m_text}}}});
    setProgress(true, false);
}

void LeanServer::requestGoals(int line, int column) {
    m_line = line;
    m_column = column;
    m_wantsGoals = true;
    if (m_state == State::Ready)
        askGoals();
}

// The message says it in words; the exact edit, which may replace more than the
// message marks, is what Lean's code actions carry.
void LeanServer::askSuggestions(const QList<Diagnostic> &diagnostics) {
    for (const Diagnostic &d : diagnostics) {
        const QString key = QString("%1:%2:%3").arg(d.startLine).arg(d.startColumn).arg(d.text);
        if (!d.text.contains("Try this") || m_asked.contains(key))
            continue;
        m_asked << key;
        const int id = request("textDocument/codeAction", {
            {"textDocument", QJsonObject{{"uri", m_uri}}},
            {"range", QJsonObject{{"start", QJsonObject{{"line", d.startLine}, {"character", d.startColumn}}},
                                  {"end", QJsonObject{{"line", d.endLine}, {"character", d.endColumn}}}}},
            {"context", QJsonObject{{"diagnostics", QJsonArray{}}}},
        });
        m_suggestionIds.insert(id, {d.startLine, d.startColumn});
    }
}

void LeanServer::readSuggestions(int line, int column, const QJsonArray &actions) {
    QList<Suggestion> suggestions;
    for (const QJsonValue &action : actions) {
        if (!action.toObject().value("title").toString().startsWith("Try this"))
            continue;
        const QJsonArray changes = action.toObject().value("edit").toObject().value("documentChanges").toArray();
        const QJsonArray edits = changes.first().toObject().value("edits").toArray();
        if (changes.size() != 1 || edits.size() != 1
            || changes.first().toObject().value("textDocument").toObject().value("uri").toString() != m_uri)
            continue;
        const QJsonObject edit = edits.first().toObject(), range = edit.value("range").toObject();
        const QJsonObject start = range.value("start").toObject(), end = range.value("end").toObject();
        const Suggestion suggestion{start.value("line").toInt(), start.value("character").toInt(),
                                    end.value("line").toInt(), end.value("character").toInt(),
                                    edit.value("newText").toString()};
        // A message nearby has its own.
        if (suggestion.startLine == line && suggestion.startColumn == column)
            suggestions << suggestion;
    }
    if (!suggestions.isEmpty())
        emit suggested(line, column, suggestions);
}

void LeanServer::cancelGoals() {
    cancel(&m_goalId);
    cancel(&m_termId);
}

void LeanServer::cancel(int *id) {
    if (*id >= 0)
        notify("$/cancelRequest", {{"id", *id}});
    *id = -1;
}

QJsonObject LeanServer::at(int line, int column) const {
    return {{"textDocument", QJsonObject{{"uri", m_uri}}},
            {"position", QJsonObject{{"line", line}, {"character", column}}}};
}

void LeanServer::requestNames(int line, int column) {
    // Lean is still starting: ask once it has.
    if (m_state != State::Ready) {
        m_nextNames = {line, column};
        return;
    }
    m_namesWanted = m_namesId < 0;
    if (m_namesWanted) {
        m_nextNames = {-1, -1};
        m_askedNames = {line, column};
        m_namesId = request("textDocument/completion", at(line, column));
    } else {
        m_nextNames = {line, column};
    }
}

void LeanServer::forgetNames() {
    m_namesWanted = false;
    m_nextNames = {-1, -1};
}

void LeanServer::requestNameDetail(const Name &name) {
    cancel(&m_detailId);
    if (m_state == State::Ready)
        m_detailId = request("completionItem/resolve", name.item);
}

void LeanServer::requestInfo(int line, int column) {
    cancel(&m_infoId);
    if (m_state == State::Ready)
        m_infoId = request("textDocument/hover", at(line, column));
}

void LeanServer::askGoals() {
    cancelGoals();
    m_pending = {};
    const QJsonObject position = at(m_line, m_column);
    // Lean answers once it has checked the text as far as the position.
    m_goalId = request("$/lean/plainGoal", position);
    m_termId = request("$/lean/plainTermGoal", position);
}

int LeanServer::request(const QString &method, const QJsonObject &params) {
    const int id = ++m_nextId;
    send({{"id", id}, {"method", method}, {"params", params}});
    return id;
}

void LeanServer::notify(const QString &method, const QJsonObject &params) {
    send({{"method", method}, {"params", params}});
}

void LeanServer::send(QJsonObject message) {
    if (!m_process || m_process->state() == QProcess::NotRunning)
        return;
    message.insert("jsonrpc", "2.0");
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    m_process->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
}

void LeanServer::readErrors() {
    if (!m_process)
        return;
    static const QRegularExpression escapes("\x1b\\[[0-9;?]*[A-Za-z]");
    // elan redraws its download progress with carriage returns.
    m_errors = (m_errors + m_process->readAllStandardError().replace('\r', '\n')).right(4000);
    m_errors = QString::fromUtf8(m_errors).remove(escapes).toUtf8();
    if (m_state == State::Starting)
        setState(State::Starting, QString::fromUtf8(m_errors).trimmed().section('\n', -1).trimmed());
}

void LeanServer::read() {
    m_buffer += m_process->readAllStandardOutput();
    while (true) {
        const qsizetype end = m_buffer.indexOf("\r\n\r\n");
        if (end < 0)
            return;
        qsizetype length = -1;
        for (const QByteArray &header : m_buffer.left(end).split('\n'))
            if (header.trimmed().toLower().startsWith("content-length:"))
                length = header.mid(header.indexOf(':') + 1).trimmed().toLongLong();
        if (length < 0) {
            // Not a message: drop it and carry on at the next header.
            m_buffer.remove(0, end + 4);
            continue;
        }
        if (m_buffer.size() < end + 4 + length)
            return;
        const QByteArray body = m_buffer.mid(end + 4, length);
        m_buffer.remove(0, end + 4 + length);
        handle(QJsonDocument::fromJson(body).object());
    }
}

void LeanServer::handle(const QJsonObject &message) {
    const QString method = message.value("method").toString();
    if (method.isEmpty()) {
        const int id = message.value("id").toInt(-1);
        const QJsonObject result = message.value("result").toObject();
        const QJsonObject error = message.value("error").toObject();
        if (id < 0)
            return;
        // The text changed, or Lean started over (an edited import), while it
        // was working the answer out: ask again.
        static const QList<int> again{-32801, -32901, -32902};
        if (id == m_initializeId) {
            m_initializeId = -1;
            if (!error.isEmpty()) {
                setState(State::Failed, error.value("message").toString());
                return;
            }
            notify("initialized", {});
            setState(State::Ready);
            openDocument();
            if (m_wantsGoals)
                askGoals();
            if (m_nextNames.first >= 0)
                requestNames(m_nextNames.first, m_nextNames.second);
        } else if (m_suggestionIds.contains(id)) {
            const auto [line, column] = m_suggestionIds.take(id);
            readSuggestions(line, column, message.value("result").toArray());
        } else if (id == m_namesId) {
            m_namesId = -1;
            if (again.contains(error.value("code").toInt())) {
                if (m_namesWanted)
                    m_nextNames = m_askedNames;
                QTimer::singleShot(150, m_process, [this] {
                    if (m_namesId < 0 && m_nextNames.first >= 0)
                        requestNames(m_nextNames.first, m_nextNames.second);
                });
                return;
            }
            if (m_nextNames.first >= 0) {
                const auto [line, column] = std::exchange(m_nextNames, {-1, -1});
                requestNames(line, column);
                return;
            }
            if (!m_namesWanted)
                return;
            QList<Name> names;
            for (const QJsonValue &value : result.value("items").toArray())
                names << Name{value.toObject().value("label").toString(), value.toObject()};
            emit named(names, !error.isEmpty() || result.value("isIncomplete").toBool());
        } else if (id == m_detailId) {
            m_detailId = -1;
            QString detail = result.value("detail").toString();
            // A tactic has no type; the first of what is written about it does.
            if (detail.isEmpty())
                detail = result.value("documentation").toObject().value("value").toString().trimmed().section("\n\n", 0, 0).simplified();
            emit nameDetailed(result.value("label").toString(), detail);
        } else if (id == m_infoId) {
            m_infoId = -1;
            const QJsonObject start = result.value("range").toObject().value("start").toObject();
            emit informed(result.value("contents").toObject().value("value").toString(),
                          start.value("line").toInt(), start.value("character").toInt());
        } else if (id == m_goalId || id == m_termId) {
            (id == m_goalId ? m_goalId : m_termId) = -1;
            if (again.contains(error.value("code").toInt())) {
                cancelGoals();
                QTimer::singleShot(150, m_process, [this] {
                    if (m_goalId < 0 && m_termId < 0)
                        askGoals();
                });
                return;
            }
            if (result.contains("goals")) {
                m_pending.inProof = true;
                for (const QJsonValue &goal : result.value("goals").toArray())
                    m_pending.goals << goal.toString();
            }
            if (result.contains("goal"))
                m_pending.expected = result.value("goal").toString();
            // Shown together, so the pane doesn't jump between the two.
            if (m_goalId < 0 && m_termId < 0)
                emit goalsChanged(m_pending);
        }
        return;
    }

    const QJsonObject params = message.value("params").toObject();
    if (message.contains("id")) {
        // Lean asks to register file watchers and to refresh what this app
        // doesn't show; an empty answer is enough for both.
        send({{"id", message.value("id")}, {"result", QJsonValue()}});
    } else if (method == "textDocument/publishDiagnostics") {
        if (params.value("uri").toString() != m_uri || params.value("version").toInt(m_version) != m_version)
            return;
        QList<Diagnostic> diagnostics;
        for (const QJsonValue &value : params.value("diagnostics").toArray()) {
            const QJsonObject item = value.toObject(), range = item.value("range").toObject();
            const QJsonObject start = range.value("start").toObject(), end = range.value("end").toObject();
            diagnostics << Diagnostic{start.value("line").toInt(), start.value("character").toInt(),
                                      end.value("line").toInt(),   end.value("character").toInt(),
                                      item.value("severity").toInt(1), item.value("message").toString().trimmed()};
            m_explained = m_explained || diagnostics.last().severity == 1;
        }
        emit diagnosticsChanged(diagnostics);
        askSuggestions(diagnostics);
        if (m_crashed && m_explained)
            setProgress(false, false);
    } else if (method == "$/lean/fileProgress") {
        const QJsonObject document = params.value("textDocument").toObject();
        if (document.value("uri").toString() != m_uri || document.value("version").toInt(m_version) != m_version)
            return;
        const QJsonArray processing = params.value("processing").toArray();
        m_fatal = std::any_of(processing.begin(), processing.end(), [](const QJsonValue &value) {
            return value.toObject().value("kind").toInt(1) == 2;
        });
        setProgress(!processing.isEmpty() && !m_fatal, m_fatal && !m_explained);
    }
}
