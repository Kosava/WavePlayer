#include "subtitlesearch.h"
#include "i18n.h"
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

static const qint64 MAX_RESPONSE = 20 * 1024 * 1024;   // arhiva sa titlovima nikad nije ovolika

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
            return tx(name);
    return code;
}

// JSON broj ili string ("8.5") → double
static double num(const QJsonValue &v) { return v.isString() ? v.toString().toDouble() : v.toDouble(); }

QList<QPair<QString, QString>> SubtitleSearch::languages()
{
    auto list = LANGUAGES;   // srpski nazivi; prevode se tek ovde, kad je jezik interfejsa poznat
    for (auto &[name, code] : list)
        name = tx(name);
    return list;
}

SubtitleSearch::SubtitleSearch(const Config &config, QObject *parent) : QObject(parent), m_config(config) {}

QString SubtitleSearch::cfg(const char *key) const
{
    const QString value = m_config.get(QString("plugins.subtitle_search.") + key, "").toString();
    return QByteArray(key).endsWith("_password") ? value : value.trimmed();
}

bool SubtitleSearch::enabled(const char *provider, bool def) const
{
    return m_config.get(QString("plugins.subtitle_search.providers.") + provider, def).toBool();
}

QString SubtitleSearch::providerSummary() const
{
    auto part = [](const QString &name, bool on, bool ready, const QString &missing) {
        return !on ? "○ " + name + tx(" (isklj.)") : ready ? "✓ " + name : "⚠ " + name + " (" + missing + ")";
    };
    return tx("Provajderi:  ") + QStringList{
        part("OpenSubtitles", enabled("opensubtitles", true), !cfg("api_key").isEmpty(), tx("nema API key")),
        part("OS.org", enabled("legacy_os_org", false), false, tx("stari API")),
        part("Podnapisi", enabled("podnapisi", true), true, ""),
        part("Subdl", enabled("subdl", false), !cfg("subdl_api_key").isEmpty(), tx("nema API key")),
        part("Titlovi.com", enabled("titlovi", false), !cfg("titlovi_username").isEmpty() && !cfg("titlovi_password").isEmpty(), tx("nedostaje nalog")),
    }.join("   |   ");
}

// ═══════════════════════════════════════════
//  HTTP
// ═══════════════════════════════════════════

