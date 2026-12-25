#include "mpvengine.h"
#include "i18n.h"
#include "config.h"
#include "playerlogic.h"

#include <QDebug>
#include <QUrl>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMetaObject>
#include <mpv/client.h>
#include <algorithm>
#include <cmath>
#include <vector>

static const QStringList SUBTITLE_EXTENSIONS = {".srt", ".ass", ".ssa", ".sub", ".vtt", ".idx",
                                                ".sup", ".smi", ".lrc", ".txt"};
static const QStringList URL_PREFIXES = {"http://", "https://", "rtsp://", "rtp://", "mms://"};

bool isSubtitleFile(const QString &path)
{
    const QString lower = path.toLower();
    return std::any_of(SUBTITLE_EXTENSIONS.begin(), SUBTITLE_EXTENSIONS.end(),
                       [&](const QString &e) { return lower.endsWith(e); });
}

bool isUrl(const QString &path)
{
    return std::any_of(URL_PREFIXES.begin(), URL_PREFIXES.end(),
                       [&](const QString &p) { return path.startsWith(p); });
}

static QString yesNo(bool b) { return b ? "yes" : "no"; }

static void wakeup(void *ctx)
{
    // Poziva se iz mpv niti — samo zakaži obradu u GUI niti
    QMetaObject::invokeMethod(static_cast<MpvEngine *>(ctx), "onMpvEvents", Qt::QueuedConnection);
}

MpvEngine::MpvEngine(QObject *parent) : QObject(parent) {}

MpvEngine::~MpvEngine() { shutdown(); }

// ═══════════════════════════════════════════
//  ŽIVOTNI CIKLUS
// ═══════════════════════════════════════════

bool MpvEngine::initialize(qint64 wid, const QString &vo)
{
    m_mpv = mpv_create();
    if (!m_mpv) {
        emit errorOccurred(tx("MPV inicijalizacija neuspešna"));
        return false;
    }
    const std::pair<const char *, const char *> opts[] = {
        {"input-default-bindings", "no"},
        {"input-vo-keyboard", "no"},
        {"osc", "no"},
        {"input-cursor", "no"},
        {"keep-open", "yes"},
        {"cursor-autohide", "no"},
        {"embeddedfonts", "no"},   // embedovani fontovi mogu nositi ASS stilove
    };
    for (const auto &[k, v] : opts)
        mpv_set_option_string(m_mpv, k, v);
    mpv_set_option_string(m_mpv, "vo", wid ? vo.toUtf8().constData() : "libmpv");
    if (wid)
        mpv_set_option(m_mpv, "wid", MPV_FORMAT_INT64, &wid);

    mpv_request_log_messages(m_mpv, "warn");   // applyEngineConfig postavlja engine.log_level
    mpv_observe_property(m_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, 0, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, 0, "idle-active", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, 0, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE);
    mpv_set_wakeup_callback(m_mpv, wakeup, this);

    if (mpv_initialize(m_mpv) < 0) {
        mpv_terminate_destroy(m_mpv);
        m_mpv = nullptr;
        emit errorOccurred(tx("MPV inicijalizacija neuspešna"));
        return false;
    }
    qInfo() << "MPV engine inicijalizovan uspešno";
    return true;
}

void MpvEngine::shutdown()
{
    if (!m_mpv)
        return;
    mpv_handle *h = m_mpv;
    m_mpv = nullptr;
    mpv_terminate_destroy(h);
    m_state = PlaybackState::Stopped;
    qInfo() << "MPV engine ugašen";
}

