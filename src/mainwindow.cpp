#include "mainwindow.h"
#include "aboutdialog.h"
#include "controls.h"
#include "gamepad.h"
#include "librarydialog.h"
#include "medialibrary.h"
#include "mpris.h"
#include "mpvengine.h"
#include "overlay.h"
#include "playlistpanel.h"
#include "pluginmanager.h"
#include "settingsdialog.h"
#include "subtitledialog.h"
#include "tmdbdialog.h"
#include "themes.h"
#include "titlebar.h"
#include "torrentengine.h"
#include "torrentoverlay.h"
#include "videowidget.h"
#include "waveplugin.h"
#include "welcomewidget.h"
#include "youtubedialog.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

static const char *MEDIA_FILTER =
    "Media Files (*.mp4 *.mkv *.avi *.mov *.wmv *.flv *.webm *.mp3 *.flac *.ogg *.wav *.m4a);;"
    "Playlists (*.m3u *.m3u8);;All Files (*)";

// Most između plugina i glavnog prozora (WavePlayerHost)
class PluginHost : public WavePlayerHost {
public:
    explicit PluginHost(MainWindow *w) : m_w(w) {}
    QString currentFile() const override { return m_w->m_currentFile; }
    void loadFile(const QString &p) override { m_w->loadFile(p); }
    void addToPlaylist(const QStringList &paths) override { m_w->addToPlaylist(paths); }
    void showOsd(const QString &text, int ms) override { m_w->m_overlay->showTitle(text, ms); }
    bool runAction(const QString &name) override { return m_w->runAction(name); }
    QList<QPair<QString, QString>> actions() const override { return m_w->actions(); }
    void seekTo(double s) override { m_w->seekTo(s); }
    void setVolume(int v) override { m_w->setVolumeFromRemote(v); }
    QVariantMap videoInfo() const override
    {
        const MpvEngine *e = m_w->m_engine;
        const PlaybackState st = e->state();
        return {{"state", st == PlaybackState::Playing ? "PLAYING" : st == PlaybackState::Paused ? "PAUSED" : "STOPPED"},
                {"position", e->position()}, {"duration", e->duration()}, {"volume", e->volume()},
                {"muted", e->muted()}, {"speed", e->speed()}, {"width", e->videoWidth()}, {"height", e->videoHeight()}};
    }
    QVariant config(const QString &key, const QVariant &def) const override { return m_w->m_config.get(key, def); }
    void setConfig(const QString &key, const QVariant &value) override
    {
        m_w->m_config.set(key, value);
        m_w->m_config.save();
    }
    QString dataDir() const override { return Config::configDir() + "/plugins"; }
    QWidget *mainWidget() const override { return m_w; }

private:
    MainWindow *m_w;
};

MainWindow::MainWindow() : m_resume(Config::configDir() + "/resume.json")
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMinimumSize(800, 500);
    setFocusPolicy(Qt::StrongFocus);

    m_engine = new MpvEngine(this);
    m_overlay = new OsdOverlay(m_engine, this);
    m_torrent = new TorrentEngine(this);
    m_torrent->applyConfig(m_config);
    setupUi();
    m_torrentOverlay = new TorrentOverlay(m_video);
    connect(m_torrent, &TorrentEngine::readyToPlay, this, &MainWindow::playTorrentFile);
    connect(m_torrent, &TorrentEngine::statusUpdated, this, &MainWindow::updateTorrentStatus);

    connect(m_engine, &MpvEngine::stateChanged, this, &MainWindow::onStateChanged);
    connect(m_engine, &MpvEngine::durationChanged, this, &MainWindow::onDurationChanged);
    connect(m_engine, &MpvEngine::endOfFile, this, &MainWindow::onEndOfFile);
    connect(m_engine, &MpvEngine::errorOccurred, this, [this](const QString &msg) {
        qWarning() << "Engine greška:" << msg;
        m_overlay->showTitle("❌ " + msg, 4000);
    });

    setupShortcuts();
    registerActions();
    m_updateTimer = new QTimer(this);
    connect(m_updateTimer, &QTimer::timeout, this, &MainWindow::updatePosition);
    m_updateTimer->start(100);

    loadSettings();
    if (m_engine->initialize(m_video->windowId())) {
        m_engine->applyEngineConfig(m_config);
        m_engine->applySubtitleConfig(&m_config);
        m_engine->setVolume(m_config.get("audio.volume", 100).toInt());
    }
    applyTheme(m_config.get("ui.theme", "midnight_red").toString());
    refreshWelcome();

    m_gamepad = new GamepadControl(
        m_config, [this](const QString &a) { runAction(a); },
        [this](const QString &text) { m_overlay->showTitle(text, 2500); }, this);
    m_mpris = new Mpris(this, m_engine);
    m_mpris->registerService();
    m_library = new MediaLibrary(Config::configDir() + "/plugins/media_library.json");
    m_pluginHost = new PluginHost(this);
    m_plugins = new PluginManager(m_config, m_pluginHost);
    m_plugins->loadAll({Config::configDir() + "/plugins", WAVE_PLUGIN_DIR});
    qInfo() << "MainWindow inicijalizovan";
}

