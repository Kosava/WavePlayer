#include "medialibrary.h"
#include "mediautil.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <tuple>

static const QStringList VIDEO_EXTS = {"mp4", "mkv", "avi", "mov", "wmv", "flv", "webm", "m4v", "ts", "mpg", "mpeg", "3gp", "ogv"};
static const QStringList AUDIO_EXTS = {"mp3", "flac", "ogg", "wav", "m4a", "opus", "aac", "wma", "ape", "alac"};

static double now() { return QDateTime::currentMSecsSinceEpoch() / 1000.0; }

MediaLibrary::MediaLibrary(const QString &dbPath) : m_path(dbPath)
{
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject raw = QJsonDocument::fromJson(f.readAll()).object();
    m_items = raw["items"].toObject();
    m_scanDirs = raw["scan_dirs"].toVariant().toStringList();
    m_lastScan = raw["last_scan"].toDouble();
    qInfo() << "MediaLibrary:" << m_items.size() << "stavki," << m_scanDirs.size() << "scan dir-ova";
}

QJsonObject MediaLibrary::createItem(const QString &path)
{
    const QFileInfo fi(path);
    const bool audio = AUDIO_EXTS.contains(fi.suffix().toLower());
    // Naslov bez release informacija ("Film.2008.1080p.BluRay" → "Film 2008")
    QString title = fi.completeBaseName();
    title.remove(QRegularExpression(R"([\.\s\-_]*(1080p|720p|2160p|4[kK]|[xXhH]\.?26[45]|BluRay|WEB|HDTV|BRRip|DVDRip|HEVC|AAC|DTS|REMUX|HDR|SDR|PROPER|REPACK|iNTERNAL).*)",
                                    QRegularExpression::CaseInsensitiveOption));
    for (QChar c : {'.', '_', '-', '[', ']', '(', ')'})
        title.replace(c, ' ');
    title = title.simplified();

    const ParsedName p = parseMediaFilename(fi.fileName());
    QJsonObject item{
        {"path", path}, {"title", title}, {"media_type", audio ? "audio" : p.season ? "tv" : "video"},
        {"duration", 0.0}, {"size_mb", std::round(fi.size() / 1048576.0 * 10) / 10}, {"added_at", now()},
        {"last_played", 0.0}, {"play_count", 0}, {"resume_position", 0.0}, {"watched", false}, {"favorite", false},
        {"series_name", ""}, {"season", 0}, {"episode", 0}, {"year", 0}, {"rating", 0.0},
        {"genres", QJsonArray()}, {"poster_url", ""}, {"tags", QJsonArray()},
    };
    if (p.season) {
        item["series_name"] = p.title;
        item["season"] = p.season;
        item["episode"] = p.episode;
        item["title"] = QString("S%1E%2 — %3").arg(p.season, 2, 10, QChar('0')).arg(p.episode, 2, 10, QChar('0')).arg(title);
    }
    return item;
}

int MediaLibrary::scan(const QStringList &dirs)
{
    for (const QString &d : dirs)
        if (!m_scanDirs.contains(d))
            m_scanDirs << d;
    int added = 0;
    for (const QString &dir : std::as_const(m_scanDirs)) {
        if (!QFileInfo(dir).isDir()) {
            qWarning() << "Scan dir ne postoji:" << dir;
            continue;
        }
        QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString ext = QFileInfo(path).suffix().toLower();
            if (m_items.contains(path) || !(VIDEO_EXTS.contains(ext) || AUDIO_EXTS.contains(ext)))
                continue;
            m_items[path] = createItem(path);
            ++added;
        }
    }
    m_lastScan = now();
    m_dirty = true;
    save();
    qInfo() << "Scan završen:" << added << "novih, ukupno" << m_items.size();
    return added;
}

void MediaLibrary::recordPlay(const QString &path)
{
    QJsonObject item = m_items.value(path).toObject();
    if (item.isEmpty()) {
        const QString ext = QFileInfo(path).suffix().toLower();
        if (path.contains("://") || !(VIDEO_EXTS.contains(ext) || AUDIO_EXTS.contains(ext)))
            return;   // URL-ovi i ostalo ne ulaze u biblioteku
        item = createItem(path);
    }
    item["last_played"] = now();
    item["play_count"] = item["play_count"].toInt() + 1;
    m_items[path] = item;
    m_dirty = true;
}

void MediaLibrary::updatePosition(const QString &path, double position, double duration)
{
    QJsonObject item = m_items.value(path).toObject();
    if (item.isEmpty())
        return;
    item["resume_position"] = position;
    if (duration > 0) {
        item["duration"] = duration;
        if (position / duration > 0.9) {   // odgledano
            item["watched"] = true;
            item["resume_position"] = 0.0;
        }
    }
    m_items[path] = item;
    m_dirty = true;
}

bool MediaLibrary::toggleFavorite(const QString &path)
{
    QJsonObject item = m_items.value(path).toObject();
    if (item.isEmpty())
        return false;
    item["favorite"] = !item["favorite"].toBool();
    m_items[path] = item;
    m_dirty = true;
    return item["favorite"].toBool();
}

QList<QJsonObject> MediaLibrary::items(Category category, const QString &search) const
{
    const QString q = search.toLower();
    QList<QJsonObject> out;
    for (auto it = m_items.begin(); it != m_items.end(); ++it) {
        const QJsonObject i = it.value().toObject();
        const QString type = i["media_type"].toString();
        const bool series = !i["series_name"].toString().isEmpty();
        const bool keep = category == Recent      ? i["last_played"].toDouble() > 0
                          : category == Movies    ? type == "video" && !series
                          : category == Series    ? series
                          : category == Music     ? type == "audio"
                          : category == Favorites ? i["favorite"].toBool()
                                                  : true;
        const bool match = q.isEmpty() || i["title"].toString().toLower().contains(q)
                           || i["series_name"].toString().toLower().contains(q)
                           || QFileInfo(it.key()).fileName().toLower().contains(q);
        if (keep && match)
            out << i;
    }
    auto by = [](const char *key) {
        return [key](const QJsonObject &a, const QJsonObject &b) { return a[key].toDouble() > b[key].toDouble(); };
    };
    if (category == Recent) {
        std::sort(out.begin(), out.end(), by("last_played"));
        out = out.mid(0, 50);
    } else if (category == Series) {
        std::sort(out.begin(), out.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return std::tuple(a["series_name"].toString().toLower(), a["season"].toInt(), a["episode"].toInt())
                   < std::tuple(b["series_name"].toString().toLower(), b["season"].toInt(), b["episode"].toInt());
        });
    } else {
        std::sort(out.begin(), out.end(), by("added_at"));
    }
    return out;
}

void MediaLibrary::save()
{
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning() << "Library DB save greška:" << f.errorString();
        return;
    }
    f.write(QJsonDocument(QJsonObject{{"items", m_items}, {"scan_dirs", QJsonArray::fromStringList(m_scanDirs)},
                                      {"last_scan", m_lastScan}}).toJson());
    if (f.commit())
        m_dirty = false;
}

void MediaLibrary::saveIfDirty()
{
    if (m_dirty)
        save();
}
