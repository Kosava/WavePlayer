#include "singleinstance.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <unistd.h>

static const int CONNECT_TIMEOUT_MS = 500;
static const int WRITE_TIMEOUT_MS = 1000;

SingleInstance::SingleInstance(QObject *parent)
    : QObject(parent), m_name(QString("WavePlayer-%1").arg(getuid()))   // UID → korisnici ne smetaju jedni drugima
{
}

bool SingleInstance::sendToRunning(const QStringList &args)
{
    QLocalSocket sock;
    sock.connectToServer(m_name);
    if (!sock.waitForConnected(CONNECT_TIMEOUT_MS))
        return false;

    const QByteArray payload = QJsonDocument(QJsonObject{{"args", QJsonArray::fromStringList(args)}}).toJson(QJsonDocument::Compact);
    const qint64 written = sock.write(payload);
    if (sock.bytesToWrite() > 0)
        sock.waitForBytesWritten(WRITE_TIMEOUT_MS);
    sock.flush();
    sock.disconnectFromServer();
    if (sock.state() != QLocalSocket::UnconnectedState)
        sock.waitForDisconnected(WRITE_TIMEOUT_MS);
    if (written != payload.size()) {
        qWarning() << "Slanje drugoj instanci nije uspelo — pokrećem novu";
        return false;
    }
    qInfo() << "Već pokrenut WavePlayer — prosleđeno" << args.size() << "argumenata";
    return true;
}

bool SingleInstance::listen()
{
    // Socket od procesa koji je pao ostaje na disku — sigurno ga je ukloniti,
    // sendToRunning je već utvrdio da niko ne sluša
    QLocalServer::removeServer(m_name);
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server->listen(m_name)) {
        qWarning() << "Single-instance server nije pokrenut:" << m_server->errorString();
        return false;
    }
    connect(m_server, &QLocalServer::newConnection, this, &SingleInstance::onNewConnection);
    return true;
}

void SingleInstance::onNewConnection()
{
    while (QLocalSocket *conn = m_server->nextPendingConnection()) {
        // Poruka je kompletna tek kad druga strana zatvori vezu
        connect(conn, &QLocalSocket::disconnected, this, [this, conn] {
            const QJsonObject msg = QJsonDocument::fromJson(conn->readAll()).object();
            QStringList args;
            for (const QJsonValue &v : msg.value("args").toArray())
                if (!v.toString().isEmpty())
                    args << v.toString();
            conn->deleteLater();
            qInfo() << "Poruka od druge instance:" << args.size();
            emit messageReceived(args);
        });
    }
}

void SingleInstance::close()
{
    if (m_server)
        m_server->close();
}
