#pragma once
// Pamćenje pozicije gledanja (resume.json pored config.json).
//
// Pravila:
//   - kratki fajlovi (< MIN_DURATION) se ne pamte
//   - pozicija pre MIN_POSITION se ne pamti (tek si počeo)
//   - blizu kraja (poslednjih ~5%, min 30 s) → odgledano, briše se
//   - najviše MAX_ENTRIES unosa, najstariji se izbacuju
// Upis je atomski (QSaveFile).

#include <QHash>
#include <QJsonObject>
#include <QPair>
#include <QString>
#include <optional>

using Progress = QPair<double, double>;   // (pozicija, trajanje)

class ResumeStore {
public:
    static constexpr double MIN_DURATION = 120.0;
    static constexpr double MIN_POSITION = 30.0;
    static constexpr double END_MARGIN_MIN = 30.0;
    static constexpr double END_MARGIN_FRACTION = 0.05;
    static constexpr int MAX_ENTRIES = 300;
    static constexpr qint64 FLUSH_INTERVAL_MS = 10000;

    explicit ResumeStore(const QString &path);

    void flush(bool force = false);
    static QString keyFor(const QString &path);
    std::optional<Progress> get(const QString &path) const;
    static bool isFinished(double position, double duration);
    void update(const QString &path, double position, double duration);
    void remove(const QString &path);
    void setSubtitle(const QString &path, QJsonObject choice);
    QJsonObject subtitle(const QString &path) const;
    QHash<QString, Progress> allProgress() const;

private:
    void prune();
    QString m_path;
    QJsonObject m_base;
    QJsonObject m_data, m_subtitles;
    bool m_dirty = false;
    qint64 m_lastFlush = 0;
};

QString formatTime(double seconds);