void MpvEngine::onMpvEvents()
{
    while (m_mpv) {
        mpv_event *ev = mpv_wait_event(m_mpv, 0);
        if (ev->event_id == MPV_EVENT_NONE)
            break;

        if (ev->event_id == MPV_EVENT_LOG_MESSAGE) {
            auto *m = static_cast<mpv_event_log_message *>(ev->data);
            const QString line = QString("[mpv/%1] %2").arg(m->prefix, QString::fromUtf8(m->text).trimmed());
            if (line.contains("://") || line.contains("magnet:")) continue;
            if (m->log_level <= MPV_LOG_LEVEL_WARN)
                qWarning().noquote() << line;
            else
                qInfo().noquote() << line;
            continue;
        }
        if (ev->event_id == MPV_EVENT_FILE_LOADED) {
            emit fileLoaded();
            continue;
        }
        if (ev->event_id != MPV_EVENT_PROPERTY_CHANGE)
            continue;

        auto *p = static_cast<mpv_event_property *>(ev->data);
        const QByteArray name(p->name);
        if (p->format == MPV_FORMAT_DOUBLE) {
            const double v = *static_cast<double *>(p->data);
            if (name == "time-pos") {
                m_position = v;
            } else if (name == "duration") {
                m_duration = v;
                applySecondarySubtitle();   // trake su poznate kad stigne trajanje
                emit durationChanged(v);
            } else if (name == "volume") {
                m_volume = int(std::lround(v));
            }
        } else if (p->format == MPV_FORMAT_FLAG) {
            const bool v = *static_cast<int *>(p->data);
            if (name == "pause") {
                // pause se menja i kad nema fajla — ignoriši dok smo zaustavljeni
                if (m_state != PlaybackState::Stopped)
                    setState(v ? PlaybackState::Paused : PlaybackState::Playing);
            } else if (name == "idle-active") {
                if (v)
                    setState(PlaybackState::Stopped);
            } else if (name == "eof-reached") {
                if (!v) {
                    m_eofEmitted = false;   // seek nazad posle kraja — dozvoli novi EOF
                } else if (!m_eofEmitted && m_state != PlaybackState::Stopped) {
                    m_eofEmitted = true;
                    qInfo() << "Kraj fajla (eof-reached)";
                    emit endOfFile();
                }
            }
        }
    }
}

void MpvEngine::setState(PlaybackState s)
{
    if (m_state == s)
        return;
    m_state = s;
    emit stateChanged(s);
}

int MpvEngine::command(const QList<QByteArray> &args)
{
    if (!m_mpv)
        return -1;
    std::vector<const char *> argv;
    for (const QByteArray &a : args)
        argv.push_back(a.constData());
    argv.push_back(nullptr);
    return mpv_command(m_mpv, argv.data());
}

QString MpvEngine::getProp(const char *name) const
{
    if (!m_mpv)
        return {};
    char *s = mpv_get_property_string(m_mpv, name);
    if (!s)
        return {};
    const QString r = QString::fromUtf8(s);
    mpv_free(s);
    return r;
}

bool MpvEngine::setProp(const char *name, const QString &value)
{
    return m_mpv && mpv_set_property_string(m_mpv, name, value.toUtf8().constData()) >= 0;
}

// ═══════════════════════════════════════════
//  REPRODUKCIJA
// ═══════════════════════════════════════════

bool MpvEngine::load(const QString &path, bool paused)
{
    qInfo() << "MPV_ENGINE.load:";
    if (!m_mpv)
        return false;
    if (!isUrl(path) && !QFileInfo::exists(path)) {
        m_lastError = tx("Fajl ne postoji: ") + path;
        return false;
    }
    m_eofEmitted = false;
    m_pendingSeek.reset();
    // mpv pamti pause između fajlova — postavi eksplicitno za novi fajl
    setProp("pause", paused ? "yes" : "no");
    setProp("sid", m_subAutoSelect ? "auto" : "no");   // subtitles.auto_select
    if (command({"loadfile", path.toUtf8()}) < 0) {
        m_lastError = tx("loadfile nije uspeo");
        return false;
    }
    m_position = m_duration = 0;
    // Stanje odmah; observeri ga ispravljaju ako mpv javi drugačije
    setState(paused ? PlaybackState::Paused : PlaybackState::Playing);
    return true;
}