// ═══════════════════════════════════════════
//  UI
// ═══════════════════════════════════════════

void MainWindow::setupUi()
{
    auto *central = new QFrame(this);
    central->setObjectName("centralFrame");
    setCentralWidget(central);
    auto *main = new QVBoxLayout(central);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);

    m_titleBar = new TitleBar(this);
    main->addWidget(m_titleBar);

    auto *content = new QHBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->setSpacing(0);
    m_video = new VideoWidget(this);
    m_video->setFocusPolicy(Qt::NoFocus);
    content->addWidget(m_video, 1);
    m_playlist = new PlaylistPanel(this);
    content->addWidget(m_playlist);
    main->addLayout(content, 1);

    m_controls = new ControlBar(this);
    main->addWidget(m_controls);

    connect(m_controls, &ControlBar::playPauseClicked, this, [this] { m_engine->togglePause(); });
    connect(m_controls, &ControlBar::stopClicked, this, &MainWindow::stop);
    connect(m_controls, &ControlBar::seekRequested, m_engine, &MpvEngine::seek);
    connect(m_controls, &ControlBar::volumeChanged, m_engine, &MpvEngine::setVolume);
    connect(m_controls, &ControlBar::muteToggled, m_engine, &MpvEngine::setMuted);
    connect(m_controls, &ControlBar::speedChanged, m_engine, &MpvEngine::setSpeed);
    connect(m_controls, &ControlBar::fullscreenClicked, this, &MainWindow::toggleFullscreen);
    connect(m_controls, &ControlBar::playlistClicked, this, &MainWindow::togglePlaylist);
    connect(m_controls, &ControlBar::nextClicked, this, &MainWindow::next);
    connect(m_controls, &ControlBar::prevClicked, this, &MainWindow::prev);
    connect(m_controls, &ControlBar::settingsClicked, this, [this] { openSettings(); });

    connect(m_video, &VideoWidget::fileDropped, this, &MainWindow::loadFile);
    connect(m_video, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullscreen);
    connect(m_video, &VideoWidget::rightClicked, this, &MainWindow::showContextMenu);

    WelcomeWidget *welcome = m_video->welcome();
    connect(welcome, &WelcomeWidget::openFileRequested, this, &MainWindow::openFileDialog);
    connect(welcome, &WelcomeWidget::openTorrentRequested, this, &MainWindow::openTorrentDialog);
    connect(welcome, &WelcomeWidget::openUrlRequested, this, &MainWindow::openUrlDialog);
    connect(welcome, &WelcomeWidget::fileSelected, this, &MainWindow::loadFile);
    connect(welcome, &WelcomeWidget::clearRecentRequested, this, [this] {
        m_config.clearRecentFiles();
        m_config.save();
    });

    connect(m_playlist, &PlaylistPanel::itemDoubleClicked, this, &MainWindow::onPlaylistItem);
    connect(m_playlist, &PlaylistPanel::filesAdded, this, &MainWindow::onFilesAdded);
}

void MainWindow::setupShortcuts()
{
    // QShortcut radi na nivou prozora — mpv prozor ne može da "pojede" fokus
    const QList<QPair<QKeySequence, std::function<void()>>> shortcuts = {
        {Qt::Key_Space, [this] { playPauseWithOsd(); }},
        {Qt::Key_F, [this] { toggleFullscreen(); }},
        {Qt::Key_F11, [this] { toggleFullscreen(); }},
        {Qt::Key_Escape, [this] { if (m_fullscreen) toggleFullscreen(); }},
        {Qt::Key_Up, [this] { stepVolume(+1); }},
        {Qt::Key_Down, [this] { stepVolume(-1); }},
        {Qt::Key_Right, [this] { seekRelative(m_config.get("playback.seek_step", 10).toDouble()); }},
        {Qt::Key_Left, [this] { seekRelative(-m_config.get("playback.seek_step", 10).toDouble()); }},
        {Qt::Key_M, [this] { toggleMute(); }},
        {Qt::Key_N, [this] { next(); }},
        {Qt::Key_P, [this] { prev(); }},
        {QKeySequence::Open, [this] { openFileDialog(); }},
        {QKeySequence("Ctrl+Q"), [this] { close(); }},
        {QKeySequence("Ctrl+,"), [this] { openSettings(); }},
        {QKeySequence("Ctrl+U"), [this] { openUrlDialog(); }},
        {QKeySequence("Ctrl+T"), [this] { openTorrentDialog(); }},
        {QKeySequence("Ctrl+Shift+S"), [this] { openSubtitleSearch(); }},
        {QKeySequence("Ctrl+Y"), [this] { openYouTube(); }},
        {Qt::Key_Home, [this] { stop(); }},
        {Qt::Key_L, [this] { togglePlaylist(); }},
        {Qt::Key_O, [this] { showOsdInfo(); }},
        {Qt::Key_S, [this] { cycleTrack("sub"); }},
        {Qt::Key_A, [this] { cycleTrack("audio"); }},
        {Qt::Key_R, [this] { restartFromBeginning(); }},
    };
    for (const auto &[key, handler] : shortcuts) {
        auto *s = new QShortcut(key, this);
        s->setContext(Qt::WindowShortcut);
        connect(s, &QShortcut::activated, this, handler);
    }
}

