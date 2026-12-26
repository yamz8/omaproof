// Stands in for `lean --server`: the same protocol over stdio, with answers a
// test can predict. A text with "sorry" gets a warning on each, one with
// "wrong" an error, "overflow" is
// one its worker crashes on, "crash" ends the process, and the goal at a position
// says which position was asked about.
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cstdio>
#include <iostream>
#include <string>

static void send(QJsonObject message) {
    message.insert("jsonrpc", "2.0");
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    // In two pieces, as a pipe may deliver it.
    const QByteArray whole = "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    fwrite(whole.constData(), 1, 9, stdout);
    fflush(stdout);
    fwrite(whole.constData() + 9, 1, whole.size() - 9, stdout);
    fflush(stdout);
}

static QJsonObject at(int line, int character) { return {{"line", line}, {"character", character}}; }

static void check(const QString &uri, int version, const QString &text) {
    if (text.contains("crash")) {
        fputs("\x1b[31mPANIC\x1b[0m at the fake\n", stderr);
        exit(1);
    }
    const QJsonObject document{{"uri", uri}, {"version", version}};
    send({{"method", "$/lean/fileProgress"}, {"params", QJsonObject{{"textDocument", document},
        {"processing", QJsonArray{QJsonObject{{"range", QJsonObject{}}, {"kind", 1}}}}}}});
    if (text.contains("overflow")) {
        send({{"method", "$/lean/fileProgress"}, {"params", QJsonObject{{"textDocument", document},
            {"processing", QJsonArray{QJsonObject{{"range", QJsonObject{}}, {"kind", 2}}}}}}});
        if (!text.contains("wrong"))
            return;
    }
    QJsonArray diagnostics;
    const QStringList lines = text.split('\n');
    for (int i = 0; i < lines.size(); ++i)
        for (const auto &[word, severity] : {std::pair{QString("sorry"), 2}, {QString("wrong"), 1}, {QString("hint?"), 3}, {QString("many?"), 3}})
            for (qsizetype from = lines[i].indexOf(word); from >= 0; from = lines[i].indexOf(word, from + 1))
                diagnostics.prepend(QJsonObject{{"severity", severity}, {"message", (severity == 3 ? "Try this:\n  [apply] " : "about ") + word},
                    {"range", QJsonObject{{"start", at(i, int(from))}, {"end", at(i, int(from + word.size()))}}}});
    // An answer about the text before this one arrives late, and is not to be shown.
    send({{"method", "textDocument/publishDiagnostics"}, {"params", QJsonObject{{"uri", uri}, {"version", version - 1},
        {"diagnostics", QJsonArray{QJsonObject{{"severity", 1}, {"message", "stale"}, {"range", QJsonObject{}}}}}}}});
    send({{"method", "textDocument/publishDiagnostics"},
          {"params", QJsonObject{{"uri", uri}, {"version", version}, {"diagnostics", diagnostics}}}});
    if (!text.contains("overflow"))
        send({{"method", "$/lean/fileProgress"}, {"params", QJsonObject{{"textDocument", document}, {"processing", QJsonArray{}}}}});
}

