#include "app/SingleInstance.h"

#include <QLocalSocket>
#include <QStandardPaths>

static QString runtimePath(const char *suffix)
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
           + QStringLiteral("/winters-unified-controller") + QLatin1String(suffix);
}

SingleInstance::SingleInstance(QObject *parent)
    : QObject(parent), m_socket(runtimePath(".sock")), m_lock(runtimePath(".lock"))
{
    m_lock.setStaleLockTime(0);   // only stale if its process is gone
}

bool SingleInstance::claim()
{
    if (!m_lock.tryLock()) {
        QLocalSocket s;
        s.connectToServer(m_socket);
        if (s.waitForConnected(1000)) {
            // On Wayland the running window needs this launch's token to be allowed to come to the front.
            s.write(qgetenv("XDG_ACTIVATION_TOKEN") + '\n');
            s.waitForBytesWritten(1000);
            s.disconnectFromServer();
        }
        return false;
    }
    QLocalServer::removeServer(m_socket);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(m_socket)) qWarning("Single instance: %s", qPrintable(m_server.errorString()));
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *s = m_server.nextPendingConnection()) {
            connect(s, &QLocalSocket::disconnected, this, [this, s] {
                const QByteArray token = s->readAll().trimmed();
                if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token);
                s->deleteLater();
                emit activated();
            });
        }
    });
    return true;
}
