#include "instance.h"

#include <QCryptographicHash>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>

Instance::Instance(const QString &file, QObject *parent)
    : QObject(parent),
      m_name(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/omaproof-"
             + QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Sha256).toHex().left(12)) {
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        QLocalSocket *caller = m_server.nextPendingConnection();
        connect(caller, &QLocalSocket::disconnected, this, [this, caller] {
            emit raised(QString::fromUtf8(caller->readAll()).trimmed());
            caller->deleteLater();
        });
    });
}

bool Instance::handOver() {
    // Two launches at once take turns, or both would find nobody there.
    QLockFile turn(m_name + ".lock");
    turn.tryLock(2000);
    QLocalSocket other;
    other.connectToServer(m_name);
    if (other.waitForConnected(300)) {
        other.write(qgetenv("XDG_ACTIVATION_TOKEN") + "\n");
        other.waitForBytesWritten(300);
        other.disconnectFromServer();
        return true;
    }
    // Nobody answers, so a socket file still there is a crashed run's.
    QLocalServer::removeServer(m_name);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(m_name))
        qWarning("A second launch will not find this one: %s", qPrintable(m_server.errorString()));
    return false;
}
