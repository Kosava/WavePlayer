#pragma once
// Učitava .so plugine (QPluginLoader) i upravlja njihovim životnim ciklusom.
// Uključeno/isključeno: plugins.active.<ime> u config.json (kao Python verzija).

#include <QList>
#include <QString>

class Config;
class QWidget;
class WavePlayerHost;
class WavePlugin;

class PluginManager {
public:
    struct Entry {
        WavePlugin *plugin = nullptr;   // vlasnik je QPluginLoader (root instanca)
        QString path;
        QString name;
        bool enabled = false;
        QString error;
    };

    PluginManager(Config &config, WavePlayerHost *host);
    void loadAll(const QStringList &dirs);
    void shutdownAll();
    QList<WavePlugin *> active() const;
    void showDialog(QWidget *parent);   // lista, uključi/isključi, podešavanja

private:
    Config &m_config;
    WavePlayerHost *m_host;
    QList<Entry> m_entries;
};