void MainWindow::registerActions()
{
    // Lambde se izvršavaju tek pri pozivu
    m_actions = {
        {"play_pause", "Play / Pauza", [this] { playPauseWithOsd(); }},
        {"stop", "Stop", [this] { stop(); }},
        {"next", "Sledeća stavka", [this] { next(); }},
        {"prev", "Prethodna stavka", [this] { prev(); }},
        {"seek_forward", "Napred (korak)", [this] { seekRelative(m_config.get("playback.seek_step", 10).toDouble()); }},
        {"seek_backward", "Nazad (korak)", [this] { seekRelative(-m_config.get("playback.seek_step", 10).toDouble()); }},
        {"seek_forward_big", "Napred +60s", [this] { seekRelative(60); }},
        {"seek_backward_big", "Nazad -60s", [this] { seekRelative(-60); }},
        {"volume_up", "Pojačaj", [this] { stepVolume(+1); }},
        {"volume_down", "Utišaj", [this] { stepVolume(-1); }},
        {"mute", "Mute", [this] { toggleMute(); }},
        {"fullscreen", "Fullscreen", [this] { toggleFullscreen(); }},
        {"escape", "Izađi iz fullscreen-a", [this] { if (m_fullscreen) toggleFullscreen(); }},
        {"toggle_playlist", "Prikaži/sakrij playlist", [this] { togglePlaylist(); }},
        {"osd_info", "OSD info", [this] { showOsdInfo(); }},
        {"subtitle_cycle", "Sledeći titl", [this] { cycleTrack("sub"); }},
        {"audio_cycle", "Sledeći audio track", [this] { cycleTrack("audio"); }},
        {"speed_up", "Brzina +", [this] { stepSpeed(+1); }},
        {"speed_down", "Brzina -", [this] { stepSpeed(-1); }},
        {"speed_reset", "Brzina 1.0x", [this] { setSpeedOsd(1.0); }},
        {"subtitle_search", "Pretraga titlova", [this] { openSubtitleSearch(); }},
        {"open_file", "Otvori fajl", [this] { openFileDialog(); }},
        {"restart", "Od početka", [this] { restartFromBeginning(); }},
    };
}

bool MainWindow::runAction(const QString &name)
{
    // Da gamepad ne pauzira film dok kucaš u pretrazi titlova
    if (QApplication::activeModalWidget())
        return false;
    for (const Action &a : std::as_const(m_actions))
        if (a.name == name) {
            a.run();
            return true;
        }
    qWarning() << "Nepoznata akcija:" << name;
    return false;
}

QList<QPair<QString, QString>> MainWindow::actions() const
{
    QList<QPair<QString, QString>> out;
    for (const Action &a : m_actions)
        out.append({a.name, a.label});
    return out;
}

bool MainWindow::canNext() const { return m_playlistCurrent + 1 < m_playlist->count(); }

void MainWindow::seekTo(double seconds)
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    const double dur = m_engine->duration();
    const double target = std::clamp(seconds, 0.0, dur > 0 ? dur : seconds);
    m_engine->seek(target);
    m_overlay->showSeek(target, dur);
}

void MainWindow::setVolumeFromRemote(int volume)
{
    m_engine->setVolume(volume);   // engine sam ograničava na 0..volume-max
    m_controls->setVolume(m_engine->volume());
    m_overlay->showVolume(m_engine->volume());
}

void MainWindow::applyTheme(const QString &theme)
{
    setStyleSheet(getStylesheet(theme));
    m_overlay->setThemeColors(theme);
    m_controls->setProgressColors(getTheme(theme));
    qInfo() << "Primenjena tema:" << theme;
}

void MainWindow::bringToFront()
{
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    show();
    raise();
    activateWindow();
}

// ═══════════════════════════════════════════
//  FAJLOVI
// ═══════════════════════════════════════════

void MainWindow::openArgs(const QStringList &args)
{
    if (args.isEmpty())
        return;
    loadFile(args.first());
    if (args.size() > 1)
        addToPlaylist(args.mid(1));
}

