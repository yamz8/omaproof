#pragma once

#include <QLocalServer>
#include <QObject>

// Two windows would save over each other's scratch file, so a second launch
// brings the first window forward instead.
class Instance : public QObject {
    Q_OBJECT

public:
    explicit Instance(const QString &file, QObject *parent = nullptr);

    // True when another instance has the file, and has been told to show itself.
    bool handOver();
    // Stops answering, once this one is quitting and has saved.
    void release() { m_server.close(); }

signals:
    // The launcher's token, which lets a Wayland window take the focus.
    void raised(const QString &activationToken);

private:
    QString m_name;
    QLocalServer m_server;
};
