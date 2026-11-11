#pragma once
// YouTube pretraga i playliste preko yt-dlp (QProcess, async — bez niti).
// Puštanje ne treba yt-dlp ovde: mpv sam poziva yt-dlp za YouTube URL.

#include <QList>
#include <QObject>
#include <QString>

class QProcess;

struct YtResult {
    QString title, url, id, channel;
    int durationSeconds = 0;
    qint64 views = 0;
    bool isLive = false;
};

// (naziv, ytdl-format) — indeks se čuva u plugins.youtube.default_quality
QList<QPair<QString, QString>> youtubeQualities();
bool isYouTubeUrl(const QString &url);
QList<YtResult> parseYtDlpLines(const QByteArray &output);   // --dump-json --flat-playlist
QString formatYtDuration(int seconds);                     // "3:45", "1:02:03", "LIVE"
QString formatViews(qint64 count);                         // "1.2M", "456K"

class YouTube : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    static bool available();   // yt-dlp u PATH-u
    void search(const QString &query, int maxResults = 15);
    void playlist(const QString &url, int maxItems = 100);

signals:
    void results(const QList<YtResult> &items);
    void failed(const QString &error);

private:
    void run(const QStringList &args, int timeoutMs);
    QProcess *m_proc = nullptr;
};