bool MpvEngine::loadSubtitle(const QString &path, const QString &title)
{
    QList<QByteArray> args{"sub-add", path.toUtf8(), "select"};
    if (!title.isEmpty()) args << title.toUtf8();
    if (command(args) < 0) {
        qWarning() << "Greška pri učitavanju titla:";
        return false;
    }
    qInfo() << "Učitan titl:";
    applySubtitleConfig(m_subCfg);   // POSLEDNJI korisnikov config, ne default-i
    return true;
}

static QString localSubtitlePath(QString name)
{
    if (name.startsWith("file://")) name = QUrl(name).toLocalFile();
    if (name.isEmpty() || name.contains("://")) return {};
    return QFileInfo(name).absoluteFilePath();
}

QJsonObject MpvEngine::subtitleChoice() const
{
    const int sid = currentTrack("sub");
    if (sid <= 0) return {};
    const int count = getProp("track-list/count").toInt();
    for (int i = 0; i < count; ++i) {
        const auto prefix = "track-list/" + QByteArray::number(i) + "/";
        if (getProp(prefix+"type") != "sub" || getProp(prefix+"id").toInt() != sid) continue;
        if (getProp(prefix+"external") == "yes") {
            const QString path = localSubtitlePath(getProp(prefix+"external-filename"));
            if (path.isEmpty()) return {};
            return {{"kind","external"},{"path",path}};
        }
        return {{"kind","embedded"},{"id",sid},{"lang",getProp(prefix+"lang")},{"title",getProp(prefix+"title")}};
    }
    return {};
}

bool MpvEngine::restoreSubtitle(const QJsonObject &choice, const QString &title)
{
    const QString kind = choice.value("kind").toString();
    if (kind == "off") return setProp("sid","no");
    if (kind != "external" && kind != "embedded") return false;
    const QString path = choice.value("path").toString();
    int match = 0;
    const int count = getProp("track-list/count").toInt();
    for (int i = 0; i < count; ++i) {
        const auto prefix = "track-list/" + QByteArray::number(i) + "/";
        if (getProp(prefix+"type") != "sub") continue;
        const int id = getProp(prefix+"id").toInt();
        if (kind == "external") {
            if (!path.isEmpty() && QFileInfo(localSubtitlePath(getProp(prefix+"external-filename"))) == QFileInfo(path))
                return setProp("sid",QString::number(id));
        } else if (getProp(prefix+"external") != "yes" && getProp(prefix+"lang") == choice["lang"].toString()
                   && getProp(prefix+"title") == choice["title"].toString()) {
            if (id == choice["id"].toInt()) return setProp("sid",QString::number(id));
            if (!choice["lang"].toString().isEmpty() || !choice["title"].toString().isEmpty()) match = id;
        }
    }
    if (kind == "external")
        return QFileInfo(path).isAbsolute() && QFileInfo(path).isFile() && isSubtitleFile(path) && loadSubtitle(path, title);
    return match > 0 && setProp("sid",QString::number(match));
}

void MpvEngine::play()
{
    if (m_state != PlaybackState::Paused)
        return;
    if (getProp("eof-reached") == "yes")   // na kraju fajla play kreće ispočetka
        seek(0.0);
    setProp("pause", "no");
}

void MpvEngine::pause()
{
    if (m_state == PlaybackState::Playing)
        setProp("pause", "yes");
}

std::optional<PlaybackState> MpvEngine::togglePause()
{
    if (m_state == PlaybackState::Playing) {
        pause();
        return PlaybackState::Paused;
    }
    if (m_state == PlaybackState::Paused) {
        play();
        return PlaybackState::Playing;
    }
    return std::nullopt;
}

void MpvEngine::stop()
{
    if (!m_mpv)
        return;
    command({"stop"});
    m_position = 0.0;
    m_duration = 0.0;
    m_eofEmitted = false;
    setState(PlaybackState::Stopped);
}

void MpvEngine::seek(double seconds)
{
    if (!m_mpv)
        return;
    m_pendingSeek = seconds;
    m_seekTimer.restart();
    command({"seek", QByteArray::number(seconds, 'f', 3), "absolute"});
}