void MainWindow::loadFile(const QString &path)
{
    // Titl — učitaj na trenutni video, NE menjaj trenutni fajl
    if (isSubtitleFile(path)) {
        onSubtitleDropped(path);
        return;
    }
    // Torrent — trenutni fajl postaje video kad buffer bude spreman
    if (TorrentEngine::isTorrentSource(path)) {
        startTorrent(path);
        return;
    }
    const QString ext = QFileInfo(path).suffix().toLower();
    if ((ext == "m3u" || ext == "m3u8") && !isUrl(path)) {
        const QStringList entries = PlaylistPanel::parseM3u(path);
        if (entries.isEmpty()) {
            qWarning() << "M3U playlist je prazan:" << path;
            return;
        }
        onFilesAdded(entries);
        m_config.addRecentFile(path);
        m_config.save();
        refreshWelcome();
        return;
    }

    saveResumePosition(true);   // zapamti fajl koji napuštamo
    if (!m_engine->load(path)) {
        qWarning() << "Neuspešno učitavanje:" << path << m_engine->lastError();
        return;
    }
    m_currentFile = path;
    m_library->recordPlay(path);
    m_pendingResume = m_config.get("playback.resume_playback", true).toBool() ? path : QString();
    m_video->hideDropZone();
    if (!m_torrent->isActive())
        m_controls->setBufferRatio(0.0);
    const QString name = QFileInfo(path).fileName();
    m_titleBar->setTitle("WavePlayer - " + name);
    m_overlay->showTitle(name);
    m_config.addRecentFile(path);
    m_config.save();
    refreshWelcome();
    setFocus();
}

void MainWindow::addToPlaylist(const QStringList &paths)
{
    for (const QString &p : paths)
        isSubtitleFile(p) ? onSubtitleDropped(p) : m_playlist->addPath(p);
}

void MainWindow::onFilesAdded(const QStringList &paths)
{
    const int firstNew = m_playlist->count();
    addToPlaylist(paths);
    if (m_engine->state() == PlaybackState::Stopped && m_playlist->count() > firstNew)
        onPlaylistItem(firstNew);
}

void MainWindow::onPlaylistItem(int index)
{
    const QString path = m_playlist->path(index);
    if (path.isEmpty())
        return;
    m_playlistCurrent = index;
    m_playlist->setCurrent(index);
    loadFile(path);
}

void MainWindow::onSubtitleDropped(const QString &path)
{
    if (m_engine->loadSubtitle(path))
        m_overlay->showTitle("Titl: " + QFileInfo(path).fileName());
    else
        m_overlay->showTitle("❌ Titl nije učitan: " + QFileInfo(path).fileName(), 4000);
}

void MainWindow::openFileDialog()
{
    const QString path = QFileDialog::getOpenFileName(this, "Open Media File", QString(), MEDIA_FILTER);
    if (!path.isEmpty())
        loadFile(path);
}

void MainWindow::openUrlDialog()
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, "Mrežni stream", "Unesi URL (http, https, rtsp):",
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (ok && !text.isEmpty())
        loadFile(text);
}

void MainWindow::openTorrentDialog()
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, "Torrent", "Unesi magnet link ili ostavi prazno za .torrent fajl:",
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok)
        return;
    if (!text.isEmpty()) {
        startTorrent(text);
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, "Otvori .torrent", QString(),
                                                      "Torrent Files (*.torrent);;All Files (*)");
    if (!path.isEmpty())
        startTorrent(path);
}

bool MainWindow::confirmTorrentNotice()
{
    if (m_config.get("torrent.notice_accepted", false).toBool())
        return true;
    TorrentNoticeDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (dlg.dontShowAgain()) {
        m_config.set("torrent.notice_accepted", true);
        m_config.save();
    }
    return true;
}

void MainWindow::startTorrent(const QString &source)
{
    if (!confirmTorrentNotice()) {
        m_overlay->showTitle("Torrent otkazan");
        return;
    }
    m_torrent->applyConfig(m_config);
    if (!m_torrent->addTorrent(source)) {
        // OSD se ne vidi dok mpv nema video — zato dijalog
        QMessageBox::warning(this, "Torrent", "Torrent nije učitan: " + m_torrent->status().errorMessage);
        return;
    }
    m_overlay->showTitle("🧲 Torrent učitan — buffering...");
    m_torrentOverlay->updateStatus(m_torrent->status());
}

void MainWindow::playTorrentFile(const QString &videoPath)
{
    qInfo() << "Pokrećem torrent video:" << videoPath;
    if (QFileInfo(videoPath).size() <= 0) {
        qWarning() << "Torrent video fajl nedostupan:" << videoPath;
        return;
    }
    m_overlay->showTitle("▶ Torrent stream spreman!");
    loadFile(videoPath);
    m_torrent->setStreaming();
}

void MainWindow::updateTorrentStatus()
{
    if (!m_torrent->isActive()) {
        m_torrentOverlay->hide();
        return;
    }
    const TorrentStatus &st = m_torrent->status();
    m_torrentOverlay->updateStatus(st);
    m_controls->setBufferRatio(st.progress);   // koliko je fajla preuzeto — u seek baru
    if (st.state == TorrentState::Streaming && m_engine->duration() > 0)
        m_torrent->updatePlaybackPosition(m_engine->position(), m_engine->duration());
}

void MainWindow::loadSubtitleDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this, "Učitaj titlove", QFileInfo(m_currentFile).isFile() ? QFileInfo(m_currentFile).absolutePath() : QString(), "Subtitles (*.srt *.ass *.ssa *.sub *.vtt *.idx *.sup *.smi);;All Files (*)");
    if (!path.isEmpty())
        onSubtitleDropped(path);
}

void MainWindow::refreshWelcome()
{
    m_video->welcome()->setRecentFiles(m_config.recentFiles(), m_resume.allProgress());
}

