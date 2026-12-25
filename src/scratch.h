#pragma once

#include <QByteArray>
#include <QString>

// The scratch file: read once, and written whole each time the text has
// changed. It notices when someone else wrote the file in between, so an
// automatic save never overwrites what the user hasn't seen.
class Scratch {
public:
    enum class Result { Ok, Changed, NotText, Failed };

    explicit Scratch(const QString &path) : m_path(path) {}

    QString path() const { return m_path; }
    // Whether there was a file when it was last read or written.
    bool exists() const { return m_exists; }
    QString error() const { return m_error; }

    // A file that isn't there yet is Ok, and leaves `text` as it was given.
    Result load(QString *text);
    // Writes unless the text is what's already there; `overwrite` replaces a
    // version of the file this app hasn't read.
    Result save(const QString &text, bool overwrite = false);

private:
    bool read(QByteArray *bytes, bool *exists);

    QString m_path, m_error;
    QByteArray m_onDisk;
    bool m_exists = false;
};
