#include "subtitlesearch.h"
#include "config.h"
#include "mediautil.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSslConfiguration>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>

// Isti User-Agent kao Python verzija — OpenSubtitles API ključ je vezan za ime aplikacije
static const QByteArray USER_AGENT = "WavePlayer v1.0";
static const QString OS_API = "https://api.opensubtitles.com/api/v1";
static const QString OS_ORG_API = "https://rest.opensubtitles.org/search";
static const QString PODNAPISI = "https://www.podnapisi.net/subtitles";
static const QString SUBDL_API = "https://api.subdl.com/api/v1/subtitles";
static const QString TITLOVI_API = "https://kodi.titlovi.com/api/subtitles";

static const QList<QPair<QString, QString>> LANGUAGES = {
    {"Srpski", "sr"},     {"Engleski", "en"},    {"Hrvatski", "hr"},   {"Bosanski", "bs"},  {"Slovenački", "sl"},
    {"Makedonski", "mk"}, {"Nemački", "de"},     {"Francuski", "fr"},  {"Španski", "es"},   {"Italijanski", "it"},
    {"Portugalski", "pt"}, {"Ruski", "ru"},      {"Poljski", "pl"},    {"Holandski", "nl"}, {"Rumunski", "ro"},
    {"Mađarski", "hu"},   {"Češki", "cs"},       {"Turski", "tr"},     {"Grčki", "el"},     {"Bugarski", "bg"},
    {"Arapski", "ar"},    {"Kineski", "zh"},     {"Japanski", "ja"},   {"Korejski", "ko"},
};
static const QHash<QString, QString> LANG_2_TO_3 = {
    {"sr", "srp"}, {"en", "eng"}, {"hr", "hrv"}, {"bs", "bos"}, {"sl", "slv"}, {"mk", "mac"},
    {"de", "ger"}, {"fr", "fre"}, {"es", "spa"}, {"it", "ita"}, {"pt", "por"}, {"ru", "rus"},
    {"pl", "pol"}, {"nl", "dut"}, {"ro", "rum"}, {"hu", "hun"}, {"cs", "cze"}, {"tr", "tur"},
    {"el", "gre"}, {"bg", "bul"}, {"ar", "ara"}, {"zh", "chi"}, {"ja", "jpn"}, {"ko", "kor"},
};
static const QHash<QString, QString> SUBDL_LANGS = {
    {"sr", "serbian"}, {"en", "english"}, {"hr", "croatian"}, {"bs", "bosnian"}, {"de", "german"},
    {"fr", "french"}, {"es", "spanish"}, {"it", "italian"}, {"pt", "portuguese"}, {"ru", "russian"},
    {"pl", "polish"}, {"nl", "dutch"}, {"ro", "romanian"}, {"hu", "hungarian"}, {"cs", "czech"}, {"tr", "turkish"},
};
static const QHash<QString, QString> TITLOVI_LANGS = {
    {"sr", "Srpski"}, {"en", "English"}, {"hr", "Hrvatski"}, {"bs", "Bosanski"}, {"sl", "Slovenski"}, {"mk", "Makedonski"},
};

static QString langName(const QString &code)
{
    for (const auto &[name, c] : LANGUAGES)
        if (c == code)
            return name;
    return code;
}

// JSON broj ili string ("8.5") → double
static double num(const QJsonValue &v) { return v.isString() ? v.toString().toDouble() : v.toDouble(); }

QList<QPair<QString, QString>> SubtitleSearch::languages() { return LANGUAGES; }

SubtitleSearch::SubtitleSearch(const Config &config, QObject *parent) : QObject(parent), m_config(config) {}

QString SubtitleSearch::cfg(const char *key) const
{
    return m_config.get(QString("plugins.subtitle_search.") + key, "").toString().trimmed();
}

bool SubtitleSearch::enabled(const char *provider, bool def) const
{
    return m_config.get(QString("plugins.subtitle_search.providers.") + provider, def).toBool();
}

