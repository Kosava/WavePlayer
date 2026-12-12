#pragma once
// Pretraga titlova sa više provajdera, async preko QNetworkAccessManager-a
// (bez niti — odgovori stižu u GUI nit):
//   OpenSubtitles.com (API key), OpenSubtitles.org (stari API),
//   Podnapisi.net (besplatan), Subdl.com (API key), Titlovi.com (nalog).
// Podešavanja: plugins.subtitle_search.* u config.json (isto kao Python).

#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <functional>

class Config;

struct SubtitleResult {
    QString title, language, languageName, provider, downloadUrl, filename, format = "srt";
    double rating = 0;
    int downloads = 0;
    bool hashMatch = false;
    QString localPath;
    QString fileId;   // OpenSubtitles.com
};
using SubtitleResults = QList<SubtitleResult>;

class SubtitleSearch : public QObject {
    Q_OBJECT
public:
    explicit SubtitleSearch(const Config &config, QObject *parent = nullptr);

    void search(const QString &query, const QStringList &langs, const QString &filePath);   // svaki jezik posebno
    std::function<int(const QStringList &)> chooseSubtitle;
    void download(const SubtitleResult &result, const QString &destDir);
    void cancel() { ++m_generation; }
    void resetSession() { cancel(); m_titloviToken.clear(); m_osToken.clear(); }
    QString providerSummary() const;   // za label u dijalogu
    QStringList summary() const { return m_summary; }
    QStringList errors() const { return m_errors; }   // mrežne greške poslednje pretrage

    static QList<QPair<QString, QString>> languages();   // (naziv, kod)

signals:
    void partialResults(const SubtitleResults &results);
    void searchFinished(const SubtitleResults &results);
    void downloadFinished(bool ok, const QString &pathOrError);

protected:
    using Done = std::function<void(int status, const QByteArray &body)>;
    using Headers = QList<QPair<QByteArray, QByteArray>>;
    using Collect = std::function<void(const SubtitleResults &)>;

    virtual void send(const QUrl &url, const Headers &headers, const QByteArray &verb, const QByteArray &body, Done done,
              int retries = 1);
private:
    QString cfg(const char *key) const;
    bool enabled(const char *provider, bool def) const;
    Headers osComHeaders() const;

    // Provajderi — svaki pozove done tačno jednom
    void searchOsCom(const QString &q, const QString &lang, const QString &hash, Collect done);
    void searchOsOrg(const QString &q, const QString &lang, const QString &hash, qint64 size, Collect done);
    void podnapisiPage(const QString &q, const QString &lang, int page, SubtitleResults acc, Collect done);
    void searchSubdl(const QString &q, const QString &lang, Collect done);
    void searchTitlovi(const QString &q, const QStringList &languages, bool retried, Collect done, int page = 1, SubtitleResults acc = {});
    void titloviLogin(std::function<void(bool)> done);

    void fetchAndSave(const SubtitleResult &r, const QString &destDir, const QString &url, const Headers &headers);

    const Config &m_config;
    QNetworkAccessManager m_net;
    int m_generation = 0;   // nova pretraga poništava zakasnele odgovore stare
    int m_pending = 0;
    SubtitleResults m_results;
    QStringList m_errors, m_summary;
    QString m_osToken, m_titloviToken;
    qint64 m_titloviUserId = 0;
};