void SubtitleSearch::send(const QUrl &url, const Headers &headers, const QByteArray &verb, const QByteArray &body,
                          Done done, int retries)
{
    const int gen = m_generation;
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", USER_AGENT);
    req.setTransferTimeout(8500);
    for (const auto &[k, v] : headers)
        req.setRawHeader(k, v);
    if (url.host() == "www.podnapisi.net") {
        // Podnapisi server traži starije šifre koje OpenSSL 3 podrazumevano odbija
        QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
        ssl.setBackendConfigurationOption("CipherString", "DEFAULT@SECLEVEL=1");
        req.setSslConfiguration(ssl);
    }
    QNetworkReply *reply = verb == "GET" ? m_net.get(req) : m_net.post(req, body);
    auto limit = [reply](qint64 size) {
        if (size > MAX_RESPONSE && !reply->property("tooLarge").toBool()) {
            reply->setProperty("tooLarge", true);
            reply->abort();
        }
    };
    connect(reply, &QNetworkReply::downloadProgress, reply, [limit](qint64, qint64 total) { limit(total); });
    connect(reply, &QNetworkReply::readyRead, reply, [limit, reply] { limit(reply->bytesAvailable()); });
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        reply->deleteLater();
        if (gen != m_generation) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool retryable = status >= 500 || status == 429 || (status == 0 && reply->error() != QNetworkReply::NoError);
        if (verb == "GET" && retryable && retries > 0 && status != 429) {
            qInfo().noquote() << QString("HTTP %1 za %2 — ponovo za 2 s").arg(status).arg(url.host());
            QTimer::singleShot(2000, this, [=, this] { if (gen == m_generation) send(url, headers, verb, body, done, retries - 1); });
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            qWarning().noquote() << QString("HTTP %1 za %2: %3").arg(status).arg(url.host(), QString("mrežna greška %1").arg(int(reply->error())));
            QString problem = status ? QString("HTTP %1").arg(status) : tx("veza nije uspostavljena");
            if (reply->error() == QNetworkReply::HostNotFoundError) problem = tx("DNS ne može da pronađe server");
            if (reply->error() == QNetworkReply::SslHandshakeFailedError) problem = tx("nije uspostavljena TLS veza");
            if (reply->error() == QNetworkReply::TimeoutError || reply->error() == QNetworkReply::OperationCanceledError)
                problem = tx("isteklo vreme za odgovor");
            if (reply->property("tooLarge").toBool()) problem = tx("odgovor je veći od 20 MB");
            if (status == 429) problem = tx("previše zahteva, pokušaj kasnije");
            if (!(url.host() == "kodi.titlovi.com" && status == 401))
                m_errors << url.host() + ": " + problem;
        }
        // Prekinut odgovor ima HTTP 200, ali nepotpun sadržaj, pa ne sme da prođe kao uspeh.
        // Brz odgovor može da stigne ceo pre nego što se ograničenje proveri.
        const bool ok = reply->error() == QNetworkReply::NoError && reply->bytesAvailable() <= MAX_RESPONSE;
        done(ok || status >= 300 ? status : -1, reply->readAll());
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
    m_summary.clear();
    m_pending = 0;

    const QFileInfo fi(filePath);
    const QString hash = fi.isFile() ? openSubtitlesHash(filePath) : QString();
    const QString raw = query.isEmpty() ? fi.completeBaseName() : query;
    const QString clean = cleanSubtitleQuery(raw);
    QString shortQ = clean;
    shortQ.remove(QRegularExpression(R"(\s+(?:19|20)\d{2}$)"));
    if (clean.isEmpty()) {
        m_errors << tx("Upiši naziv filma ili serije bez oznaka kvaliteta.");
        emit searchFinished({});
        return;
    }

    // Exact sidecars, including Film.sr.srt and Film.sr.forced.ass.
    if (fi.isFile() && clean.compare(cleanSubtitleQuery(fi.completeBaseName()), Qt::CaseInsensitive) == 0) {
        const QString prefix = fi.completeBaseName() + ".";
        for (const auto &file : fi.dir().entryInfoList(QDir::Readable | QDir::Files, QDir::Name)) {
            const QString ext = file.suffix().toLower();
            if (!QStringList{"srt","vtt","ass","ssa","sub"}.contains(ext)
                || !file.fileName().startsWith(prefix, Qt::CaseInsensitive)) continue;
            const auto suffix = file.completeBaseName().mid(prefix.size()).section('.',0,0).toLower();
            const auto lang = LANG_2_TO_3.key(suffix, suffix);
            if (LANG_2_TO_3.contains(lang) && !langs.contains(lang)) continue;
            SubtitleResult r;
            r.localPath = r.downloadUrl = file.absoluteFilePath();
            r.provider = "Lokalno";
            r.title = r.filename = file.fileName();
            r.format = ext;
            r.language = lang;
            r.languageName = LANG_2_TO_3.contains(lang) ? langName(lang) : "—";
            m_results << r;
        }
        if (!m_results.isEmpty()) emit partialResults(m_results);
    }

    auto collect = [this, gen](const QString &name) -> Collect {
        ++m_pending;
        return [this, gen, name](const SubtitleResults &r) {
            if (gen != m_generation)
                return;   // zakasneli odgovor stare pretrage
            qInfo().noquote() << QString("%1: %2 rezultata").arg(name).arg(r.size());
            m_summary << QString("%1 (%2)").arg(name).arg(r.size());
            m_results += r;
            --m_pending;
            if (m_pending > 0 && r.isEmpty()) return;
            // Deduplikacija + sortiranje: hash match, broj preuzimanja, ocena
            SubtitleResults unique;
            QSet<QString> seen;
            for (const SubtitleResult &s : std::as_const(m_results))
                if (!s.downloadUrl.isEmpty() && !seen.contains(s.downloadUrl + "|" + s.language)) {
                    seen.insert(s.downloadUrl + "|" + s.language);
                    unique << s;
                }
            std::stable_sort(unique.begin(), unique.end(), [](const SubtitleResult &a, const SubtitleResult &b) {
                if (a.localPath.isEmpty() != b.localPath.isEmpty()) return !a.localPath.isEmpty();
                return std::tie(b.hashMatch, b.downloads, b.rating) < std::tie(a.hashMatch, a.downloads, a.rating);
            });
            if (m_pending == 0) emit searchFinished(unique);
            else emit partialResults(unique);
        };
    };

    for (const QString &lang : langs) {
        if (enabled("opensubtitles", true) && !cfg("api_key").isEmpty())
            searchOsCom(clean, lang, hash, collect("OS.com " + lang));
        if (enabled("legacy_os_org", false))
            searchOsOrg(clean, lang, hash, fi.isFile() ? fi.size() : 0, collect("OS.org " + lang));
        if (enabled("podnapisi", true)) {
            const QStringList variants = lang == "sr" ? QStringList{"sr-Latn","sr"} : QStringList{lang};
            for (const auto &variant : variants) {
                Collect done = collect("Podnapisi " + variant);
                podnapisiPage(clean, variant, 1, {}, [=, this](const SubtitleResults &r) {
                    if (gen != m_generation) return;
                    if (r.isEmpty() && !shortQ.isEmpty() && shortQ != clean)
                        podnapisiPage(shortQ, variant, 1, {}, done);
                    else done(r);
                });
            }
        }
        if (enabled("subdl", false) && !cfg("subdl_api_key").isEmpty())
            searchSubdl(clean, lang, collect("Subdl " + lang));
    }
    if (enabled("titlovi", false)) {
        QStringList supported;
        for (const auto &lang : langs)
            if (TITLOVI_LANGS.contains(lang)) supported << lang;
        if (cfg("titlovi_username").isEmpty() || cfg("titlovi_password").isEmpty())
            m_errors << tx("Titlovi.com: u Dodacima unesi korisničko ime i lozinku.");
        else if (supported.isEmpty())
            m_errors << tx("Titlovi.com: izabrani jezik nije podržan.");
        else
            searchTitlovi(clean, supported, false, collect("Titlovi.com"));
    }

    if (m_pending == 0) {
        if (m_results.isEmpty() && m_errors.isEmpty()) m_errors << tx("Uključi Podnapisi ili podesi nalog u Dodacima.");
        emit searchFinished(m_results);
    }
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

    send(url, {{"Accept", "application/json"}}, "GET", {}, [=, this](int status, const QByteArray &body) mutable {
        const QJsonObject data = QJsonDocument::fromJson(body).object();
        if (status != 200 || !data["data"].isArray()) {
            if (status == 200) m_errors << tx("Podnapisi: odgovor nije lista titlova.");
            done(acc);
            return;
        }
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
    // Encode the literal '+' and '%' as data, including in passwords and tokens.
    auto encoded = [](const QString &v) { return QString::fromLatin1(QUrl::toPercentEncoding(v)); };
    url.setQuery("username=" + encoded(cfg("titlovi_username")) + "&password=" + encoded(cfg("titlovi_password"))
                 + "&json=true&returnStatusCode=true", QUrl::StrictMode);
    send(url, {}, "POST", {}, [=, this](int status, const QByteArray &body) {
        const auto d = QJsonDocument::fromJson(body).object();
        m_titloviToken = d["Token"].toString();
        m_titloviUserId = d["UserId"].toVariant().toLongLong();
        const bool ok = status == 200 && !m_titloviToken.isEmpty() && m_titloviUserId > 0;
        if (!ok) {
            m_titloviToken.clear();
            if (status == 401 || status == 403)
                m_errors << tx("Titlovi.com: prijava odbijena. Proveri nalog u Dodacima.");
            else if (status == 200)
                m_errors << tx("Titlovi.com: prijava nije potvrđena. Proveri korisničko ime i lozinku.");
        }
        done(ok);
    });
}

void SubtitleSearch::searchTitlovi(const QString &q, const QStringList &languages, bool retried, Collect done,
                                   int page, SubtitleResults acc)
{
    titloviLogin([=, this](bool ok) {
        if (!ok) {
            done(acc);
            return;
        }
        const auto ep = QRegularExpression(R"(\bS(\d{1,2})E(\d{1,3})\b)", QRegularExpression::CaseInsensitiveOption).match(q);
        const auto year = QRegularExpression(R"(\s+((?:19|20)\d{2})$)").match(q);
        QString title = q;
        if (ep.hasMatch()) title = q.left(ep.capturedStart()).trimmed();
        else if (year.hasMatch()) title = q.left(year.capturedStart()).trimmed();
        QStringList names;
        for (const auto &code : languages) names << TITLOVI_LANGS.value(code);
        QUrl url(TITLOVI_API + "/search");
        QUrlQuery query{{"token", QString::fromLatin1(QUrl::toPercentEncoding(m_titloviToken))},
                        {"userid", QString::number(m_titloviUserId)}, {"query", title},
                        {"lang", names.join('|')}, {"json", "true"}, {"returnStatusCode", "true"}};
        if (ep.hasMatch()) query.addQueryItem("season", QString::number(ep.captured(1).toInt()));
        if (page > 1) query.addQueryItem("pg", QString::number(page));
        url.setQuery(query);
        send(url, {}, "GET", {}, [=, this](int status, const QByteArray &body) {
            if (status == 401 && !retried) {
                m_titloviToken.clear();
                searchTitlovi(q, languages, true, done, page, acc);
                return;
            }
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            if (status != 200 || (!doc.isArray() && !doc.object().contains("SubtitleResults")
                && !doc["ExactMatch"].isArray() && !doc["CloseMatch"].isArray() && !doc["Popular"].isArray())) {
                if (status == 200 || status == 401)
                    m_errors << tx("Titlovi.com: server nije vratio očekivanu listu titlova. Proveri prijavu.");
                done(acc);
                return;
            }
            QJsonArray items = doc.isArray() ? doc.array() : doc["SubtitleResults"].toArray();
            for (const char *k : {"ExactMatch", "CloseMatch", "Popular"})
                for (const QJsonValue &v : doc[k].toArray())
                    items.append(v);
            SubtitleResults out = acc;
            for (const QJsonValue &v : items) {
                if (out.size() >= 25)
                    break;
                const QJsonObject it = v.toObject();
                if (ep.hasMatch() && ((it.contains("Season") && num(it["Season"]) != ep.captured(1).toInt())
                    || (it.contains("Episode") && num(it["Episode"]) != ep.captured(2).toInt()))) continue;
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
                r.language = lname == "Cirilica" ? "sr" : TITLOVI_LANGS.key(lname, lname.isEmpty() ? languages.first() : "");
                if (!languages.contains(r.language)) continue;
                r.languageName = lname.isEmpty() ? langName(r.language) : lname;
                r.provider = "Titlovi.com";
                r.downloadUrl = it["DownloadUrl"].toString();
                if (r.downloadUrl.isEmpty()) r.downloadUrl = it["Link"].toString();
                if (r.downloadUrl.startsWith('/'))
                    r.downloadUrl = QUrl("https://titlovi.com/").resolved(QUrl(r.downloadUrl)).toString();
                if (r.downloadUrl.isEmpty())
                    r.downloadUrl = "https://titlovi.com/downloads/default.ashx?type=1&mediaid=" + id;
                r.filename = r.title + ".srt";
                r.rating = num(it["Rating"]);
                r.downloads = int(num(it["DownloadCount"]));
                out << r;
            }
            if (page < 3 && page < num(doc["PagesAvailable"]) && out.size() < 25)
                searchTitlovi(q, languages, retried, done, page + 1, out);
            else
                done(out);
        });
    });
}

// ═══════════════════════════════════════════
//  PREUZIMANJE
// ═══════════════════════════════════════════

void SubtitleSearch::download(const SubtitleResult &r, const QString &destDir)
{
    if (!r.localPath.isEmpty()) {
        bool ok = QFileInfo(r.localPath).isReadable();
        emit downloadFinished(ok, ok ? r.localPath : tx("Titl više nije dostupan."));
        return;
    }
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
                emit downloadFinished(false, tx("OpenSubtitles: %1 (preostalo: %2/dan)")
                                                 .arg(d["message"].toString(tx("nema download linka")),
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
            emit downloadFinished(false, status < 0 ? tx("Titl nije preuzet: veza je prekinuta ili je fajl veći od 20 MB.")
                                                    : tx("Neuspelo preuzimanje titla (HTTP %1)").arg(status));
            return;
        }
        // Server ponekad vrati HTML stranicu (limit, prijava, captcha) sa HTTP 200
        const QByteArray head = content.left(512).trimmed().toLower();
        if (head.startsWith("<!doctype html") || head.startsWith("<html") || head.contains("<html")) {
            emit downloadFinished(false, tx("%1 je vratio web stranicu umesto titla "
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
            QString archiveName;
            data = firstSubtitleFromZip(content, &archiveName, name, r.language, chooseSubtitle);
            name = QFileInfo(name).completeBaseName() + "." + QFileInfo(archiveName).suffix();
            if (data.isEmpty()) {
                emit downloadFinished(false, tx("Nije izabran odgovarajući titl iz arhive."));
                return;
            }
        } else {
            data = content;
        }
        if (data.isEmpty() || data.startsWith(QByteArray::fromHex("1f8b"))
            || data.trimmed().startsWith("{\"") || data.left(512).toLower().contains("<html")) {
            emit downloadFinished(false, tx("Provajder nije poslao ispravan titl."));
            return;
        }
        const QFileInfo target(destDir + "/" + safeFileName(name));
        QString path = target.absoluteFilePath();
        for (int i = 2; QFileInfo::exists(path); ++i)
            path = target.absolutePath() + "/" + target.completeBaseName() + "." + QString::number(i) + "." + target.suffix();
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
            emit downloadFinished(false, tx("Ne mogu da sačuvam titl: ") + f.errorString());
            return;
        }
        qInfo() << "Titl preuzet:" << path;
        emit downloadFinished(true, path);
    });
}