int main() {
    fputs("downloading 1%\rdownloading 99%\n", stderr);
    QString text;
    bool refused = false;
    while (true) {
        size_t length = 0;
        for (std::string line; std::getline(std::cin, line) && line != "\r";)
            if (line.rfind("Content-Length: ", 0) == 0)
                length = std::stoul(line.substr(16));
        if (!std::cin || !length)
            return 0;
        std::string body(length, '\0');
        std::cin.read(body.data(), std::streamsize(length));
        const QJsonObject message = QJsonDocument::fromJson(QByteArray::fromStdString(body)).object();
        const QString method = message.value("method").toString();
        const QJsonObject params = message.value("params").toObject(), document = params.value("textDocument").toObject();
        const QJsonValue id = message.value("id");
        if (method == "initialize") {
            QThread::msleep(qEnvironmentVariableIntValue("FAKE_LEAN_STARTS_IN"));
            send({{"id", id}, {"result", QJsonObject{{"capabilities", QJsonObject{}}}}});
            send({{"id", "register"}, {"method", "client/registerCapability"}, {"params", QJsonObject{}}});
        } else if (method == "textDocument/didOpen") {
            text = document.value("text").toString();
            check(document.value("uri").toString(), document.value("version").toInt(), text);
        } else if (method == "textDocument/didChange") {
            text = params.value("contentChanges").toArray().first().toObject().value("text").toString();
            check(document.value("uri").toString(), document.value("version").toInt(), text);
        } else if (method == "$/lean/plainGoal") {
            const QJsonObject position = params.value("position").toObject();
            const int line = position.value("line").toInt(), column = position.value("character").toInt();
            if (text.contains("slow"))
                continue;
            if (text.contains("busy") && !refused) {
                refused = true;
                send({{"id", id}, {"error", QJsonObject{{"code", -32801}, {"message", "content modified"}}}});
            } else if (text.contains("done")) {
                send({{"id", id}, {"result", QJsonObject{{"rendered", "no goals"}, {"goals", QJsonArray{}}}}});
            } else if (text.contains("by")) {
                const QString goal = QString("case left\n⊢ line %1 column %2").arg(line + 1).arg(column);
                send({{"id", id}, {"result", QJsonObject{{"rendered", goal}, {"goals", QJsonArray{goal}}}}});
            } else {
                send({{"id", id}, {"result", QJsonValue()}});
            }
        } else if (method == "textDocument/codeAction") {
            if (text.contains("tardy"))
                QThread::msleep(40);
            // Replaces the word and the rest of its line.
            const QJsonObject range = params.value("range").toObject();
            const int line = range.value("start").toObject().value("line").toInt(), from = range.value("start").toObject().value("character").toInt();
            const QString code = text.split('\n').value(line);
            const auto action = [&](const QString &with, int start) {
                return QJsonObject{{"title", "Try this: " + with}, {"kind", "quickfix"}, {"edit", QJsonObject{{"documentChanges", QJsonArray{
                    QJsonObject{{"textDocument", document}, {"edits", QJsonArray{QJsonObject{{"newText", with},
                        {"range", QJsonObject{{"start", at(line, start)}, {"end", at(line, int(code.size()))}}}}}}}}}}}};
            };
            QJsonArray actions{action("elsewhere", from + 1), action("exact one", from)};
            if (code.contains("many?"))
                actions << action("exact two", from);
            send({{"id", id}, {"result", actions}});
        } else if (method == "textDocument/completion") {
            if (text.contains("gradual"))
                QThread::msleep(400);
            static int refused = 0;
            if (text.contains("fickle") && refused++ % 3 < 2) {
                send({{"id", id}, {"error", QJsonObject{{"code", -32901}, {"message", "worker exited"}}}});
                continue;
            }
            // Whatever was typed, as Lean's own choice is a loose one. In a
            // theorem's line a name is being made up.
            const QString line = text.split('\n').value(params.value("position").toObject().value("line").toInt());
            QJsonArray items;
            for (const char *name : {"Deep.alpha", "beta", "alphabet", "alpha", "an_alpha", "Alp", "alpha", "x1"})
                items << QJsonObject{{"label", name}, {"data", name}};
            send({{"id", id}, {"result", QJsonObject{{"isIncomplete", line.contains("theorem")}, {"items", items}}}});
        } else if (method == "completionItem/resolve") {
            QJsonObject item = params;
            if (item.value("label") == "beta")
                item.insert("documentation", QJsonObject{{"kind", "markdown"}, {"value", "Does it.\n\nAt length."}});
            else
                item.insert("detail", "type of " + item.value("data").toString());
            send({{"id", id}, {"result", item}});
        } else if (method == "textDocument/hover") {
            const QJsonObject position = params.value("position").toObject();
            const int line = position.value("line").toInt(), column = position.value("character").toInt();
            const QString code = text.split('\n').value(line);
            if (text.contains("pensive"))
                QThread::msleep(400);
            int from = column;
            while (from > 0 && code[from - 1].isLetter())
                --from;
            if (column >= code.size() || !code[column].isLetter())
                send({{"id", id}, {"result", QJsonValue()}});
            else
                send({{"id", id}, {"result", QJsonObject{{"range", QJsonObject{{"start", at(line, from)}, {"end", at(line, column + 1)}}},
                    {"contents", QJsonObject{{"kind", "markdown"}, {"value", "```lean\n" + code.mid(from).section(' ', 0, 0)
                        + " : Type\n```\n***\nSome `code` & <b>words</b>.\n***\n*import Fake*"}}}}}});
        } else if (method == "$/lean/plainTermGoal") {
            if (text.contains("term"))
                send({{"id", id}, {"result", QJsonObject{{"goal", "⊢ Nat"}, {"range", QJsonObject{}}}}});
            else
                send({{"id", id}, {"result", QJsonValue()}});
        } else if (method == "shutdown") {
            send({{"id", id}, {"result", QJsonValue()}});
        } else if (method == "exit") {
            return 0;
        }
    }
}
