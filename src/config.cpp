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

void Config::load()
{
    m_data = QJsonDocument::fromJson(DEFAULTS_JSON).object();
    if (m_path.isEmpty())
        return;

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

    // v1.5: seeding posle preuzimanja je podrazumevano ISKLJUČEN (jednokratna migracija)
    if (!get("torrent.seeding_policy_v2", false).toBool()) {
        set("torrent.seed_after_download", false);
        set("torrent.seeding_policy_v2", true);
    }
}

void Config::save() const
{
    if (m_path.isEmpty())
        return;
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning() << "Greška pri čuvanju config-a:" << f.errorString();
        return;
    }
    f.write(QJsonDocument(m_data).toJson(QJsonDocument::Indented));
    if (!f.commit())
        qWarning() << "Greška pri čuvanju config-a:" << f.errorString();
}

QVariant Config::get(const QString &key, const QVariant &def) const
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
    setPath(m_data, key.split('.'), QJsonValue::fromVariant(value));
}

QStringList Config::recentFiles() const
{
    return get("recent_files").toStringList();
}

void Config::addRecentFile(const QString &path)
{
    QStringList recent = recentFiles();
    recent.removeAll(path);
    recent.prepend(path);
    set("recent_files", recent.mid(0, MAX_RECENT_FILES));
}

void Config::clearRecentFiles()
{
    set("recent_files", QStringList());
}
