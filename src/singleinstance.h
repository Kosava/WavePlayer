#pragma once
// Single-instance: prva instanca sluša na lokalnom socketu; svako sledeće
// pokretanje pošalje svoje argumente (fajlove/URL-ove) i odmah izađe.

#include <QObject>
#include <QStringList>

class QLocalServer;

class SingleInstance : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(QObject *parent = nullptr);
    bool sendToRunning(const QStringList &args);   // true → ovaj proces treba da izađe
    bool listen();
    void close();

signals:
    void messageReceived(const QStringList &args);

private:
    void onNewConnection();
    QString m_name;
    QLocalServer *m_server = nullptr;
};