QString SubtitleSearch::providerSummary() const
{
    auto part = [](const QString &name, bool on, bool ready, const QString &missing) {
        return !on ? "○ " + name + " (isklj.)" : ready ? "✓ " + name : "⚠ " + name + " (" + missing + ")";
    };
    return "Provajderi:  " + QStringList{
        part("OpenSubtitles", enabled("opensubtitles", true), !cfg("api_key").isEmpty(), "nema API key"),
        part("OS.org", enabled("opensubtitles_org", true), true, ""),
        part("Podnapisi", enabled("podnapisi", true), true, ""),
        part("Subdl", enabled("subdl", false), !cfg("subdl_api_key").isEmpty(), "nema API key"),
        part("Titlovi.com", enabled("titlovi", false), !cfg("titlovi_username").isEmpty(), "nema login"),
    }.join("   |   ");
}

// ═══════════════════════════════════════════
//  HTTP
// ═══════════════════════════════════════════

void SubtitleSearch::send(const QUrl &url, const Headers &headers, const QByteArray &verb, const QByteArray &body,
                          Done done, int retries)
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", USER_AGENT);
    req.setTransferTimeout(12000);
    for (const auto &[k, v] : headers)
        req.setRawHeader(k, v);
    if (url.host().endsWith("podnapisi.net")) {
        // Podnapisi server traži starije šifre koje OpenSSL 3 podrazumevano odbija
        QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
        ssl.setBackendConfigurationOption("CipherString", "DEFAULT@SECLEVEL=1");
        req.setSslConfiguration(ssl);
    }
    QNetworkReply *reply = m_net.sendCustomRequest(req, verb, body);
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool retryable = status >= 500 || status == 429 || (status == 0 && reply->error() != QNetworkReply::NoError);
        if (retryable && retries > 0) {
            qInfo().noquote() << QString("HTTP %1 za %2 — ponovo za 2 s").arg(status).arg(url.host());
            QTimer::singleShot(2000, this, [=, this] { send(url, headers, verb, body, done, retries - 1); });
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            qWarning().noquote() << QString("HTTP %1 za %2: %3").arg(status).arg(url.host(), reply->errorString());
            m_errors << QString("%1: %2").arg(url.host(), status ? QString("HTTP %1").arg(status) : reply->errorString());
        }
        done(reply->error() == QNetworkReply::NoError ? status : (status ? status : -1), reply->readAll());
    });
}

// ═══════════════════════════════════════════
//  PRETRAGA
// ═══════════════════════════════════════════

void SubtitleSearch::search(const QString &query, const QStringList &langs, const QString &filePath)
{
    const int gen = ++m_generation;
    m_results.clear();
    m_errors.clear();
    m_pending = 0;

    const QFileInfo fi(filePath);
    const QString hash = fi.isFile() ? openSubtitlesHash(filePath) : QString();
    const QString raw = query.isEmpty() ? fi.completeBaseName() : query;
    const QString clean = cleanSubtitleQuery(raw);
    const QString shortQ = seriesQuery(raw);
    if (clean.isEmpty()) {
        emit searchFinished({});
        return;
    }

    auto collect = [this, gen](const QString &name) -> Collect {
        ++m_pending;
        return [this, gen, name](const SubtitleResults &r) {
            if (gen != m_generation)
                return;   // zakasneli odgovor stare pretrage
            qInfo().noquote() << QString("%1: %2 rezultata").arg(name).arg(r.size());
            m_results += r;
            if (--m_pending > 0)
                return;
            // Deduplikacija + sortiranje: hash match, broj preuzimanja, ocena
            SubtitleResults unique;
            QSet<QString> seen;
            for (const SubtitleResult &s : std::as_const(m_results))
                if (!seen.contains(s.downloadUrl + "|" + s.language)) {
                    seen.insert(s.downloadUrl + "|" + s.language);
                    unique << s;
                }
            std::stable_sort(unique.begin(), unique.end(), [](const SubtitleResult &a, const SubtitleResult &b) {
                return std::tie(b.hashMatch, b.downloads, b.rating) < std::tie(a.hashMatch, a.downloads, a.rating);
            });
            emit searchFinished(unique);
        };
    };

    for (const QString &lang : langs) {
        if (enabled("opensubtitles", true) && !cfg("api_key").isEmpty())
            searchOsCom(clean, lang, hash, collect("OpenSubtitles.com"));
        if (enabled("opensubtitles_org", true))
            searchOsOrg(clean, lang, hash, fi.isFile() ? fi.size() : 0, collect("OpenSubtitles.org"));
        if (enabled("podnapisi", true)) {
            Collect done = collect("Podnapisi");
            podnapisiPage(clean, lang, 1, {}, [=, this](const SubtitleResults &r) {
                if (r.isEmpty() && !shortQ.isEmpty() && shortQ != clean)   // kraći upit kao rezerva
                    podnapisiPage(shortQ, lang, 1, {}, done);
                else
                    done(r);
            });
        }
        if (enabled("subdl", false) && !cfg("subdl_api_key").isEmpty())
            searchSubdl(clean, lang, collect("Subdl"));
        if (enabled("titlovi", false) && !cfg("titlovi_username").isEmpty())
            searchTitlovi(clean, lang, false, collect("Titlovi.com"));
    }

    if (m_pending == 0)
        emit searchFinished({});
}

