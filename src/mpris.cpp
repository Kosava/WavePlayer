#include "mpris.h"
#include "mainwindow.h"
#include "mpvengine.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDebug>
#include <QFileInfo>
#include <QUrl>

static const QString SERVICE = "org.mpris.MediaPlayer2.waveplayer";
static const QString OBJECT_PATH = "/org/mpris/MediaPlayer2";
static const QString IFACE_PLAYER = "org.mpris.MediaPlayer2.Player";
static const QString NO_TRACK = "/org/mpris/MediaPlayer2/TrackList/NoTrack";
static const double SEEK_JUMP_S = 2.0;   // odstupanje veće od ovoga = korisnik je premotao

// ═══════════════════════════════════════════
//  HOST
// ═══════════════════════════════════════════

Mpris::Mpris(MainWindow *window, MpvEngine *engine) : QObject(window), m_window(window), m_engine(engine)
{
    new MprisRoot(this);
    m_player = new MprisPlayer(this);
    m_timer.setInterval(500);
    connect(&m_timer, &QTimer::timeout, this, &Mpris::poll);
}

Mpris::~Mpris()
{
    if (!m_registered)
        return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.unregisterService(SERVICE);
    bus.unregisterObject(OBJECT_PATH);
}

bool Mpris::registerService()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning() << "MPRIS: nema D-Bus sesije — medijski tasteri neće raditi";
        return false;
    }
    if (!bus.registerObject(OBJECT_PATH, this)) {
        qWarning() << "MPRIS: registerObject neuspešan:" << bus.lastError().message();
        return false;
    }
    if (!bus.registerService(SERVICE)) {
        qWarning() << "MPRIS: ime" << SERVICE << "zauzeto:" << bus.lastError().message();
        bus.unregisterObject(OBJECT_PATH);
        return false;
    }
    m_registered = true;
    m_last = snapshot();
    m_lastTime.start();
    m_timer.start();
    qInfo() << "MPRIS registrovan kao" << SERVICE;
    return true;
}

QString Mpris::status() const
{
    switch (m_engine->state()) {
    case PlaybackState::Playing: return "Playing";
    case PlaybackState::Paused: return "Paused";
    default: return "Stopped";
    }
}

QString Mpris::trackId() const
{
    const QString path = m_window->currentFile();
    if (path.isEmpty())
        return NO_TRACK;
    return "/org/waveplayer/track/t" + QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex();
}

QVariantMap Mpris::metadata() const
{
    QVariantMap meta{{"mpris:trackid", QVariant::fromValue(QDBusObjectPath(trackId()))}};
    const QString path = m_window->currentFile();
    if (path.isEmpty())
        return meta;
    const bool remote = path.contains("://") || path.startsWith("magnet:");
    if (remote) { meta["xesam:title"] = "Stream"; return meta; }
    const QString title = QFileInfo(path.endsWith('/') ? path.chopped(1) : path).completeBaseName();
    meta["xesam:title"] = title.isEmpty() ? path : title;
    meta["xesam:url"] = QUrl::fromLocalFile(path).toString();
    if (m_engine->duration() > 0)
        meta["mpris:length"] = qlonglong(m_engine->duration() * 1e6);
    return meta;
}

double Mpris::volume() const { return m_engine->muted() ? 0.0 : m_engine->volume() / 100.0; }

void Mpris::act(const QString &action)
{
    m_window->runAction(action);
    refreshSoon();
}

void Mpris::seekTo(double seconds)
{
    m_window->seekTo(seconds);
    emitSeeked(seconds);
}

void Mpris::refreshSoon() { QTimer::singleShot(50, this, &Mpris::poll); }

void Mpris::emitSeeked(double seconds)
{
    m_lastPos = seconds;
    m_lastTime.restart();
    emit m_player->Seeked(qlonglong(seconds * 1e6));
}

QVariantMap Mpris::snapshot() const
{
    return {
        {"PlaybackStatus", status()},
        {"track", m_window->currentFile() + "|" + QString::number(m_engine->duration(), 'f', 1)},
        {"Volume", volume()},
        {"Rate", m_engine->speed()},
        {"CanGoNext", m_window->canNext()},
        {"CanGoPrevious", m_window->canPrev()},
    };
}