double MpvEngine::position() const
{
    if (m_pendingSeek && m_seekTimer.elapsed() < 500)
        return *m_pendingSeek;
    return m_position;
}

void MpvEngine::setVolume(int volume)
{
    m_volume = std::clamp(volume, 0, m_volumeMax);
    setProp("volume", QString::number(m_volume));
}

void MpvEngine::setMuted(bool muted)
{
    m_muted = muted;
    setProp("mute", yesNo(muted));
}

void MpvEngine::setSpeed(double speed)
{
    m_speed = std::clamp(speed, 0.25, 4.0);
    setProp("speed", QString::number(m_speed));
}

// ═══════════════════════════════════════════
//  VIDEO
// ═══════════════════════════════════════════

void MpvEngine::setVideoEq(const QString &prop, int value)
{
    setProp(prop.toUtf8(), QString::number(std::clamp(value, -100, 100)));
}

void MpvEngine::setAspectRatio(const QString &ratio)
{
    setProp("video-aspect-override", ratio == "auto" ? "-1" : ratio);
}

void MpvEngine::setZoom(double zoom) { setProp("video-zoom", QString::number(zoom)); }

void MpvEngine::setPan(double x, double y)
{
    setProp("video-pan-x", QString::number(x));
    setProp("video-pan-y", QString::number(y));
}

void MpvEngine::setRotation(int degrees) { setProp("video-rotate", QString::number(degrees)); }

void MpvEngine::setDeinterlace(bool on) { setProp("deinterlace", yesNo(on)); }

void MpvEngine::screenshot(const QString &mode) { command({"screenshot", mode.toUtf8()}); }

QList<Track> MpvEngine::tracks(const QString &type) const
{
    QList<Track> out;
    const int count = getProp("track-list/count").toInt();
    for (int i = 0; i < count; ++i) {
        const QByteArray p = "track-list/" + QByteArray::number(i) + "/";
        if (getProp(p + "type") != type)
            continue;
        const int id = getProp(p + "id").toInt();
        const QString lang = getProp(p + "lang");
        const QString title = getProp(p + "title");
        QString name = (!lang.isEmpty() && !title.isEmpty()) ? QString("%1 (%2)").arg(title, lang)
                       : !title.isEmpty()                    ? title
                       : !lang.isEmpty()                     ? lang
                                                             : tx("Track %1").arg(id);
        if (type == "sub" && getProp(p + "external") == "yes")
            name += " [ext]";
        const QString codec = getProp(p + "codec");
        if (type == "audio" && !codec.isEmpty())
            name += QString(" [%1]").arg(codec);
        out.append({id, name});
    }
    return out;
}

int MpvEngine::currentTrack(const QString &type) const
{
    return getProp(type == "sub" ? "sid" : "aid").toInt();   // "no" → 0
}

void MpvEngine::setTrack(const QString &type, int id)
{
    setProp(type == "sub" ? "sid" : "aid", id == 0 ? QString("no") : QString::number(id));
}

// ═══════════════════════════════════════════
//  CONFIG → MPV
// ═══════════════════════════════════════════

// '#RRGGBB' → mpv boja; 'transparent' → providno; 'custom'/ostalo → bez izmene (null)
static QString mpvColor(const QString &v)
{
    if (v == "transparent")
        return "0/0/0/0";
    return v.startsWith('#') ? v : QString();
}

// 'Windows-1250 (Central European)' → 'cp1250', 'Auto-detect' → 'auto'
static QString mpvCodepage(const QString &v)
{
    if (v.isEmpty() || v.toLower().startsWith("auto"))
        return "auto";
    const QString name = v.section(" (", 0, 0).trimmed();
    if (name.toUpper() == "UTF-8-BOM")
        return "utf8";
    if (name.toLower().startsWith("windows-"))
        return "cp" + name.section('-', 1);
    return name;
}