SubtitleSearch::Headers SubtitleSearch::osComHeaders() const
{
    Headers h = {{"Api-Key", cfg("api_key").toUtf8()}, {"Content-Type", "application/json"}};
    if (!m_osToken.isEmpty())
        h.append({"Authorization", "Bearer " + m_osToken.toUtf8()});
    return h;
}

void SubtitleSearch::searchOsCom(const QString &q, const QString &lang, const QString &hash, Collect done)
{
    QUrl url(OS_API + "/subtitles");
    QUrlQuery query{{"query", q}, {"languages", lang}};
    if (!hash.isEmpty())
        query.addQueryItem("moviehash", hash);
    url.setQuery(query);
    send(url, osComHeaders(), "GET", {}, [=](int, const QByteArray &body) {
        SubtitleResults out;
        for (const QJsonValue &item : QJsonDocument::fromJson(body)["data"].toArray()) {
            const QJsonObject a = item["attributes"].toObject();
            const QJsonObject file = a["files"].toArray().first().toObject();
            if (file.isEmpty())
                continue;
            SubtitleResult r;
            r.title = a["release"].toString(q);
            r.language = a["language"].toString("en");
            r.languageName = langName(r.language);
            r.provider = "OpenSubtitles";
            r.fileId = QString::number(file["file_id"].toInteger());
            r.downloadUrl = r.fileId;
            r.filename = file["file_name"].toString();
            r.rating = num(a["ratings"]);
            r.downloads = a["download_count"].toInt();
            r.hashMatch = a["moviehash_match"].toBool();
            out << r;
        }
        done(out);
    });
}

void SubtitleSearch::searchOsOrg(const QString &q, const QString &lang, const QString &hash, qint64 size, Collect done)
{
    const QString lang3 = LANG_2_TO_3.value(lang, "eng");
    const Headers headers = {{"User-Agent", "TemporaryUserAgent"}};
    auto parse = [=](const QByteArray &body, bool hashMatch, int limit) {
        SubtitleResults out;
        for (const QJsonValue &v : QJsonDocument::fromJson(body).array()) {
            if (out.size() >= limit)
                break;
            const QJsonObject it = v.toObject();
            if (it["SubDownloadLink"].toString().isEmpty())
                continue;
            SubtitleResult r;
            r.language = LANG_2_TO_3.key(it["SubLanguageID"].toString(), "en");
            r.languageName = langName(r.language);
            r.title = it["MovieReleaseName"].toString();
            if (r.title.isEmpty())
                r.title = it["SubFileName"].toString();
            r.provider = "OpenSubtitles.org";
            r.downloadUrl = it["SubDownloadLink"].toString();
            r.filename = it["SubFileName"].toString();
            r.rating = num(it["SubRating"]);
            r.downloads = int(num(it["SubDownloadsCnt"]));
            r.format = it["SubFormat"].toString("srt");
            r.hashMatch = hashMatch;
            out << r;
        }
        return out;
    };
    auto byQuery = [=, this] {
        const QUrl url = QUrl::fromEncoded(QString("%1/query-%2/sublanguageid-%3")
                                               .arg(OS_ORG_API, QUrl::toPercentEncoding(q), lang3).toUtf8());
        send(url, headers, "GET", {}, [=](int, const QByteArray &body) { done(parse(body, false, 20)); });
    };
    if (hash.isEmpty() || size <= 0) {
        byQuery();
        return;
    }
    // Prvo hash (tačan fajl), pa naziv ako hash ne nađe ništa
    const QUrl url(QString("%1/moviebytesize-%2/moviehash-%3/sublanguageid-%4").arg(OS_ORG_API).arg(size).arg(hash, lang3));
    send(url, headers, "GET", {}, [=](int, const QByteArray &body) {
        const SubtitleResults r = parse(body, true, 15);
        if (r.isEmpty())
            byQuery();
        else
            done(r);
    });
}

