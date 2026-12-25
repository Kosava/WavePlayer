#pragma once
// libmpv engine.
//
// THREAD MODEL:
//   mpv javlja događaje preko wakeup callback-a (iz svoje niti). Callback
//   samo zakaže onMpvEvents() kroz QueuedConnection, pa se SVI događaji
//   obrađuju u GUI niti — nema više EngineBridge-a ni lock-ova.
//
// EOF / STOP LOGIKA:
//   - keep-open=yes → na kraju fajla mpv pauzira na poslednjem frejmu i
//     postavlja eof-reached=yes. Taj prelaz je JEDINI signal za "kraj fajla".
//   - idle-active se koristi samo za stanje Stopped i NE emituje endOfFile.

#include <QElapsedTimer>
#include <QList>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <optional>

struct mpv_handle;
class Config;

enum class PlaybackState { Stopped, Playing, Paused };

struct Track {
    int id;
    QString name;
};

bool isSubtitleFile(const QString &path);
bool isUrl(const QString &path);

class MpvEngine : public QObject {
    Q_OBJECT
public:
    explicit MpvEngine(QObject *parent = nullptr);
    ~MpvEngine() override;

    mpv_handle *handle() const { return m_mpv; }
    bool initialize(qint64 wid, const QString &vo = "gpu,x11");   // vo se menja samo pri pokretanju
    void shutdown();

    bool load(const QString &path, bool paused = false);   // paused: playback.auto_play isključen
    bool loadSubtitle(const QString &path, const QString &title = {});
    QJsonObject subtitleChoice() const;
    bool restoreSubtitle(const QJsonObject &choice, const QString &title = {});
    void play();
    void pause();
    std::optional<PlaybackState> togglePause();   // vraća OČEKIVANO novo stanje
    void stop();
    void seek(double seconds);

    PlaybackState state() const { return m_state; }
    double duration() const { return m_duration; }
    double position() const;
    int volume() const { return m_volume; }
    void setVolume(int volume);
    int volumeMax() const { return m_volumeMax; }
    bool muted() const { return m_muted; }
    void setMuted(bool muted);
    double speed() const { return m_speed; }
    void setSpeed(double speed);
    int videoWidth() const { return getProp("video-params/w").toInt(); }
    int videoHeight() const { return getProp("video-params/h").toInt(); }
    QString lastError() const { return m_lastError; }

    // Video
    void setVideoEq(const QString &prop, int value);
    int videoEq(const QString &prop) const { return getProp(prop.toUtf8()).toInt(); }
    void setAspectRatio(const QString &ratio);
    void setZoom(double zoom);
    void setPan(double x, double y);
    void setRotation(int degrees);
    void setDeinterlace(bool on);
    bool deinterlace() const { return getProp("deinterlace") == "yes"; }
    void screenshot(const QString &mode);

    // Trake: type = "sub" / "audio"
    QList<Track> tracks(const QString &type) const;
    int currentTrack(const QString &type) const;
    void setTrack(const QString &type, int id);   // 0 = isključi

    // Config → mpv
    void applySubtitleConfig(const Config *cfg);
    void applyEngineConfig(const Config &cfg);

    // OSD
    void showText(const QString &text, int durationMs = 1500);
    bool cinemaOverlay(const class QImage &image, int y, int id = 42);
    void osdOverlay(int id, const QString &assText);

    QString getProp(const char *name) const;
    bool setProp(const char *name, const QString &value);

signals:
    void fileLoaded();
    void stateChanged(PlaybackState state);
    void durationChanged(double duration);
    void errorOccurred(const QString &message);
    void endOfFile();

private slots:
    void onMpvEvents();

private:
    int command(const QList<QByteArray> &args);
    void setState(PlaybackState s);
    void forceSubtitleRerender();
    void applySecondarySubtitle();   // drugi titl po jeziku (mpv nema secondary-slang)

    mpv_handle *m_mpv = nullptr;
    PlaybackState m_state = PlaybackState::Stopped;
    double m_duration = 0.0;
    double m_position = 0.0;
    int m_volume = 100;
    int m_volumeMax = 100;
    bool m_muted = false;
    double m_speed = 1.0;
    QString m_lastError;
    bool m_eofEmitted = false;   // emituj kraj fajla samo jednom po fajlu

    // Brzi seek: mpv-ova pozicija kasni, pa 0.5 s vraćamo traženu poziciju
    std::optional<double> m_pendingSeek;
    QElapsedTimer m_seekTimer;

    // Poslednji primenjeni subtitle config — da loadSubtitle() ne resetuje stil
    const Config *m_subCfg = nullptr;
    bool m_subAutoSelect = true;
    QString m_secondaryLang;   // prazno = dvojni titlovi isključeni
};
