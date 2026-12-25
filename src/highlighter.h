#pragma once

#include <QSyntaxHighlighter>

#include "theme.h"

// Colors Lean's keywords, comments, strings, numbers and `sorry` from the theme.
class Highlighter : public QSyntaxHighlighter {
    Q_OBJECT

public:
    Highlighter(QTextDocument *document, Theme *theme);

protected:
    void highlightBlock(const QString &text) override;

private:
    void readColors();
    void recolor();

    Theme *m_theme;
    QTextCharFormat m_keyword, m_comment, m_string, m_number, m_sorry;
};