void SubtitleSearch::podnapisiPage(const QString &q, const QString &lang, int page, SubtitleResults acc, Collect done)
{
    // Kao subliminal: serija → sezona/epizoda, film → godina
    QUrlQuery query{{"language", lang}};
    const auto ep = QRegularExpression(R"(\bS(\d{1,2})E(\d{1,3})\b)", QRegularExpression::CaseInsensitiveOption).match(q);
    const auto year = QRegularExpression(R"(\b(19\d{2}|20\d{2})\s*$)").match(q);
    if (ep.hasMatch()) {
        query.addQueryItem("keywords", q.left(ep.capturedStart()).trimmed());
        query.addQueryItem("seasons", QString::number(ep.captured(1).toInt()));
        query.addQueryItem("episodes", QString::number(ep.captured(2).toInt()));
        query.addQueryItem("movie_type", "tv-series");
        query.addQueryItem("movie_type", "mini-series");
    } else {
        query.addQueryItem("keywords", year.hasMatch() ? q.left(year.capturedStart()).trimmed() : q);
        if (year.hasMatch())
            query.addQueryItem("year", year.captured(1));
        query.addQueryItem("movie_type", "movie");
    }
    if (page > 1)
        query.addQueryItem("page", QString::number(page));
    QUrl url(PODNAPISI + "/search/advanced");
    url.setQuery(query);

    send(url, {{"Accept", "application/json"}}, "GET", {}, [=, this](int, const QByteArray &body) mutable {
        const QJsonObject data = QJsonDocument::fromJson(body).object();
        for (const QJsonValue &v : data["data"].toArray()) {
            const QJsonObject it = v.toObject();
            const QString id = it["id"].isString() ? it["id"].toString() : QString::number(it["id"].toInteger());
            if (id.isEmpty() || id == "0")
                continue;
            QStringList releases;
            for (const char *k : {"releases", "custom_releases"})
                for (const QJsonValue &rel : it[k].toArray())
                    releases << rel.toString();
            const QJsonObject stats = it["stats"].toObject();
            SubtitleResult r;
            r.language = it["language"].toString(lang).section('-', 0, 0).toLower();   // "sr-Latn" → "sr"
            r.languageName = langName(r.language);
            r.title = releases.isEmpty() ? it["movie"]["title"].toString(q) : releases.first();
            r.provider = "Podnapisi";
            r.downloadUrl = QString("%1/%2/download?container=zip").arg(PODNAPISI, id);
            r.filename = r.title + ".srt";
            r.rating = num(it.contains("rating") ? it["rating"] : stats["rating"]);
            r.downloads = int(num(it.contains("downloads") ? it["downloads"] : stats["downloads"]));
            acc << r;
        }
        if (page < 2 && page < data["all_pages"].toInt(1))
            podnapisiPage(q, lang, page + 1, acc, done);
        else
            done(acc);
    });
}

