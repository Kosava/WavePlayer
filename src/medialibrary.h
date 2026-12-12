#pragma once
// Medijska biblioteka: skeniranje foldera, istorija gledanja, omiljeno.
// Isti fajl i format kao Python verzija: ~/.config/WavePlayer/plugins/media_library.json
// (stavke su JSON objekti — nepoznata polja se čuvaju netaknuta).

#include <QJsonObject>
#include <QStringList>
#include <functional>

class MediaLibrary {
public:
    explicit MediaLibrary(const QString &dbPath);

    int scan(const QStringList &dirs);   // vraća broj novih stavki
    void discover(const QStringList &dirs, const std::function<bool()> &cancel,
                  const std::function<void(QJsonObject)> &batch) const;
    int addDiscovered(const QJsonObject &batch);
    void finishScan(const QStringList &dirs);
    void recordPlay(const QString &path);
    void updatePosition(const QString &path, double position, double duration);
    bool toggleFavorite(const QString &path);
    void save();
    void saveIfDirty();

    enum Category { Recent, Movies, Series, Music, Favorites, All };
    QList<QJsonObject> items(Category category, const QString &search = {}) const;
    QJsonObject item(const QString &path) const { return m_items.value(path).toObject(); }
    int count() const { return int(m_items.size()); }
    QStringList scanDirs() const { return m_scanDirs; }

    static QJsonObject createItem(const QString &path);

private:
    QString m_path;
    QJsonObject m_base;
    QJsonObject m_items;   // putanja → stavka
    QStringList m_scanDirs;
    double m_lastScan = 0;
    bool m_dirty = false;
};