// ═══════════════════════════════════════════
//  REPRODUKCIJA
// ═══════════════════════════════════════════

void MainWindow::playPauseWithOsd()
{
    // togglePause vraća OČEKIVANO stanje — mpv ga potvrđuje asinhrono
    const auto s = m_engine->togglePause();
    if (s == PlaybackState::Playing)
        m_overlay->showPlay();
    else if (s == PlaybackState::Paused)
        m_overlay->showPause();
}

void MainWindow::stop()
{
    saveResumePosition(true);
    m_engine->stop();
    m_controls->reset();
    m_video->showDropZone();
    refreshWelcome();
}

void MainWindow::next()
{
    const int count = m_playlist->count();
    if (m_playlistCurrent + 1 < count)
        onPlaylistItem(m_playlistCurrent + 1);
    else if (count > 0 && m_config.get("playback.loop_mode", 0).toInt() == 1)
        onPlaylistItem(0);   // "Ponovi playlist"
}

void MainWindow::prev()
{
    if (m_playlistCurrent > 0)
        onPlaylistItem(m_playlistCurrent - 1);
}

void MainWindow::seekRelative(double seconds)
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    const double dur = m_engine->duration();
    const double target = std::clamp(m_engine->position() + seconds, 0.0, std::max(0.0, dur));
    m_engine->seek(target);
    m_overlay->showSeek(target, dur);
}

void MainWindow::stepVolume(int direction)
{
    m_engine->setVolume(m_engine->volume() + direction * m_config.get("audio.volume_step", 5).toInt());
    m_controls->setVolume(m_engine->volume());
    m_overlay->showVolume(m_engine->volume());
}

void MainWindow::toggleMute()
{
    const bool muted = !m_engine->muted();
    m_engine->setMuted(muted);
    m_controls->setMuted(muted);
    m_overlay->showVolume(m_engine->volume(), muted);
}

void MainWindow::stepSpeed(int direction)
{
    static const QList<double> steps = {0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0};
    int idx = 0;
    for (int i = 1; i < steps.size(); ++i)
        if (std::abs(steps[i] - m_engine->speed()) < std::abs(steps[idx] - m_engine->speed()))
            idx = i;
    setSpeedOsd(steps[std::clamp(idx + direction, 0, int(steps.size()) - 1)]);
}

void MainWindow::setSpeedOsd(double speed)
{
    m_engine->setSpeed(speed);
    m_overlay->showSpeed(m_engine->speed());
}

void MainWindow::showOsdInfo()
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    const double pos = m_engine->position(), dur = m_engine->duration();
    QStringList lines;
    const QString title = QFileInfo(m_currentFile).fileName();
    if (!title.isEmpty())
        lines << title;
    lines << QString("%1 / %2  (%3%)").arg(formatTime(pos), formatTime(dur)).arg(dur > 0 ? pos / dur * 100 : 0, 0, 'f', 1);
    if (m_engine->videoWidth() > 0 && m_engine->videoHeight() > 0)
        lines << QString("%1×%2").arg(m_engine->videoWidth()).arg(m_engine->videoHeight());
    QString vol = m_engine->muted() ? "🔇 Muted" : QString("🔊 %1%").arg(m_engine->volume());
    if (m_engine->speed() != 1.0)
        vol += QString("  ⚡ %1x").arg(m_engine->speed());
    lines << vol;
    m_overlay->showInfo(lines.join('\n'));
}

void MainWindow::setTrack(const QString &type, int id)
{
    m_engine->setTrack(type, id);
    const bool sub = type == "sub";
    if (sub && id == 0) {
        m_overlay->showTitle("Titlovi isključeni");
        return;
    }
    QString name = QString("Track %1").arg(id);
    for (const Track &t : m_engine->tracks(type))
        if (t.id == id)
            name = t.name;
    m_overlay->showTitle((sub ? "Titl: " : "Audio: ") + name);
}

void MainWindow::cycleTrack(const QString &type)
{
    // Titlovi: Isključeno → 1 → 2 → ... → Isključeno; audio: samo kroz trake
    QList<int> order;
    if (type == "sub")
        order << 0;
    for (const Track &t : m_engine->tracks(type))
        order << t.id;
    if (type == "sub" && order.size() == 1) {
        m_overlay->showTitle("Nema titlova");
        return;
    }
    if (type == "audio" && order.size() < 2) {
        m_overlay->showTitle(order.isEmpty() ? "Nema audio track-ova" : "Samo jedan audio track");
        return;
    }
    const int idx = order.indexOf(m_engine->currentTrack(type));
    setTrack(type, order[(idx + 1) % order.size()]);
}

void MainWindow::restartFromBeginning()
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    m_pendingResume.clear();
    m_engine->seek(0.0);
    if (!m_currentFile.isEmpty())
        m_resume.remove(m_currentFile);
    m_overlay->showTitle("⏮ Od početka", 2000);
}