void MpvEngine::forceSubtitleRerender()
{
    const QString sid = getProp("sid");
    if (!sid.isEmpty() && sid != "no") {
        setProp("sid", "no");
        setProp("sid", sid);
    }
}

using Props = QList<QPair<const char *, QString>>;

static void applyProps(MpvEngine *e, const Props &props, const char *label)
{
    // Nepodržan property (druga mpv verzija) ne obara ostale
    QStringList skipped;
    for (const auto &[name, value] : props)
        if (!value.isNull() && !e->setProp(name, value))
            skipped << QString("%1=%2").arg(name, value);
    if (!skipped.isEmpty())
        qWarning().noquote() << QString("[%1] preskočeno: %2").arg(label, skipped.join("; "));
}

void MpvEngine::applySubtitleConfig(const Config *cfg)
{
    if (!m_mpv)
        return;
    if (cfg)
        m_subCfg = cfg;
    const bool tv = cfg && cfg->get("subtitles.tv_style", false).toBool();
    // Keep custom values intact so switching back restores the original look.
    static const QVariantMap tvStyle{
        {"font_family", "Arial"}, {"font_size", 54}, {"bold", false}, {"italic", false},
        {"color", "#FFFFFF"}, {"position", 100}, {"margin_v", 48}, {"margin_h", 28},
        {"alignment", "bottom_center"}, {"justify", "center"}, {"scale_with_window", true},
        {"ass_override", "force"}
    };
    auto get = [&](const char *k, const QVariant &def) {
        if (tv && tvStyle.contains(k)) return tvStyle.value(k);
        return cfg ? cfg->get(QString("subtitles.") + k, def) : def;
    };
    auto str = [&](const char *k, const char *def) { return get(k, def).toString(); };
    auto num = [&](const char *k, double def) { return QString::number(get(k, def).toDouble()); };
    auto flag = [&](const char *k, bool def) { return yesNo(get(k, def).toBool()); };

    static const QHash<QString, QString> SUB_AUTO = {{"exact", "exact"}, {"contains", "fuzzy"}, {"all", "all"}, {"no", "no"}};
    static const QHash<QString, QString> ASS_OVERRIDE = {{"no", "yes"}, {"font", "scale"}, {"style", "force"}, {"force", "strip"}};
    static const QHash<QString, QString> BLEND = {{"no", "no"}, {"video", "video"}, {"video_osd", "yes"}};
    static const QHash<QString, QPair<QString, QString>> ALIGN = {
        {"bottom_center", {"center", "bottom"}}, {"top_center", {"center", "top"}}, {"center", {"center", "center"}},
        {"bottom_left", {"left", "bottom"}}, {"bottom_right", {"right", "bottom"}}};

    QStringList slang;
    for (const QString &lang : {str("preferred_lang", "sr"), str("fallback_lang", "en")})
        if (!lang.isEmpty())
            slang << lang;
    const auto align = ALIGN.value(str("alignment", "bottom_center"), {"center", "bottom"});

    Props props = {
        // Učitavanje
        {"sub-auto", SUB_AUTO.value(str("auto_load", "exact"), "exact")},
        {"slang", slang.join(',')},
        {"sub-codepage", mpvCodepage(str("encoding", "Auto-detect"))},
        {"sub-fix-timing", flag("fix_timing", false)},
        // Font
        {"sub-font", str("font_family", "Arial")},
        {"sub-font-size", num("font_size", 46)},
        {"sub-bold", flag("bold", true)},
        {"sub-italic", flag("italic", false)},
        {"sub-color", mpvColor(str("color", "#FFFFFF"))},
        // Pozicija
        {"sub-pos", QString::number(get("position", 98).toInt())},
        {"sub-margin-y", QString::number(get("margin_v", 20).toInt())},
        {"sub-margin-x", QString::number(get("margin_h", 25).toInt())},
        {"sub-scale-by-window", flag("scale_with_window", true)},
        {"sub-justify", str("justify", "center")},
        {"sub-align-x", align.first},
        {"sub-align-y", align.second},
        // Sinhronizacija
        {"sub-delay", num("delay", 0.0)},
        {"sub-speed", num("speed", 1.0)},
        // ASS
        {"sub-ass-override", ASS_OVERRIDE.value(str("ass_override", "no"), "yes")},
        {"sub-ass-hinting", str("ass_hinting", "none")},
        {"sub-ass-shaper", str("ass_shaping", "complex")},
        {"sub-ass-vsfilter-aspect-compat", flag("vsfilter_compat", true)},
        {"sub-ass-force-margins", flag("ass_force_margins", false)},
        // Napredno
        {"blend-subtitles", BLEND.value(str("blend", "no"), "no")},
        {"sub-clear-on-seek", flag("clear_on_seek", true)},
        {"sub-gray", flag("gray", false)},
        {"sub-filter-sdh", flag("filter_sdh", false)},
        {"sub-ass-use-video-data", get("stretch_ass", false).toBool() ? "none" : "all"},   // bez podataka o videu libass razvlači na ekran
    };
    m_subAutoSelect = get("auto_select", true).toBool();
    m_secondaryLang = get("secondary_enabled", false).toBool() ? str("secondary_lang", "en") : QString();

    bool fpsOk = false;
    const double fps = str("fps_override", "Auto").toDouble(&fpsOk);
    if (fpsOk)
        props.append({"sub-fps", QString::number(fps)});

    const QString regex = str("filter_regex", "");
    props.append({"sub-filter-regex-enable", yesNo(!regex.isEmpty())});

    const bool bg = get("bg_enabled", false).toBool();
    props += Props{{"sub-line-spacing", tv ? "4" : "0"}};
    if (tv) {
        props += Props{{"sub-border-style", "opaque-box"},
                       {"sub-outline-color", "0/0/0/0.68"},
                       {"sub-outline-size", "1"},
                       {"sub-shadow-offset", "0"},
                       {"sub-back-color", "0/0/0/0"}};
    } else if (bg) {
        const QString opacity = str("bg_opacity", "100");
        const double alpha = opacity == "80" || opacity == "darkgray" ? 0.8 : opacity == "50" ? 0.5 : 1.0;
        const QString base = opacity == "darkgray" ? "0.2/0.2/0.2/" : "0/0/0/";
        const int padding = std::max(6, get("bg_padding", 10).toInt() / 2);
        props += Props{{"sub-border-style", "background-box"},
                       {"sub-back-color", base + QString::number(alpha)},
                       {"sub-shadow-offset", QString::number(padding)},
                       {"sub-shadow-color", "0/0/0/0"},
                       {"sub-border-size", "0"},
                       {"sub-border-color", "0/0/0/0"}};
    } else {
        props += Props{{"sub-border-style", "outline-and-shadow"},
                       {"sub-back-color", "0/0/0/0"},
                       {"sub-border-color", mpvColor(str("border_color", "#000000"))},
                       {"sub-border-size", num("border_size", 3.0)},
                       {"sub-shadow-color", mpvColor(str("shadow_color", "#000000"))},
                       {"sub-shadow-offset", num("shadow_offset", 1.0)}};
    }

    applyProps(this, props, "SUB");
    // Lista sa jednim elementom — "append" ne deli regex po zarezima
    command({"change-list", "sub-filter-regex", "clr", ""});
    if (!regex.isEmpty())
        command({"change-list", "sub-filter-regex", "append", regex.toUtf8()});

    qInfo().noquote() << QString("Subtitle konfiguracija primenjena na mpv (bg=%1, slang=%2)").arg(bg).arg(slang.join(','));
    forceSubtitleRerender();
    applySecondarySubtitle();
}

