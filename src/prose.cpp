#include "prose.h"

#include <QRegularExpression>
#include <QStringList>

QPair<QString, QString> splitInfo(const QString &markdown) {
    QStringList parts = markdown.split("\n***\n");
    QString code;
    static const QRegularExpression block("^```lean\\n(.*)\\n```$", QRegularExpression::DotMatchesEverythingOption);
    if (const auto match = block.match(parts.first().trimmed()); match.hasMatch()) {
        code = match.captured(1);
        parts.removeFirst();
    }
    // The module it is in, last, is of no use to a reader.
    if (!parts.isEmpty() && parts.last().trimmed().startsWith("*import "))
        parts.removeLast();
    return {code, proseHtml(parts.join("\n\n").trimmed())};
}

// Within a line: code, links as their words, and bold.
static QString spans(const QString &line) {
    static const QRegularExpression code("(`+)(.+?)\\1"), link("!?\\[([^\\]]*)\\]\\([^)]*\\)"), bold("\\*\\*(.+?)\\*\\*");
    const auto words = [](QString text) { return text.replace(link, "\\1").toHtmlEscaped().replace(bold, "<b>\\1</b>"); };
    QString html;
    qsizetype from = 0;
    for (auto it = code.globalMatch(line); it.hasNext();) {
        const auto match = it.next();
        html += words(line.mid(from, match.capturedStart() - from));
        html += "<span style=\"font-family:monospace\">" + match.captured(2).toHtmlEscaped() + "</span>";
        from = match.capturedEnd();
    }
    return html + words(line.mid(from));
}

QString proseHtml(const QString &markdown) {
    static const QRegularExpression item("^\\s*([-*+]|\\d+\\.)\\s+(.*)$"), heading("^#+\\s+(.*)$");
    QStringList blocks;
    QString paragraph;
    bool code = false;
    const auto finish = [&] {
        if (!paragraph.isEmpty())
            blocks << "<p style=\"margin:0 0 8px 0\">" + paragraph + "</p>";
        paragraph.clear();
    };
    for (const QString &line : markdown.split('\n')) {
        if (line.trimmed().startsWith("```")) {
            finish();
            code = !code;
        } else if (code) {
            paragraph += (paragraph.isEmpty() ? "" : "<br/>") + ("<span style=\"font-family:monospace;white-space:pre-wrap\">" + line.toHtmlEscaped() + "</span>");
        } else if (line.trimmed().isEmpty()) {
            finish();
        } else if (const auto title = heading.match(line); title.hasMatch()) {
            finish();
            paragraph = "<b>" + spans(title.captured(1)) + "</b>";
            finish();
        } else if (const auto entry = item.match(line); entry.hasMatch()) {
            finish();
            paragraph = (entry.captured(1).size() > 1 ? entry.captured(1) : QString("•")) + " " + spans(entry.captured(2));
        } else {
            paragraph += (paragraph.isEmpty() ? "" : " ") + spans(line.trimmed());
        }
    }
    finish();
    return blocks.join("");
}
