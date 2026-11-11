#pragma once
// TMDb (themoviedb.org) API v3 klijent — async, bez niti.
// Podešavanja: plugins.tmdb.api_key, plugins.tmdb.language.

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QUrlQuery>
#include <QObject>
#include <QStringList>
#include <functional>

class Config;

struct MediaMetadata {
    QString title, originalTitle, overview, posterUrl, backdropUrl, director, imdbId, episodeTitle;
    QString mediaType = "movie";   // movie / tv
    QStringList genres, cast;
    int year = 0, voteCount = 0, runtime = 0, tmdbId = 0, season = 0, episode = 0;
    double rating = 0;
};

class TmdbClient : public QObject {
    Q_OBJECT
public:
    explicit TmdbClient(const Config &config, QObject *parent = nullptr);
    bool hasApiKey() const;
    void lookup(const QString &filePath);   // → found / notFound / failed
    void fetchImage(const QString &url);    // → imageReady (sa diskom kao kešom)

signals:
    void found(const MediaMetadata &meta);
    void notFound();
    void failed(const QString &error);
    void imageReady(const QString &url, const QByteArray &data);

private:
    void get(const QString &path, QUrlQuery query, std::function<void(const QJsonObject &)> done);
    void searchMovie(const QString &title, int year);
    void searchTv(const QString &title, int season, int episode);

    const Config &m_config;
    QNetworkAccessManager m_net;
};