void Mpris::poll()
{
    if (!m_registered)
        return;
    const QVariantMap snap = snapshot();
    QVariantMap changed;
    for (const char *key : {"PlaybackStatus", "Volume", "Rate", "CanGoNext", "CanGoPrevious"})
        if (snap[key] != m_last[key])
            changed[key] = snap[key];
    if (snap["track"] != m_last["track"]) {
        changed["Metadata"] = metadata();
        const bool media = status() != "Stopped";
        changed["CanPlay"] = media;
        changed["CanPause"] = media;
        changed["CanSeek"] = m_engine->duration() > 0;
    }
    if (!changed.isEmpty()) {
        QDBusMessage msg = QDBusMessage::createSignal(OBJECT_PATH, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        msg << IFACE_PLAYER << changed << QStringList();
        QDBusConnection::sessionBus().send(msg);
    }
    m_last = snap;

    // Seeked — skok pozicije koji nije posledica normalnog puštanja
    const double pos = m_engine->position();
    double expected = m_lastPos;
    if (status() == "Playing")
        expected += m_lastTime.elapsed() / 1000.0 * m_engine->speed();
    if (!changed.contains("Metadata") && std::abs(pos - expected) > SEEK_JUMP_S)
        emitSeeked(pos);
    m_lastPos = pos;
    m_lastTime.restart();
}

// ═══════════════════════════════════════════
//  org.mpris.MediaPlayer2
// ═══════════════════════════════════════════

MprisRoot::MprisRoot(Mpris *host) : QDBusAbstractAdaptor(host), m_host(host) {}

QStringList MprisRoot::uriSchemes() const { return {"file", "http", "https", "rtsp", "magnet"}; }

QStringList MprisRoot::mimeTypes() const
{
    return {"video/mp4", "video/x-matroska", "video/webm", "video/x-msvideo", "video/quicktime", "video/mpeg",
            "video/mp2t", "audio/mpeg", "audio/flac", "audio/ogg", "audio/mp4", "audio/x-wav", "application/x-bittorrent"};
}

void MprisRoot::Raise() { m_host->window()->bringToFront(); }

void MprisRoot::Quit() { QApplication::closeAllWindows(); }

// ═══════════════════════════════════════════
//  org.mpris.MediaPlayer2.Player
// ═══════════════════════════════════════════

MprisPlayer::MprisPlayer(Mpris *host) : QDBusAbstractAdaptor(host), m_host(host) {}

double MprisPlayer::rate() const { return m_host->engine()->speed(); }

void MprisPlayer::setVolume(double v)
{
    m_host->window()->setVolumeFromRemote(int(std::lround(std::max(0.0, v) * 100)));
    m_host->refreshSoon();
}

qlonglong MprisPlayer::position() const { return qlonglong(m_host->engine()->position() * 1e6); }

bool MprisPlayer::canGoNext() const { return m_host->window()->canNext(); }

bool MprisPlayer::canGoPrevious() const { return m_host->window()->canPrev(); }

bool MprisPlayer::canSeek() const { return m_host->engine()->duration() > 0; }

void MprisPlayer::Pause()
{
    if (m_host->status() == "Playing")
        m_host->act("play_pause");
}

void MprisPlayer::Play()
{
    if (m_host->status() == "Paused")
        m_host->act("play_pause");
}

void MprisPlayer::PlayPause()
{
    if (hasMedia())
        m_host->act("play_pause");
}

void MprisPlayer::Seek(qlonglong offsetUs)
{
    const double target = m_host->engine()->position() + offsetUs / 1e6;
    const double dur = m_host->engine()->duration();
    if (dur > 0 && target > dur) {
        m_host->act("next");   // po specifikaciji: seek preko kraja = sledeća
        return;
    }
    m_host->seekTo(std::max(0.0, target));
}

void MprisPlayer::SetPosition(const QDBusObjectPath &trackId, qlonglong positionUs)
{
    if (trackId.path() != m_host->trackId())
        return;   // zastareo zahtev za prethodnu numeru (spec)
    const double seconds = positionUs / 1e6;
    const double dur = m_host->engine()->duration();
    if (seconds < 0 || (dur > 0 && seconds > dur))
        return;
    m_host->seekTo(seconds);
}

void MprisPlayer::OpenUri(const QString &uri)
{
    m_host->window()->openArgs({uri.startsWith("file://") ? QUrl(uri).toLocalFile() : uri});
    m_host->refreshSoon();
}