void MainWindow::resetVideoSettings()
{
    m_engine->setAspectRatio("auto");
    m_engine->setZoom(0.0);
    m_engine->setPan(0.0, 0.0);
    m_engine->setRotation(0);
    for (const char *prop : {"brightness", "contrast", "saturation", "gamma", "hue"})
        m_engine->setVideoEq(prop, 0);
    m_overlay->showTitle("Video reset");
}

// ═══════════════════════════════════════════
//  ENGINE DOGAĐAJI
// ═══════════════════════════════════════════

void MainWindow::onStateChanged(PlaybackState state) { m_controls->setPlaying(state == PlaybackState::Playing); }

void MainWindow::onDurationChanged(double duration)
{
    m_controls->setDuration(duration);
    applyPendingResume(duration);
}

void MainWindow::onEndOfFile()
{
    qInfo() << "EOF → sledeća stavka u playlisti";
    if (!m_currentFile.isEmpty()) {
        m_resume.remove(m_currentFile);   // odgledano do kraja
        m_resume.flush(true);
    }
    next();
}

void MainWindow::updatePosition()
{
    if (m_engine->state() != PlaybackState::Playing)
        return;
    m_controls->setPosition(m_engine->position());
    if (++m_resumeTick >= 50) {   // ~5 s (na disk najviše na 10 s)
        m_resumeTick = 0;
        saveResumePosition();
    }
}

// ═══════════════════════════════════════════
//  RESUME
// ═══════════════════════════════════════════

void MainWindow::saveResumePosition(bool flush)
{
    // m_pendingResume: fajl je tek učitan, pozicija još nije prava
    if (m_currentFile.isEmpty() || !m_pendingResume.isEmpty() || m_engine->state() == PlaybackState::Stopped) {
        if (flush)
            m_resume.flush(true);
        return;
    }
    if (m_engine->duration() > 0) {
        m_resume.update(m_currentFile, m_engine->position(), m_engine->duration());
        m_library->updatePosition(m_currentFile, m_engine->position(), m_engine->duration());
    }
    m_resume.flush(flush);
    if (flush)
        m_library->saveIfDirty();
}

void MainWindow::applyPendingResume(double duration)
{
    const QString path = m_pendingResume;
    if (path.isEmpty() || path != m_currentFile || duration <= 0)
        return;
    m_pendingResume.clear();
    const auto saved = m_resume.get(path);
    if (!saved || saved->first <= 0 || ResumeStore::isFinished(saved->first, duration))
        return;
    const double target = std::max(0.0, saved->first - 3.0);   // par sekundi unazad, za kontekst
    m_engine->seek(target);
    qInfo() << "Resume:" << QFileInfo(path).fileName() << "od" << formatTime(target);
    m_overlay->showTitle(QString("▶ Nastavljam od %1  —  R za početak").arg(formatTime(target)), 4000);
}

// ═══════════════════════════════════════════
//  PROZOR
// ═══════════════════════════════════════════

void MainWindow::toggleFullscreen()
{
    m_fullscreen = !m_fullscreen;
    QWidget *central = centralWidget();
    if (m_fullscreen) {
        m_preFsGeometry = geometry();
        m_titleBar->setVisible(false);
        m_controls->setVisible(false);
        central->setStyleSheet("#centralFrame { border: none; border-radius: 0px; }");
        setWindowFlags(Qt::Window);
        showFullScreen();
    } else {
        m_titleBar->setVisible(true);
        m_controls->setVisible(true);
        central->setStyleSheet(QString());
        setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
        showNormal();
        setGeometry(m_preFsGeometry);
        show();
    }
    m_controls->setFullscreenIcon(m_fullscreen);
    m_overlay->setFullscreen(m_fullscreen);
    setFocus();
}

void MainWindow::togglePlaylist()
{
    m_playlist->setVisible(!m_playlist->isVisible());
    m_controls->setPlaylistChecked(m_playlist->isVisible());
}

void MainWindow::openSettings(int page)
{
    const QString oldTheme = m_config.get("ui.theme", "midnight_red").toString();
    SettingsDialog dialog(m_config, this, SettingsDialog::Page(page));
    dialog.setStyleSheet(getStylesheet(oldTheme));
    connect(&dialog, &SettingsDialog::themeChanged, this, &MainWindow::applyTheme);
    if (dialog.exec() != QDialog::Accepted) {
        applyTheme(oldTheme);
        return;
    }
    applyTheme(m_config.get("ui.theme", "midnight_red").toString());
    m_engine->applyEngineConfig(m_config);
    m_engine->applySubtitleConfig(&m_config);
    m_torrent->applyConfig(m_config);
}

void MainWindow::openSubtitleSearch()
{
    if (m_currentFile.isEmpty()) {
        m_overlay->showTitle("Prvo učitaj video fajl");
        return;
    }
    SubtitleSearchDialog dialog(m_config, m_currentFile, this);
    connect(&dialog, &SubtitleSearchDialog::settingsRequested, this, [this] { openSettings(SettingsDialog::Addons); });
    if (dialog.exec() == QDialog::Accepted && !dialog.downloadedPath().isEmpty())
        onSubtitleDropped(dialog.downloadedPath());
}

