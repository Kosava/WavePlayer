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
    static inline QString secretProgram = "/usr/bin/secret-tool";   // test ga zamenjuje

private:
    void load();
    QVariant value(const QString &key, const QVariant &def = {}) const;
    void loadSecret(const QString &key) const;
    mutable QJsonObject m_data;
    mutable QStringList m_locked;   // tajne koje još nisu pročitane iz priveska
    mutable QMap<QString,QString> m_refs, m_saved, m_failed;
    mutable QMap<QString,QJsonValue> m_original;
    QString m_path;
    mutable QJsonObject m_base;
};
