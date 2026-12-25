#include "scratch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStringDecoder>

#include <cerrno>

bool Scratch::read(QByteArray *bytes, bool *exists) {
    QFile file(m_path);
    *exists = file.exists();
    if (!*exists)
        return true;
    if (!file.open(QIODevice::ReadOnly)) {
        m_error = QFileInfo(m_path).isDir() ? qt_error_string(EISDIR) : file.errorString();
        return false;
    }
    *bytes = file.readAll();
    return true;
}

Scratch::Result Scratch::load(QString *text) {
    QByteArray bytes;
    bool exists = false;
    if (!read(&bytes, &exists))
        return Result::Failed;
    if (exists) {
        QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
        const QString decoded = decode(bytes);
        if (decode.hasError())
            return Result::NotText;
        *text = decoded;
    }
    m_onDisk = bytes;
    m_exists = exists;
    return Result::Ok;
}

Scratch::Result Scratch::save(const QString &text, bool overwrite) {
    const QByteArray bytes = text.toUtf8();
    QByteArray current;
    bool exists = false;
    if (!read(&current, &exists))
        return Result::Failed;
    if (exists && current == bytes) {
        m_onDisk = bytes;
        m_exists = true;
        return Result::Ok;
    }
    // A file deleted meanwhile holds nothing to lose, so it is written again.
    if (exists && !overwrite && (!m_exists || current != m_onDisk))
        return Result::Changed;

    QDir().mkpath(QFileInfo(m_path).absolutePath());
    if (const QFileInfo there(m_path); there.exists() && !there.isWritable()) {
        m_error = qt_error_string(EACCES);
        return Result::Failed;
    }
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        m_error = file.errorString();
        return Result::Failed;
    }
    m_onDisk = bytes;
    m_exists = true;
    return Result::Ok;
}
