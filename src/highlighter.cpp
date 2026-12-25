#include "highlighter.h"

#include <QSet>

namespace {

// Qt lays out a line's color ranges in quadratic time, so a very long line
// is scanned but stays uncolored.
constexpr int longLine = 2000;

// Block states: 0 is code, and past it either the depth of nested comments or,
// from here on, a string left open.
constexpr int inString = 1000;

const QSet<QString> &keywords() {
    static const QSet<QString> words{
        "theorem", "lemma", "example", "def", "abbrev", "instance", "class", "structure", "inductive", "axiom",
        "opaque", "variable", "universe", "namespace", "section", "end", "open", "import", "export", "where",
        "by", "fun", "λ", "let", "have", "show", "from", "suffices", "calc", "match", "with", "if", "then", "else",
        "do", "return", "for", "in", "while", "at", "deriving", "extends", "mutual", "private", "protected", "public",
        "noncomputable", "partial", "unsafe", "termination_by", "decreasing_by", "set_option", "attribute", "local",
        "scoped", "macro", "syntax", "notation", "infix", "infixl", "infixr", "prefix", "postfix", "elab",
        "macro_rules", "module", "meta", "Prop", "Type", "Sort", "intro", "intros", "exact", "apply", "refine", "rw",
        "rewrite", "simp", "simp_all", "constructor", "cases", "rcases", "obtain", "induction", "rfl", "exists", "left",
        "right", "assumption", "contradiction", "exfalso", "unfold", "decide", "omega", "grind", "funext", "ext",
        "congr", "specialize", "subst", "split", "trivial", "injection", "generalize", "revert", "clear", "rename_i",
        "next", "case", "repeat", "try", "all_goals", "any_goals", "first", "conv", "symm", "calc", "use", "ring",
        "linarith", "nlinarith", "norm_num", "aesop", "by_cases", "by_contra", "push_neg", "field_simp",
    };
    return words;
}

} // namespace

Highlighter::Highlighter(QTextDocument *document, Theme *theme) : QSyntaxHighlighter(document), m_theme(theme) {
    readColors();
    connect(theme, &Theme::changed, this, [this] {
        const QColor before = m_keyword.foreground().color(), comment = m_comment.foreground().color();
        readColors();
        if (before != m_keyword.foreground().color() || comment != m_comment.foreground().color())
            rehighlight();
    });
}

void Highlighter::readColors() {
    const QVariantMap colors = m_theme->colors();
    auto color = [&](const char *key) { return colors.value(key).value<QColor>(); };
    m_keyword.setForeground(color("accent"));
    m_comment.setForeground(m_theme->secondary());
    m_string.setForeground(color("green"));
    m_number.setForeground(color("cyan"));
    m_sorry.setForeground(color("red"));
}

void Highlighter::highlightBlock(const QString &text) {
    auto paint = [&](qsizetype from, qsizetype to, const QTextCharFormat &format) {
        if (text.size() <= longLine)
            setFormat(int(from), int(to - from), format);
    };
    const int before = std::max(0, previousBlockState());
    int depth = before >= inString ? 0 : before;
    bool string = before >= inString;
    qsizetype i = 0, start = 0;
    const qsizetype size = text.size();
    while (i < size || depth || string) {
        if (depth) {
            for (; i < size && depth; ++i) {
                const QStringView pair = QStringView(text).mid(i, 2);
                if (pair == QLatin1String("-/")) {
                    --depth;
                    ++i;
                } else if (pair == QLatin1String("/-")) {
                    ++depth;
                    ++i;
                }
            }
            paint(start, i, m_comment);
            if (depth)
                break;
        } else if (string) {
            for (; i < size && string; ++i) {
                if (text[i] == '\\')
                    ++i;
                else if (text[i] == '"')
                    string = false;
            }
            i = std::min(i, size);
            paint(start, i, m_string);
            if (string)
                break;
        }
        if (i >= size)
            break;
        start = i;
        const QChar c = text[i];
        const QStringView pair = QStringView(text).mid(i, 2);
        if (pair == QLatin1String("--")) {
            paint(i, size, m_comment);
            break;
        } else if (pair == QLatin1String("/-")) {
            depth = 1;
            i += 2;
        } else if (c == '"') {
            string = true;
            ++i;
        } else if (c.isDigit()) {
            while (i < size && (text[i].isLetterOrNumber() || (text[i] == '.' && i + 1 < size && text[i + 1].isDigit())))
                ++i;
            paint(start, i, m_number);
        } else if (c.isLetter() || c == '_') {
            // A dotted name is one word, so Or.left isn't the tactic left.
            while (i < size && (text[i].isLetterOrNumber() || text[i] == '_' || text[i] == '\'' || text[i] == '!'
                                || text[i] == '?' || (text[i] == '.' && i + 1 < size && text[i + 1].isLetter())))
                ++i;
            const QString word = text.mid(start, i - start);
            const bool projection = start > 0 && text[start - 1] == '.';
            if (word == "sorry" || word == "admit")
                paint(start, i, m_sorry);
            else if (!projection && keywords().contains(word))
                paint(start, i, m_keyword);
        } else if (c == '#') {
            ++i;
            while (i < size && (text[i].isLetter() || text[i] == '_'))
                ++i;
            if (i - start > 1)
                paint(start, i, m_keyword);
        } else {
            ++i;
        }
    }
    setCurrentBlockState(string ? inString : std::min(depth, inString - 1));
}