void SubtitleSearch::searchSubdl(const QString &q, const QString &lang, Collect done)
{
    QUrl url(SUBDL_API);
    QUrlQuery query{{"api_key", cfg("subdl_api_key")}, {"film_name", q}};
    if (SUBDL_LANGS.contains(lang))
        query.addQueryItem("languages", SUBDL_LANGS[lang]);
    url.setQuery(query);
    send(url, {}, "GET", {}, [=](int, const QByteArray &body) {
        SubtitleResults out;
        const QJsonObject data = QJsonDocument::fromJson(body).object();
        for (const QJsonValue &v : data["status"].toBool() ? data["subtitles"].toArray() : QJsonArray()) {
            const QJsonObject it = v.toObject();
            SubtitleResult r;
            const QString language = it["language"].toString("english").toLower();
            r.language = SUBDL_LANGS.key(language, "en");
            r.languageName = langName(r.language);
            r.title = it["release_name"].toString(q);
            r.provider = "Subdl";
            r.downloadUrl = it["url"].toString();
            if (!r.downloadUrl.isEmpty() && !r.downloadUrl.startsWith("http"))
                r.downloadUrl = "https://dl.subdl.com" + r.downloadUrl;
            r.filename = it["release_name"].toString("subtitle") + ".srt";
            r.rating = num(it["rating"]);
            r.downloads = int(num(it["download_count"]));
            out << r;
        }
        done(out);
    });
}

void SubtitleSearch::titloviLogin(std::function<void(bool)> done)
{
    if (!m_titloviToken.isEmpty()) {
        done(true);
        return;
    }
    QUrl url(TITLOVI_API + "/gettoken");
    url.setQuery(QUrlQuery{{"username", cfg("titlovi_username")}, {"password", cfg("titlovi_password")},
                           {"json", "true"}, {"returnStatusCode", "true"}});
    send(url, {}, "POST", {}, [=, this](int, const QByteArray &body) {
        const QJsonObject d = QJsonDocument::fromJson(body).object();
        m_titloviToken = d["Token"].toString();
        m_titloviUserId = d["UserId"].toInteger();
        if (m_titloviToken.isEmpty())
            qWarning() << "Titlovi.com login:" << d["Message"].toString("neuspešan");
        else
            qInfo() << "Titlovi.com: login uspešan (userid=" << m_titloviUserId << ")";
        done(!m_titloviToken.isEmpty());
    });
}

void SubtitleSearch::searchTitlovi(const QString &q, const QString &lang, bool retried, Collect done)
{
    titloviLogin([=, this](bool ok) {
        if (!ok) {
            done({});
            return;
        }
        QUrl url(TITLOVI_API + "/search");
        QUrlQuery query{{"token", m_titloviToken}, {"userid", QString::number(m_titloviUserId)}, {"query", q},
                        {"json", "true"}, {"returnStatusCode", "true"}};
        if (TITLOVI_LANGS.contains(lang))
            query.addQueryItem("lang", TITLOVI_LANGS[lang]);
        url.setQuery(query);
        send(url, {}, "GET", {}, [=, this](int status, const QByteArray &body) {
            if (status == 401 && !retried) {   // token istekao — novi login, jednom
                m_titloviToken.clear();
                searchTitlovi(q, lang, true, done);
                return;
            }
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            QJsonArray items = doc.isArray() ? doc.array() : doc["SubtitleResults"].toArray();
            for (const char *k : {"ExactMatch", "CloseMatch", "Popular"})
                for (const QJsonValue &v : doc[k].toArray())
                    items.append(v);
            SubtitleResults out;
            for (const QJsonValue &v : items) {
                if (out.size() >= 25)
                    break;
                const QJsonObject it = v.toObject();
                const QString id = it["Id"].isString() ? it["Id"].toString() : QString::number(it["Id"].toInteger());
                QStringList parts;
                if (!it["Title"].toString().isEmpty())
                    parts << it["Title"].toString();
                if (!it["Year"].toVariant().toString().isEmpty() && it["Year"].toVariant().toInt() != 0)
                    parts << "(" + it["Year"].toVariant().toString() + ")";
                if (!it["Release"].toString().isEmpty())
                    parts << it["Release"].toString();
                if (parts.isEmpty() || id.isEmpty() || id == "0")
                    continue;
                SubtitleResult r;
                r.title = parts.join(' ');
                const QString lname = it["Lang"].toString();
                r.language = TITLOVI_LANGS.key(lname, "sr");
                r.languageName = lname.isEmpty() ? langName(r.language) : lname;
                r.provider = "Titlovi.com";
                r.downloadUrl = it["DownloadUrl"].toString(it["Link"].toString());
                if (r.downloadUrl.isEmpty())
                    r.downloadUrl = "https://titlovi.com/downloads/default.ashx?type=1&mediaid=" + id;
                r.filename = r.title + ".srt";
                r.rating = num(it["Rating"]);
                r.downloads = int(num(it["DownloadCount"]));
                out << r;
            }
            done(out);
        });
    });
}

