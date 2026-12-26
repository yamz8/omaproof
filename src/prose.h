#pragma once

#include <QPair>
#include <QString>

// What Lean says about a name: Markdown with the name's type first, in a code
// block, and its documentation after. Returned as the type, and the rest as
// HTML that holds nothing but text, since a comment in a library is no reason
// to fetch a picture.
QPair<QString, QString> splitInfo(const QString &markdown);
QString proseHtml(const QString &markdown);