void MainWindow::showMovieMetadata()
{
    if (m_currentFile.isEmpty()) {
        m_overlay->showTitle("Prvo učitaj video fajl");
        return;
    }
    TmdbDialog dialog(m_config, m_currentFile, this);
    dialog.exec();
}

void MainWindow::showContextMenu(const QPoint &pos)
{
    const Theme c = getTheme(m_config.get("ui.theme", "midnight_red").toString());
    QMenu menu(this);
    menu.setStyleSheet(QString("QMenu { background-color: %1; color: %2; border: 1px solid %3; border-radius: 8px;"
                               " padding: 6px 0; font-size: 13px; }"
                               "QMenu::item { padding: 8px 24px 8px 16px; }"
                               "QMenu::item:selected { background-color: %4; color: white; }"
                               "QMenu::separator { height: 1px; background: %3; margin: 4px 12px; }"
                               "QMenu::item:disabled { color: %5; }")
                           .arg(c["bg_secondary"], c["text_primary"], c["border"], c["accent"], c["text_muted"]));

    QMenu *addons = menu.addMenu("🧩  Dodaci");
    addons->addAction("🔍  Pretraga titlova", this, &MainWindow::openSubtitleSearch);
    addons->addAction("🎬  Metapodaci filma", this, &MainWindow::showMovieMetadata);
    addons->addAction(m_gamepad->deviceName().isEmpty() ? "🎮  Gamepad..." : "🎮  Gamepad  (" + m_gamepad->deviceName() + ")...",
                      this, [this] { m_gamepad->configure(actions(), this); });
    addons->addAction("▶  YouTube...", this, &MainWindow::openYouTube);
    addons->addAction("📚  Medijska biblioteka...", this, &MainWindow::openLibrary);
    for (WavePlugin *p : m_plugins->active())
        if (!p->menuLabel().isEmpty())
            addons->addAction(p->menuLabel(), this, [this, p] { p->trigger(this); });
    addons->addSeparator();
    addons->addAction("🧩  Plugini...", this, [this] { m_plugins->showDialog(this); });
    addons->addAction("⚙  Podešavanja dodataka...", this, [this] { openSettings(SettingsDialog::Addons); });
    menu.addSeparator();

    menu.addAction("📂  Otvori fajl...", this, &MainWindow::openFileDialog);
    menu.addAction("💬  Učitaj titlove...", this, &MainWindow::loadSubtitleDialog);
    menu.addAction("🧲  Otvori magnet / torrent...", this, &MainWindow::openTorrentDialog);
    menu.addAction("🌐  Otvori URL stream...", this, &MainWindow::openUrlDialog);
    menu.addSeparator();
    menu.addAction(m_engine->state() == PlaybackState::Playing ? "⏸  Pauza" : "▶  Play", this,
                   [this] { m_engine->togglePause(); });
    menu.addAction("⏹  Stop", this, &MainWindow::stop);
    menu.addSeparator();

    // Titlovi / audio
    auto trackMenu = [&](const QString &title, const QString &type, const QString &empty) {
        QMenu *sub = menu.addMenu(title);
        const QList<Track> tracks = m_engine->tracks(type);
        if (tracks.isEmpty()) {
            sub->addAction(empty)->setEnabled(false);
            return;
        }
        const int current = m_engine->currentTrack(type);
        if (type == "sub") {
            QAction *off = sub->addAction("Isključi", this, [this] { setTrack("sub", 0); });
            off->setCheckable(true);
            off->setChecked(current == 0);
            sub->addSeparator();
        }
        for (const Track &t : tracks) {
            QAction *a = sub->addAction(t.name, this, [this, type, id = t.id] { setTrack(type, id); });
            a->setCheckable(true);
            a->setChecked(t.id == current);
        }
    };
    trackMenu("💬  Titlovi", "sub", "Nema titlova");
    trackMenu("🔊  Audio", "audio", "Nema track-ova");
    menu.addSeparator();

    QMenu *seek = menu.addMenu("⏩  Preskoči");
    for (int s : {-60, -10, 10, 30, 60})
        seek->addAction(QString("%1%2s").arg(s > 0 ? "+" : "").arg(s), this, [this, s] { seekRelative(s); });

    QMenu *speed = menu.addMenu("⚡  Brzina");
    for (double s : {0.5, 0.75, 1.0, 1.25, 1.5, 2.0})
        speed->addAction(QString("%1x%2").arg(s).arg(std::abs(s - m_engine->speed()) < 0.01 ? "  ✓" : ""), this,
                         [this, s] { setSpeedOsd(s); });
    menu.addSeparator();

    // ── Video ──
    QMenu *video = menu.addMenu("🖥  Video");
    QMenu *ar = video->addMenu("Aspect Ratio");
    for (const QString &r : {"auto", "16:9", "16:10", "4:3", "2.35:1", "1.85:1", "21:9", "1:1"})
        ar->addAction(r == "auto" ? "Auto" : r, this, [this, r] {
            m_engine->setAspectRatio(r);
            m_overlay->showTitle("Aspect: " + r);
        });
    QMenu *zoom = video->addMenu("Zoom");
    for (const auto &[label, z] : QList<QPair<QString, double>>{{"Normalan", 0.0}, {"+10%", 0.1}, {"+25%", 0.22},
                                                                 {"+50%", 0.41}, {"+100%", 0.7}, {"-10%", -0.1},
                                                                 {"-25%", -0.22}, {"-50%", -0.41}})
        zoom->addAction(label, this, [this, z = z] { m_engine->setZoom(z); });
    QMenu *rot = video->addMenu("Rotacija");
    for (const auto &[label, deg] : QList<QPair<QString, int>>{{"0° (normalno)", 0}, {"90° CW", 90}, {"180°", 180}, {"270° CCW", 270}})
        rot->addAction(label, this, [this, deg = deg] { m_engine->setRotation(deg); });
    video->addSeparator();
    QAction *deint = video->addAction("Deinterlace");
    deint->setCheckable(true);
    deint->setChecked(m_engine->deinterlace());
    connect(deint, &QAction::triggered, m_engine, &MpvEngine::setDeinterlace);
    video->addSeparator();
    QMenu *eq = video->addMenu("Podešavanja slike");
    for (const auto &[prop, name] : QList<QPair<QString, QString>>{{"brightness", "Svetlina"}, {"contrast", "Kontrast"},
                                                                    {"saturation", "Saturacija"}, {"gamma", "Gamma"}, {"hue", "Nijansa"}}) {
        const int cur = m_engine->videoEq(prop);
        QMenu *pm = eq->addMenu(QString("%1  [%2]").arg(name).arg(cur));
        for (const auto &[label, v] : QList<QPair<QString, int>>{{"Reset (0)", 0}, {"+10", cur + 10}, {"+5", cur + 5},
                                                                  {"-5", cur - 5}, {"-10", cur - 10}})
            pm->addAction(label, this, [this, prop = prop, v = v] { m_engine->setVideoEq(prop, v); });
    }
    video->addSeparator();
    video->addAction("Reset sve video opcije", this, &MainWindow::resetVideoSettings);
    video->addSeparator();
    QMenu *ss = video->addMenu("Screenshot");
    ss->addAction("Sa titlovima", this, [this] { m_engine->screenshot("subtitles"); });
    ss->addAction("Bez titlova", this, [this] { m_engine->screenshot("video"); });
    menu.addSeparator();

    menu.addAction(m_fullscreen ? "🗗  Izađi iz fullscreen-a" : "⛶  Fullscreen", this, &MainWindow::toggleFullscreen);
    QAction *pl = menu.addAction("☰  Playlist", this, &MainWindow::togglePlaylist);
    pl->setCheckable(true);
    pl->setChecked(m_playlist->isVisible());
    menu.addSeparator();
    menu.addAction("⚙  Podešavanja...", this, [this] { openSettings(); });
    menu.addAction("ℹ  O programu...", this, [this] {
        AboutDialog dlg(this);
        dlg.exec();
    });

    menu.exec(m_video->mapToGlobal(pos));
}