// ═══════════════════════════════════════════
//  PREUZIMANJE
// ═══════════════════════════════════════════

void SubtitleSearch::download(const SubtitleResult &r, const QString &destDir)
{
    QDir().mkpath(destDir);
    if (r.provider != "OpenSubtitles") {
        Headers headers;
        if (r.provider == "Titlovi.com")
            headers = {{"Referer", "https://www.titlovi.com"}};
        fetchAndSave(r, destDir, r.downloadUrl, headers);
        return;
    }

    // OpenSubtitles.com: (login) → POST /download → privremeni link → fajl
    auto requestLink = [=, this] {
        const QByteArray body = QJsonDocument(QJsonObject{{"file_id", r.fileId.toLongLong()}}).toJson();
        send(QUrl(OS_API + "/download"), osComHeaders(), "POST", body, [=, this](int, const QByteArray &resp) {
            const QJsonObject d = QJsonDocument::fromJson(resp).object();
            const QString link = d["link"].toString();
            if (link.isEmpty()) {
                emit downloadFinished(false, QString("OpenSubtitles: %1 (preostalo: %2/dan)")
                                                 .arg(d["message"].toString("nema download linka"),
                                                      d["remaining"].toVariant().toString()));
                return;
            }
            fetchAndSave(r, destDir, link, {});
        });
    };
    const QString user = cfg("os_username"), pass = cfg("os_password");
    if (user.isEmpty() || pass.isEmpty() || !m_osToken.isEmpty()) {
        requestLink();
        return;
    }
    const QByteArray login = QJsonDocument(QJsonObject{{"username", user}, {"password", pass}}).toJson();
    send(QUrl(OS_API + "/login"), osComHeaders(), "POST", login, [=, this](int, const QByteArray &resp) {
        m_osToken = QJsonDocument::fromJson(resp)["token"].toString();
        qInfo() << "OpenSubtitles.com login:" << (m_osToken.isEmpty() ? "neuspešan" : "uspešan");
        requestLink();
    });
}

void SubtitleSearch::fetchAndSave(const SubtitleResult &r, const QString &destDir, const QString &url, const Headers &headers)
{
    send(QUrl(url), headers, "GET", {}, [=, this](int status, const QByteArray &content) {
        if (status < 200 || status >= 300 || content.isEmpty()) {
            emit downloadFinished(false, QString("Neuspelo preuzimanje titla (HTTP %1)").arg(status));
            return;
        }
        // Server ponekad vrati HTML stranicu (limit, prijava, captcha) sa HTTP 200
        const QByteArray head = content.left(512).trimmed().toLower();
        if (head.startsWith("<!doctype html") || head.startsWith("<html") || head.contains("<html")) {
            emit downloadFinished(false, QString("%1 je vratio web stranicu umesto titla "
                                                 "(verovatno dnevni limit ili je potrebna prijava). Probaj drugi rezultat.")
                                             .arg(QUrl(url).host()));
            return;
        }
        // gzip (OS.org) / zip (Podnapisi, Subdl, Titlovi) / sirov fajl
        QString name = r.filename.isEmpty() ? QString("subtitle_%1.srt").arg(r.language) : r.filename;
        QByteArray data = gunzip(content);
        if (!data.isEmpty()) {
            if (name.endsWith(".gz"))
                name.chop(3);
        } else if (content.startsWith("PK")) {
            data = firstSubtitleFromZip(content, &name);
            if (data.isEmpty()) {
                emit downloadFinished(false, "Arhiva ne sadrži titl (.srt/.ass/.ssa/.sub/.vtt)");
                return;
            }
        } else {
            data = content;
        }
        const QString path = destDir + "/" + safeFileName(name);
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
            emit downloadFinished(false, "Ne mogu da sačuvam titl: " + f.errorString());
            return;
        }
        qInfo() << "Titl preuzet:" << path;
        emit downloadFinished(true, path);
    });
}
