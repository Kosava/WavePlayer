#pragma once
// Konfiguracija aplikacije — isti config.json kao Python verzija
// (~/.config/WavePlayer/config.json), pa se podešavanja prenose.

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariant>

class Config {
public:
    Config();                                  // učitaj sa diska
    static Config defaultsOnly();              // samo podrazumevane vrednosti (Reset)
    explicit Config(const QString &path);

    QVariant get(const QString &key, const QVariant &def = {}) const;
    void set(const QString &key, const QVariant &value);
    bool save() const;

    QStringList recentFiles() const;
    void addRecentFile(const QString &path);
    void clearRecentFiles();

    QString path() const { return m_path; }
    static QString configDir();

private:
    void load();
    QJsonObject m_data;
    mutable QMap<QString,QString> m_refs, m_saved, m_failed;
    mutable QMap<QString,QJsonValue> m_original;
    QString m_path;
    mutable QJsonObject m_base;
};