void MpvEngine::applySecondarySubtitle()
{
    if (!m_mpv || m_state == PlaybackState::Stopped)
        return;
    int id = -1;
    if (!m_secondaryLang.isEmpty()) {
        QList<QPair<int, QString>> subs;
        const int count = getProp("track-list/count").toInt();
        for (int i = 0; i < count; ++i) {
            const QByteArray p = "track-list/" + QByteArray::number(i) + "/";
            if (getProp(p + "type") == "sub")
                subs.append({getProp(p + "id").toInt(), getProp(p + "lang")});
        }
        id = pickTrackByLang(subs, m_secondaryLang, currentTrack("sub"));
    }
    setProp("secondary-sid", id > 0 ? QString::number(id) : QString("no"));
}

void MpvEngine::applyEngineConfig(const Config &cfg)
{
    if (!m_mpv)
        return;
    static const QHash<QString, QString> HWDEC = {{"auto", "auto-safe"}, {"vaapi", "vaapi"}, {"vdpau", "vdpau"}, {"nvdec", "nvdec"}, {"no", "no"}};
    static const QHash<QString, QString> AO = {{"pulse", "pulse"}, {"alsa", "alsa"}, {"jack", "jack"}};

    m_volumeMax = cfg.get("audio.volume_boost", false).toBool() ? 150 : 100;
    Props props = {
        // Video
        {"hwdec", HWDEC.value(cfg.get("engine.hardware_decoding", "auto").toString(), "auto-safe")},
        {"deinterlace", yesNo(cfg.get("engine.deinterlace", false).toBool())},
        {"scale", cfg.get("engine.scale", "spline36").toString()},
        {"dither-depth", cfg.get("engine.dither", true).toBool() ? "auto" : "no"},
        {"icc-profile-auto", yesNo(cfg.get("engine.icc_profile", false).toBool())},
        // Keš / mreža
        {"demuxer-readahead-secs", QString::number(cfg.get("engine.demuxer_readahead", 5.0).toDouble())},
        // Reprodukcija
        {"hr-seek", cfg.get("playback.precise_seek", false).toBool() ? "yes" : "default"},
        {"loop-file", cfg.get("playback.loop_mode", 0).toInt() == 2 ? "inf" : "no"},
        // Audio
        {"volume-max", QString::number(m_volumeMax)},
        {"af", cfg.get("audio.normalize", false).toBool() ? "lavfi=[dynaudnorm]" : ""},
    };
    const int cacheMb = cfg.get("engine.cache_size_mb", 128).toInt();
    if (cacheMb > 0)
        props.append({"demuxer-max-bytes", QString("%1MiB").arg(cacheMb)});
    const QString ao = AO.value(cfg.get("audio.device", "default").toString());
    if (!ao.isEmpty())
        props.append({"ao", ao});

    applyProps(this, props, "ENGINE");
    mpv_request_log_messages(m_mpv, cfg.get("engine.log_level", "warn").toString().toUtf8().constData());
    qInfo().noquote() << QString("Engine konfiguracija primenjena (volume-max=%1)").arg(m_volumeMax);
}

// ═══════════════════════════════════════════
//  OSD
// ═══════════════════════════════════════════

void MpvEngine::showText(const QString &text, int durationMs)
{
    command({"show-text", text.toUtf8(), QByteArray::number(durationMs), "1"});
}

void MpvEngine::osdOverlay(int id, const QString &assText)
{
    // osd-overlay <id> <format> <data> <res_x> <res_y> <z>
    command({"osd-overlay", QByteArray::number(id), "ass-events", assText.toUtf8(), "0", "720", "0"});
}


bool MpvEngine::cinemaOverlay(const QImage &image, int y, int id)
{
    if (image.isNull()) return command({"overlay-remove",QByteArray::number(id)}) >= 0;
    // Synchronous mpv_command copies the premultiplied BGRA pixels before returning.
    const auto address = "&" + QByteArray::number(quintptr(image.constBits()));
    return command({"overlay-add",QByteArray::number(id),"0",QByteArray::number(y),address,"0","bgra",
                    QByteArray::number(image.width()),QByteArray::number(image.height()),
                    QByteArray::number(image.bytesPerLine())}) >= 0;
}
