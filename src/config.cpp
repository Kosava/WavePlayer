#include <QProcess>
#include <QUuid>
#include "profilejson.h"
#include "config.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

static const int MAX_RECENT_FILES = 20;

// Podrazumevane vrednosti — koriste se ako nema config fajla
static const char *DEFAULTS_JSON = R"({
  "window": {"width": 1280, "height": 720, "x": 100, "y": 100, "maximized": false},
  "audio": {"volume": 100, "muted": false},
  "playback": {"speed": 1.0, "resume_playback": true},
  "ui": {"playlist_visible": false, "playlist_width": 320, "auto_hide_delay_ms": 3000,
         "show_osd": true, "theme": "midnight_red", "osd_theme": "minimal"},
  "engine": {"backend": "mpv", "hardware_decoding": "auto", "vo": "gpu"},
  "subtitles": {
    "auto_load": "exact", "preferred_lang": "sr", "fallback_lang": "en", "auto_select": true,
    "encoding": "Auto-detect", "fix_timing": false,
    "font_family": "Arial", "font_size": 46, "bold": true, "italic": false,
    "color": "#FFFFFF", "border_color": "#000000", "border_size": 3.0,
    "shadow_color": "#000000", "shadow_offset": 1.0,
    "bg_enabled": false, "bg_opacity": "80", "bg_padding": 8,
    "position": 98, "margin_v": 20, "margin_h": 25, "alignment": "bottom_center",
    "scale_with_window": true, "justify": "center",
    "delay": 0.0, "speed": 1.0, "fps_override": "Auto",
    "ass_override": "no", "ass_hinting": "none", "ass_shaping": "complex",
    "vsfilter_compat": true, "ass_force_margins": false, "stretch_ass": false,
    "secondary_enabled": false, "secondary_lang": "en", "blend": "no",
    "clear_on_seek": true, "gray": false, "filter_sdh": false, "filter_regex": ""
  },
  "last_session": {"file": "", "position": 0.0, "playlist": []},
  "recent_files": [],
  "torrent": {
    "download_dir": "", "buffer_mb": 70, "max_download_kbps": 0, "max_upload_kbps": 0,
    "port_min": 6881, "port_max": 6891, "seed_after_download": false, "seed_ratio": 1.0,
    "dht_enabled": true, "encryption": 1, "connections_limit": 200,
    "preallocate": false, "delete_on_close": false
  },
  "plugins": {"enabled": true, "auto_update": false, "directory": "", "installed": {}}
})";

static void deepMerge(QJsonObject &base, const QJsonObject &over)
{
    for (auto it = over.begin(); it != over.end(); ++it) {
        if (base.value(it.key()).isObject() && it.value().isObject()) {
            QJsonObject child = base.value(it.key()).toObject();
            deepMerge(child, it.value().toObject());
            base[it.key()] = child;
        } else {
            base[it.key()] = it.value();
        }
    }
}

static void setPath(QJsonObject &obj, QStringList keys, const QJsonValue &value)
{
    const QString k = keys.takeFirst();
    if (keys.isEmpty()) {
        obj[k] = value;
        return;
    }
    QJsonObject child = obj.value(k).toObject();
    setPath(child, keys, value);
    obj[k] = child;
}

QString Config::configDir()
{
    // XDG_CONFIG_HOME ili ~/.config
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/WavePlayer";
}

Config::Config() : Config(configDir() + "/config.json") {}

Config Config::defaultsOnly() { return Config(QString()); }

Config::Config(const QString &path) : m_path(path) { load(); }

static const QStringList secrets = {
    "plugins.subtitle_search.os_password", "plugins.subtitle_search.titlovi_password",
    "plugins.subtitle_search.api_key", "plugins.subtitle_search.subdl_api_key", "plugins.tmdb.api_key"
};

// Ako je privezak zaključan, sistem traži lozinku i čeka se korisnik.
static const int SECRET_TIMEOUT_MS = 30000;

// unavailable: privezak ne odgovara ili je korisnik odbio, pa ne vredi pitati ponovo.
static QString secretTool(const QString &action, const QString &id, const QString &value = {}, bool *unavailable = nullptr)
{
    if (unavailable) *unavailable = false;
    QProcess process;
    QStringList args{action};
    if (action == "store") args << "--label=WavePlayer";
    args << "application" << "WavePlayer" << "id" << id;
    process.start(Config::secretProgram,args);
    if (!process.waitForStarted(1000)) {
        if (unavailable) *unavailable = true;
        return {};
    }
    if (action == "store") process.write(value.toUtf8());
    process.closeWriteChannel();
    const bool finished = process.waitForFinished(SECRET_TIMEOUT_MS);
    if (!finished || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        // Nepostojeća stavka daje samo izlazni kod, bez poruke.
        if (unavailable) *unavailable = !finished || !process.readAllStandardError().trimmed().isEmpty();
        return {};
    }
    if (action != "lookup") return "ok";
    auto bytes = process.readAllStandardOutput();
    if (bytes.endsWith('\n')) bytes.chop(1);
    return QString::fromUtf8(bytes);
}

