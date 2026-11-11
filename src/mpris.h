#pragma once
// MPRIS 2.2 na D-Bus-u: medijski tasteri, Bluetooth slušalice, widgeti u panelu,
// playerctl (`playerctl -p waveplayer play-pause`).
//
//   Mpris (QObject) na /org/mpris/MediaPlayer2
//     ├── MprisRoot   → org.mpris.MediaPlayer2
//     └── MprisPlayer → org.mpris.MediaPlayer2.Player
// Tajmer (500 ms) poredi stanje sa prethodnim i šalje PropertiesChanged / Seeked.

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QElapsedTimer>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class MainWindow;
class MpvEngine;

class Mpris : public QObject {
    Q_OBJECT
public:
    Mpris(MainWindow *window, MpvEngine *engine);
    ~Mpris() override;
    bool registerService();

    // Za adaptere
    MainWindow *window() const { return m_window; }
    MpvEngine *engine() const { return m_engine; }
    QString status() const;
    QString trackId() const;
    QVariantMap metadata() const;
    double volume() const;
    void act(const QString &action);
    void seekTo(double seconds);
    void refreshSoon();

private:
    void poll();
    void emitSeeked(double seconds);
    QVariantMap snapshot() const;

    MainWindow *m_window;
    MpvEngine *m_engine;
    class MprisPlayer *m_player;
    bool m_registered = false;
    QTimer m_timer;
    QVariantMap m_last;
    double m_lastPos = 0;
    QElapsedTimer m_lastTime;
};

class MprisRoot : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ yes)
    Q_PROPERTY(bool CanRaise READ yes)
    Q_PROPERTY(bool HasTrackList READ no)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ uriSchemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ mimeTypes)
public:
    explicit MprisRoot(Mpris *host);
    bool yes() const { return true; }
    bool no() const { return false; }
    QString identity() const { return "WavePlayer"; }
    QString desktopEntry() const { return "waveplayer"; }
    QStringList uriSchemes() const;
    QStringList mimeTypes() const;
public slots:
    void Raise();
    void Quit();

private:
    Mpris *m_host;
};

class MprisPlayer : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(double Rate READ rate)
    Q_PROPERTY(double MinimumRate READ minimumRate)
    Q_PROPERTY(double MaximumRate READ maximumRate)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ hasMedia)
    Q_PROPERTY(bool CanPause READ hasMedia)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl)
public:
    explicit MprisPlayer(Mpris *host);
    QString playbackStatus() const { return m_host->status(); }
    double rate() const;
    double minimumRate() const { return 0.25; }
    double maximumRate() const { return 4.0; }
    QVariantMap metadata() const { return m_host->metadata(); }
    double volume() const { return m_host->volume(); }
    void setVolume(double v);
    qlonglong position() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool hasMedia() const { return m_host->status() != "Stopped"; }
    bool canSeek() const;
    bool canControl() const { return true; }

signals:
    void Seeked(qlonglong position);

public slots:
    void Next() { m_host->act("next"); }
    void Previous() { m_host->act("prev"); }
    void Pause();
    void Play();
    void PlayPause();
    void Stop() { m_host->act("stop"); }
    void Seek(qlonglong offsetUs);
    void SetPosition(const QDBusObjectPath &trackId, qlonglong positionUs);
    void OpenUri(const QString &uri);

private:
    Mpris *m_host;
};
