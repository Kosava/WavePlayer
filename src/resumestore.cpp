#include "profilejson.h"
#include "resumestore.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

ResumeStore::ResumeStore(const QString &path) : m_path(path)
{
    Profile::protect(m_path);
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject raw = QJsonDocument::fromJson(f.readAll()).object();
    m_base = raw;
    m_subtitles = raw.value("_subtitles").toObject();
    for (auto it = raw.begin(); it != raw.end(); ++it)
        if (it.value().isObject() && it.value().toObject().contains("pos"))
        {
            const auto key = it.key();
            if (key.contains("://") || key.startsWith("magnet:")) {
                m_data[keyFor(key)] = it.value();
                m_dirty = true;
            } else m_data[key] = it.value();
        }
    if (m_dirty) flush(true);
}

void ResumeStore::flush(bool force)
{
    if (!m_dirty)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now - m_lastFlush < FLUSH_INTERVAL_MS)
        return;
    auto local = m_data;
    local.insert("_subtitles",m_subtitles);
    if (Profile::save(m_path,m_base,local,[](QJsonObject &all) {
        auto subs = all.take("_subtitles").toObject();
        for (const auto &key : all.keys())
            if (key.contains("://") || key.startsWith("magnet:")) all.remove(key);
        for (auto *entries : {&all,&subs}) {
            while (entries->size() > MAX_ENTRIES) {
                auto oldest = entries->constBegin();
                for (auto it = oldest; it != entries->constEnd(); ++it)
                    if (it.value().toObject()["t"].toInteger() < oldest.value().toObject()["t"].toInteger()) oldest = it;
                entries->remove(oldest.key());
            }
        }
        if (!subs.isEmpty()) all.insert("_subtitles",subs);
    })) {
        m_dirty = false;
        m_lastFlush = now;
    }
}

QString ResumeStore::keyFor(const QString &path)
{
    if (path.contains("://") || path.startsWith("magnet:"))
        return "stream-" + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(),QCryptographicHash::Sha256).toHex());
    return QFileInfo(path).absoluteFilePath();
}

static QString subtitleKey(const QString &path)
{
    return QString::fromLatin1(QCryptographicHash::hash(ResumeStore::keyFor(path).toUtf8(), QCryptographicHash::Sha256).toHex());
}

QJsonObject ResumeStore::subtitle(const QString &path) const
{
    return m_subtitles.value(subtitleKey(path)).toObject().value("choice").toObject();
}

void ResumeStore::setSubtitle(const QString &path, QJsonObject choice)
{
    if (path.isEmpty() || choice.isEmpty() || subtitle(path) == choice) return;
    m_subtitles.insert(subtitleKey(path), QJsonObject{{"choice", choice}, {"t", QDateTime::currentMSecsSinceEpoch()}});
    while (m_subtitles.size() > MAX_ENTRIES) {
        auto oldest = m_subtitles.constBegin();
        for (auto it = oldest; it != m_subtitles.constEnd(); ++it)
            if (it.value().toObject()["t"].toInteger() < oldest.value().toObject()["t"].toInteger()) oldest = it;
        m_subtitles.remove(oldest.key());
    }
    m_dirty = true;
}

std::optional<Progress> ResumeStore::get(const QString &path) const
{
    const QJsonObject e = m_data.value(keyFor(path)).toObject();
    if (e.isEmpty())
        return std::nullopt;
    return Progress(e.value("pos").toDouble(), e.value("dur").toDouble());
}

bool ResumeStore::isFinished(double position, double duration)
{
    const double margin = std::max(END_MARGIN_MIN, duration * END_MARGIN_FRACTION);
    return position >= duration - margin;
}

void ResumeStore::update(const QString &path, double position, double duration)
{
    if (path.isEmpty() || duration < MIN_DURATION)
        return;
    const QString key = keyFor(path);
    if (position < MIN_POSITION || isFinished(position, duration)) {
        if (m_data.contains(key)) {
            m_data.remove(key);
            m_dirty = true;
        }
        return;
    }
    const QJsonObject old = m_data.value(key).toObject();
    if (!old.isEmpty() && std::abs(old.value("pos").toDouble() - position) < 1.0)
        return;   // bez promene — ne prljaj
    m_data[key] = QJsonObject{
        {"pos", std::round(position * 10) / 10},
        {"dur", std::round(duration * 10) / 10},
        {"t", QDateTime::currentSecsSinceEpoch()},
    };
    m_dirty = true;
    prune();
}

void ResumeStore::remove(const QString &path)
{
    const QString key = keyFor(path);
    if (m_data.contains(key)) {
        m_data.remove(key);
        m_dirty = true;
    }
}

QHash<QString, Progress> ResumeStore::allProgress() const
{
    QHash<QString, Progress> out;
    for (auto it = m_data.begin(); it != m_data.end(); ++it) {
        const QJsonObject e = it.value().toObject();
        out.insert(it.key(), {e.value("pos").toDouble(), e.value("dur").toDouble()});
    }
    return out;
}

void ResumeStore::prune()
{
    if (m_data.size() <= MAX_ENTRIES)
        return;
    QList<QPair<qint64, QString>> byAge;
    for (auto it = m_data.begin(); it != m_data.end(); ++it)
        byAge.append({it.value().toObject().value("t").toInteger(), it.key()});
    std::sort(byAge.begin(), byAge.end());
    const int extra = m_data.size() - MAX_ENTRIES;
    for (int i = 0; i < extra; ++i)
        m_data.remove(byAge[i].second);
}

QString formatTime(double seconds)
{
    const int total = int(std::max(0.0, seconds));
    const int h = total / 3600, m = (total % 3600) / 60, s = total % 60;
    if (h)
        return QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}