bool Config::save() const
{
    if (m_path.isEmpty()) return false;
    auto local = m_data;
    bool complete = true, unavailable = false;
    QStringList obsolete;
    auto refs = m_refs;
    auto saved = m_saved;
    for (const auto &key : secrets) {
        const auto value = this->value(key).toString();   // nepročitana tajna ostaje u privesku
        const auto old = refs.value(key);
        if (value != saved.value(key) || (value.isEmpty() && m_original.value(key).isString() && !m_original.value(key).toString().isEmpty())) {
            QString id;
            if (!value.isEmpty()) {
                id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                if (unavailable || m_failed.value(key) == value || secretTool("store",id,value,&unavailable).isEmpty()
                    || secretTool("lookup",id,{},&unavailable) != value) {
                    complete = false;
                    m_failed[key] = value;
                    setPath(local,key.split('.'),m_original.value(key));
                    continue;
                }
            }
            m_failed.remove(key);
            if (!old.isEmpty()) obsolete << old;
            saved[key] = value;
            refs[key] = id;
        }
        if (!refs.value(key).isEmpty())
            setPath(local,key.split('.'),QJsonObject{{"keyring",refs.value(key)}});
    }
    if (!Profile::save(m_path,m_base,local,[](QJsonObject &obj) {
        auto files = obj.value("recent_files").toVariant().toStringList();
        files.removeIf([](const QString &p){return p.contains("://") || p.startsWith("magnet:");});
        obj["recent_files"] = QJsonArray::fromStringList(files);
    })) return false;
    m_saved = saved;
    m_refs = refs;
    for (const auto &key : secrets)
        if (saved.value(key) == value(key).toString())
            m_original[key] = refs.value(key).isEmpty() ? QJsonValue("") : QJsonValue(QJsonObject{{"keyring",refs.value(key)}});
    for (const auto &id : obsolete) secretTool("clear",id);
    if (!complete) qWarning() << "Sistemski privezak nije dostupan. Novi ključevi važe samo u ovoj sesiji.";
    return complete;
}

void Config::load()
{
    m_data = QJsonDocument::fromJson(DEFAULTS_JSON).object();
    if (m_path.isEmpty())
        return;

    Profile::protect(m_path);
    QFile f(m_path);
    if (f.open(QIODevice::ReadOnly)) {
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (doc.isObject()) {
            deepMerge(m_data, doc.object());
            qInfo() << "Konfiguracija učitana:" << m_path;
        } else {
            qWarning() << "Greška pri učitavanju config-a:" << err.errorString() << "— koristim podrazumevane vrednosti";
        }
    } else {
        qInfo() << "Config fajl ne postoji, koristim default vrednosti";
    }

    m_base = m_data;
    bool migrate = false;
    for (const auto &key : secrets) {
        const auto raw = get(key);
        m_original[key] = QJsonValue::fromVariant(raw);
        const auto id = raw.toMap().value("keyring").toString();
        if (!id.isEmpty()) {
            m_refs[key] = id;
            m_saved[key] = "";
            set(key,"");
            m_locked << key;   // čita se tek kad zatreba, da pokretanje ne čeka privezak
        } else if (!raw.toString().isEmpty()) migrate = true;
    }
    auto files = recentFiles();
    if (files.removeIf([](const QString &p){return p.contains("://") || p.startsWith("magnet:");})) {
        set("recent_files",files);
        migrate = true;
    }
    if (migrate) save();
    // v1.5: seeding posle preuzimanja je podrazumevano ISKLJUČEN (jednokratna migracija)
    if (!get("torrent.seeding_policy_v2", false).toBool()) {
        set("torrent.seed_after_download", false);
        set("torrent.seeding_policy_v2", true);
    }
}

void Config::loadSecret(const QString &key) const
{
    m_locked.removeAll(key);
    bool unavailable = false;
    const QString secret = secretTool("lookup", m_refs.value(key), {}, &unavailable);
    if (unavailable) {
        qWarning() << "Sistemski privezak nije dostupan. Sačuvani ključevi se ne koriste do ponovnog pokretanja.";
        m_locked.clear();
    }
    m_saved[key] = secret;
    setPath(m_data, key.split('.'), secret);
}

QVariant Config::get(const QString &key, const QVariant &def) const
{
    if (m_locked.contains(key))
        loadSecret(key);
    return value(key, def);
}

QVariant Config::value(const QString &key, const QVariant &def) const
{
    QJsonValue v = m_data;
    for (const QString &k : key.split('.')) {
        if (!v.isObject() || !v.toObject().contains(k))
            return def;
        v = v.toObject().value(k);
    }
    return v.toVariant();
}

void Config::set(const QString &key, const QVariant &value)
{
    m_failed.remove(key);
    m_locked.removeAll(key);
    setPath(m_data, key.split('.'), QJsonValue::fromVariant(value));
}

QStringList Config::recentFiles() const
{
    return get("recent_files").toStringList();
}

void Config::addRecentFile(const QString &path)
{
    if (path.contains("://") || path.startsWith("magnet:")) return;
    QStringList recent = recentFiles();
    recent.removeAll(path);
    recent.prepend(path);
    set("recent_files", recent.mid(0, MAX_RECENT_FILES));
}

void Config::clearRecentFiles()
{
    set("recent_files", QStringList());
}
