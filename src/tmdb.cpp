#include "tmdb.h"
#include "config.h"
#include "mediautil.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QStandardPaths>

static const QString API = "https://api.themoviedb.org/3";
static const QString IMG = "https://image.tmdb.org/t/p";

TmdbClient::TmdbClient(const Config &config, QObject *parent) : QObject(parent), m_config(config) {}

bool TmdbClient::hasApiKey() const { return !m_config.get("plugins.tmdb.api_key", "").toString().trimmed().isEmpty(); }

void TmdbClient::get(const QString &path, QUrlQuery query, std::function<void(const QJsonObject &)> done)
{
    query.addQueryItem("api_key", m_config.get("plugins.tmdb.api_key", "").toString().trimmed());
    query.addQueryItem("language", m_config.get("plugins.tmdb.language", "en-US").toString());
    QUrl url(API + path);
    url.setQuery(query);
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "WavePlayer/" APP_VERSION);
    req.setTransferTimeout(10000);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            const QString msg = QJsonDocument::fromJson(reply->readAll())["status_message"].toString(reply->errorString());
            qWarning() << "TMDb greška:" << int(reply->error());
            emit failed(msg);
            return;
        }
        done(QJsonDocument::fromJson(reply->readAll()).object());
    });
}

static QString image(const QJsonObject &o, const char *key, const char *size)
{
    const QString p = o[key].toString();
    return p.isEmpty() ? QString() : QString("%1/%2%3").arg(IMG, size, p);
}

static QStringList names(const QJsonArray &arr, int max)
{
    QStringList out;
    for (const QJsonValue &v : arr)
        if (out.size() < max)
            out << v["name"].toString();
    return out;
}

void TmdbClient::lookup(const QString &filePath)
{
    const ParsedName p = parseMediaFilename(QFileInfo(filePath).fileName());
    if (p.title.isEmpty()) {
        emit notFound();
        return;
    }
    if (p.season > 0)
        searchTv(p.title, p.season, p.episode);
    else
        searchMovie(p.title, p.year);
}

void TmdbClient::searchMovie(const QString &title, int year)
{
    QUrlQuery q{{"query", title}};
    if (year)
        q.addQueryItem("year", QString::number(year));
    get("/search/movie", q, [=, this](const QJsonObject &search) {
        const QJsonArray results = search["results"].toArray();
        if (results.isEmpty()) {
            emit notFound();
            return;
        }
        const int id = results.first()["id"].toInt();
        get(QString("/movie/%1").arg(id), QUrlQuery{{"append_to_response", "credits"}}, [=, this](const QJsonObject &d) {
            MediaMetadata m;
            m.title = d["title"].toString(title);
            m.originalTitle = d["original_title"].toString();
            m.year = d["release_date"].toString().left(4).toInt();
            m.overview = d["overview"].toString();
            m.rating = d["vote_average"].toDouble();
            m.voteCount = d["vote_count"].toInt();
            m.genres = names(d["genres"].toArray(), 99);
            m.runtime = d["runtime"].toInt();
            m.posterUrl = image(d, "poster_path", "w500");
            m.backdropUrl = image(d, "backdrop_path", "w1280");
            m.tmdbId = id;
            m.imdbId = d["imdb_id"].toString();
            for (const QJsonValue &c : d["credits"]["crew"].toArray())
                if (c["job"].toString() == "Director") {
                    m.director = c["name"].toString();
                    break;
                }
            m.cast = names(d["credits"]["cast"].toArray(), 6);
            emit found(m);
        });
    });
}

void TmdbClient::searchTv(const QString &title, int season, int episode)
{
    get("/search/tv", QUrlQuery{{"query", title}}, [=, this](const QJsonObject &search) {
        const QJsonArray results = search["results"].toArray();
        if (results.isEmpty()) {
            emit notFound();
            return;
        }
        const int id = results.first()["id"].toInt();
        get(QString("/tv/%1").arg(id), QUrlQuery{{"append_to_response", "credits"}}, [=, this](const QJsonObject &d) {
            MediaMetadata m;
            m.title = d["name"].toString(title);
            m.originalTitle = d["original_name"].toString();
            m.year = d["first_air_date"].toString().left(4).toInt();
            m.overview = d["overview"].toString();
            m.rating = d["vote_average"].toDouble();
            m.voteCount = d["vote_count"].toInt();
            m.genres = names(d["genres"].toArray(), 99);
            m.posterUrl = image(d, "poster_path", "w500");
            m.backdropUrl = image(d, "backdrop_path", "w1280");
            m.mediaType = "tv";
            m.tmdbId = id;
            m.cast = names(d["credits"]["cast"].toArray(), 6);
            m.season = season;
            m.episode = episode;
            if (episode <= 0) {
                emit found(m);
                return;
            }
            get(QString("/tv/%1/season/%2/episode/%3").arg(id).arg(season).arg(episode), {},
                [=, this](const QJsonObject &ep) mutable {
                    m.episodeTitle = ep["name"].toString();
                    m.overview = ep["overview"].toString(m.overview);
                    if (ep.contains("vote_average"))
                        m.rating = ep["vote_average"].toDouble();
                    if (!ep["still_path"].toString().isEmpty())
                        m.backdropUrl = image(ep, "still_path", "w1280");
                    m.title += QString(" S%1E%2").arg(season, 2, 10, QChar('0')).arg(episode, 2, 10, QChar('0'));
                    if (!m.episodeTitle.isEmpty())
                        m.title += " — " + m.episodeTitle;
                    emit found(m);
                });
        });
    });
}

void TmdbClient::fetchImage(const QString &url)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/WavePlayer/tmdb_cache";
    const QString file = dir + "/" + QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Md5).toHex()
                         + (url.contains(".png") ? ".png" : ".jpg");
    QFile cached(file);
    if (cached.open(QIODevice::ReadOnly)) {
        emit imageReady(url, cached.readAll());
        return;
    }
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            qWarning() << "TMDb slika:" << int(reply->error());
            return;
        }
        const QByteArray data = reply->readAll();
        QDir().mkpath(dir);
        QFile out(file);
        if (out.open(QIODevice::WriteOnly))
            out.write(data);
        emit imageReady(url, data);
    });
}