void MainWindow::loadSettings()
{
    resize(m_config.get("window.width", 1280).toInt(), m_config.get("window.height", 720).toInt());
    move(m_config.get("window.x", 100).toInt(), m_config.get("window.y", 100).toInt());
    m_controls->setVolume(m_config.get("audio.volume", 100).toInt());
    // Playlist se ne vraća pri pokretanju — otvara se po potrebi (L)
}

void MainWindow::saveSettings()
{
    m_config.set("window.width", width());
    m_config.set("window.height", height());
    m_config.set("window.x", x());
    m_config.set("window.y", y());
    m_config.set("audio.volume", m_engine->volume());
    m_config.save();
}

MainWindow::~MainWindow()
{
    delete m_plugins;
    delete m_pluginHost;
    delete m_library;
}

void MainWindow::openYouTube()
{
    YouTubeDialog dlg(m_config, this);
    auto applyQuality = [this, &dlg] {
        m_engine->setProp("ytdl-format", dlg.qualityFormat());
        m_config.save();
    };
    connect(&dlg, &YouTubeDialog::playRequested, this, [this, &dlg, applyQuality](const QString &url) {
        applyQuality();
        loadFile(url);
        m_overlay->showTitle("▶ YouTube [" + dlg.qualityLabel() + "]", 2500);
    });
    connect(&dlg, &YouTubeDialog::addRequested, this, [this, applyQuality](const QStringList &urls) {
        applyQuality();
        onFilesAdded(urls);
    });
    dlg.exec();
}

void MainWindow::openLibrary()
{
    LibraryDialog dlg(*m_library, this);
    connect(&dlg, &LibraryDialog::playRequested, this, &MainWindow::loadFile);
    dlg.exec();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    saveResumePosition(true);
    saveSettings();
    m_updateTimer->stop();
    m_overlay->close();
    m_plugins->shutdownAll();
    m_library->saveIfDirty();
    m_torrent->shutdown();
    m_engine->shutdown();
    QMainWindow::closeEvent(e);
}
