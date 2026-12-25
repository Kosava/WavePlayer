#include "mainwindow.h"
#include "i18n.h"
#include "mediautil.h"
#include <QMouseEvent>
#include <QUrl>
#include "frameless.h"
#include "aboutdialog.h"
#include "controls.h"
#include "gamepad.h"
#include "librarydialog.h"
#include "medialibrary.h"
#include "mpris.h"
#include "mpvengine.h"
#include "overlay.h"
#include "playerlogic.h"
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
#include <QRandomGenerator>
#include <QShortcut>
#include <QTimer>
#include <QTime>
#include <QVBoxLayout>
#include <cmath>

static QString mediaFilter()
{
    return tx("Mediji") + " (*.mp4 *.mkv *.avi *.mov *.wmv *.flv *.webm *.mp3 *.flac *.ogg *.wav *.m4a);;"
           + tx("Plejliste") + " (*.m3u *.m3u8);;" + tx("Svi fajlovi") + " (*)";
}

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
                {"muted", e->muted()}, {"speed", e->speed()}, {"width", e->videoWidth()}, {"height", e->videoHeight()},
                {"subtitle", m_w->subtitleChoice()["path"].toString()}};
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
    setUiLanguage(m_config.get("ui.language", "auto").toString());   // pre prvog teksta
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMinimumSize(800, 500);
    setFocusPolicy(Qt::StrongFocus);

    m_engine = new MpvEngine(this);
    m_overlay = new OsdOverlay(m_engine, this);
    m_torrent = new TorrentEngine(this);
    m_torrent->applyConfig(m_config);
    setupUi();
    Frameless::install(this, m_titleBar, true);
    m_torrentOverlay = new TorrentOverlay(m_video);
    connect(m_torrent, &TorrentEngine::readyToPlay, this, &MainWindow::playTorrentFile);
    connect(m_torrent, &TorrentEngine::statusUpdated, this, &MainWindow::updateTorrentStatus);

    connect(m_engine, &MpvEngine::fileLoaded, this, &MainWindow::mediaLoaded);
    connect(m_engine, &MpvEngine::stateChanged, this, &MainWindow::onStateChanged);
    connect(m_engine, &MpvEngine::durationChanged, this, &MainWindow::onDurationChanged);
    connect(m_engine, &MpvEngine::endOfFile, this, &MainWindow::onEndOfFile);
    connect(m_engine, &MpvEngine::errorOccurred, this, [this](const QString &msg) {
        qWarning() << "Engine greška";
        m_overlay->showTitle("❌ " + msg, 4000);
    });

    setupShortcuts();
    registerActions();
    m_video->mouseArea()->installEventFilter(this);
    m_infoTimer = new QTimer(this);
    connect(m_infoTimer, &QTimer::timeout, this, &MainWindow::refreshOsdInfo);
    m_barTimer = new QTimer(this);
    m_barTimer->setInterval(24);
    connect(m_barTimer, &QTimer::timeout, this, [this] {
        const double goal = m_barVisible ? 1. : 0.;
        m_barOpacity = qBound(0., m_barOpacity + (m_barVisible ? .2 : -.15), 1.);
        if (m_barOpacity == goal) m_barTimer->stop();
        if (m_barOpacity > 0) paintCinema();
        else m_engine->cinemaOverlay({}, 0);
    });
    m_updateTimer = new QTimer(this);
    connect(m_updateTimer, &QTimer::timeout, this, &MainWindow::updatePosition);
    m_updateTimer->start(100);
    m_hideTimer = new QTimer(this);
    m_hideTimer->setSingleShot(true);
    connect(m_hideTimer, &QTimer::timeout, this, &MainWindow::autoHide);
    connect(m_video, &VideoWidget::mouseMoved, this, &MainWindow::onMouseActivity);

    loadSettings();
    if (m_engine->initialize(Frameless::wayland() ? 0 : m_video->windowId(), mpvVideoOutput(m_config.get("engine.vo", "gpu").toString()))) {
        if (Frameless::wayland()) m_video->attachRenderer(m_engine->handle());
        m_engine->applyEngineConfig(m_config);
        m_engine->applySubtitleConfig(&m_config);
        m_engine->setVolume(m_config.get("audio.volume", 100).toInt());
        m_engine->setSpeed(m_config.get("playback.speed", 1.0).toDouble());
        m_controls->setSpeed(m_engine->speed());
    }
    applyUiConfig();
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
    m_controls->hide();

    connect(m_controls, &ControlBar::playPauseClicked, this, [this] { m_engine->togglePause(); });
    connect(m_controls, &ControlBar::stopClicked, this, &MainWindow::stop);
    connect(m_controls, &ControlBar::seekRequested, this, &MainWindow::seekTo);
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
    connect(welcome, &WelcomeWidget::settingsRequested, this, [this] { openSettings(); });
    connect(welcome, &WelcomeWidget::playlistRequested, this, &MainWindow::togglePlaylist);
    connect(welcome, &WelcomeWidget::openFileRequested, this, &MainWindow::openFileDialog);
    connect(welcome, &WelcomeWidget::openTorrentRequested, this, &MainWindow::openTorrentDialog);
    connect(welcome, &WelcomeWidget::openUrlRequested, this, &MainWindow::openUrlDialog);
    connect(welcome, &WelcomeWidget::fileSelected, this, &MainWindow::loadFile);
    connect(welcome, &WelcomeWidget::clearRecentRequested, this, [this] {
        m_config.clearRecentFiles();
        m_config.save();
    });

    connect(m_playlist, &PlaylistPanel::closeRequested, this, &MainWindow::togglePlaylist);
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
        {Qt::Key_I, [this] { showOsdInfo(); }},
        {Qt::Key_S, [this] { cycleTrack("sub"); }},
        {Qt::Key_A, [this] { cycleTrack("audio"); }},
        {Qt::Key_R, [this] { restartFromBeginning(); }},
    };
    for (const auto &[key, handler] : shortcuts) {
        auto *s = new QShortcut(key, this);
        s->setContext(Qt::WindowShortcut);
        if (key == QKeySequence(Qt::Key_I) || key == QKeySequence(Qt::Key_O))
            s->setAutoRepeat(false);
        connect(s, &QShortcut::activated, this, handler);
    }
}

void MainWindow::registerActions()
{
    // Lambde se izvršavaju tek pri pozivu
    m_actions = {
        {"play_pause", tx("Play / Pauza"), [this] { playPauseWithOsd(); }},
        {"stop", tx("Stop"), [this] { stop(); }},
        {"next", tx("Sledeća stavka"), [this] { next(); }},
        {"prev", tx("Prethodna stavka"), [this] { prev(); }},
        {"seek_forward", tx("Napred (korak)"), [this] { seekRelative(m_config.get("playback.seek_step", 10).toDouble()); }},
        {"seek_backward", tx("Nazad (korak)"), [this] { seekRelative(-m_config.get("playback.seek_step", 10).toDouble()); }},
        {"seek_forward_big", tx("Napred +60s"), [this] { seekRelative(60); }},
        {"seek_backward_big", tx("Nazad -60s"), [this] { seekRelative(-60); }},
        {"volume_up", tx("Pojačaj"), [this] { stepVolume(+1); }},
        {"volume_down", tx("Utišaj"), [this] { stepVolume(-1); }},
        {"mute", tx("Mute"), [this] { toggleMute(); }},
        {"fullscreen", tx("Fullscreen"), [this] { toggleFullscreen(); }},
        {"escape", tx("Izađi iz fullscreen-a"), [this] { if (m_fullscreen) toggleFullscreen(); }},
        {"toggle_playlist", tx("Prikaži/sakrij playlist"), [this] { togglePlaylist(); }},
        {"osd_info", tx("OSD info"), [this] { showOsdInfo(); }},
        {"subtitle_cycle", tx("Sledeći titl"), [this] { cycleTrack("sub"); }},
        {"audio_cycle", tx("Sledeći audio track"), [this] { cycleTrack("audio"); }},
        {"speed_up", tx("Brzina +"), [this] { stepSpeed(+1); }},
        {"speed_down", tx("Brzina -"), [this] { stepSpeed(-1); }},
        {"speed_reset", tx("Brzina 1.0x"), [this] { setSpeedOsd(1.0); }},
        {"subtitle_search", tx("Pretraga titlova"), [this] { openSubtitleSearch(); }},
        {"open_file", tx("Otvori fajl"), [this] { openFileDialog(); }},
        {"restart", tx("Od početka"), [this] { restartFromBeginning(); }},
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

bool MainWindow::canNext() const
{
    return nextPlaylistIndex(m_playlist->currentIndex(), m_playlist->count(), m_config.get("playback.loop_mode", 0).toInt() == 1,
                             m_config.get("playback.shuffle", false).toBool(), 0) >= 0;
}

bool MainWindow::canPrev() const { return m_playlist->currentIndex() > 0; }

void MainWindow::seekTo(double seconds)
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    const double dur = m_engine->duration();
    const double target = std::clamp(seconds, 0.0, dur > 0 ? dur : seconds);
    m_resumeFloor = 0;
    m_engine->seek(target);
    if (m_fullscreen) onMouseActivity();
}

void MainWindow::setVolumeFromRemote(int volume)
{
    m_engine->setVolume(volume);   // engine sam ograničava na 0..volume-max
    m_controls->setVolume(m_engine->volume());
    if (m_fullscreen) onMouseActivity();
    else m_overlay->showVolume(m_engine->volume());
}

void MainWindow::applyTheme(const QString &theme)
{
    setStyleSheet(getStylesheet(theme));
    m_overlay->setThemeColors(theme);
    m_bar.theme = getTheme(theme);
    paintCinema();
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
    openMedia(path,-1,false);
}

void MainWindow::openMedia(const QString &path, int index, bool fromTorrent)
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
            showProblem(tx("Plejlista je prazna ili nije čitljiva:\n") + path);
            return;
        }
        onFilesAdded(entries);
        m_config.addRecentFile(path);
        m_config.save();
        refreshWelcome();
        return;
    }

    saveResumePosition(true);   // zapamti fajl koji napuštamo
    if (!m_engine->load(path, !m_config.get("playback.auto_play", true).toBool())) {
        if (index >= 0) m_playlist->setCurrent(m_playlist->currentIndex());
        qWarning() << "Neuspešno učitavanje medija";
        showProblem(m_engine->lastError());
        return;
    }
    hideOsdInfo();
    m_mediaReady = false;
    m_queuedSubtitle.clear();
    m_resumeFloor = 0;
    if (!fromTorrent && m_torrent->state() != TorrentState::Idle) m_torrent->cancelPlayback();
    m_torrentPending = false;
    if (index >= 0) m_playlist->setCurrent(index);
    m_currentFile = path;
    if (m_playlist->path(m_playlist->currentIndex()) != path)
        m_playlist->setCurrent(-1);   // pušta se nešto van playliste — N/kraj fajla ne nastavlja odatle
    m_library->recordPlay(path);
    m_pendingResume = m_config.get("playback.resume_playback", true).toBool() ? path : QString();
    m_video->hideDropZone();
    if (!m_torrent->isActive())
        m_controls->setBufferRatio(0.0);
    const QString name = QFileInfo(path).fileName();
    m_titleBar->setTitle("WavePlayer - " + name);
    const QString file = path.contains("://") ? QUrl(path).fileName() : name;
    const auto parsed = parseMediaFilename(file);
    m_bar.title = parsed.title.simplified();
    if (m_bar.title.isEmpty()) m_bar.title = file.isEmpty() ? "WavePlayer" : file;
    m_bar.detail = parsed.episode ? QString("S%1   E%2").arg(parsed.season,2,10,QChar('0')).arg(parsed.episode,2,10,QChar('0'))
                                 : parsed.year ? QString::number(parsed.year) : QString();
    m_bar.buffer = 0;
    if (m_fullscreen) {
        onMouseActivity();
        paintCinema();
    } else if (m_pendingResume.isEmpty() || !m_resume.get(path)) m_overlay->showTitle(file);
    m_config.addRecentFile(path);
    m_config.save();
    refreshWelcome();
    setFocus();
}

void MainWindow::showProblem(const QString &text)
{
    if (m_engine->state() != PlaybackState::Stopped) {
        m_overlay->showTitle("❌ " + text, 4000);
        return;
    }
    // OSD se ne vidi dok mpv nema video. open() ne blokira MPRIS i druge pozivaoce.
    auto *box = new QMessageBox(QMessageBox::Warning, "WavePlayer", text, QMessageBox::Ok, this);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void MainWindow::addToPlaylist(const QStringList &paths)
{
    for (const QString &p : paths) {
        if (isSubtitleFile(p)) {
            onSubtitleDropped(p);
            continue;
        }
        m_playlist->addPath(p);
        m_playlist->setDuration(m_playlist->count() - 1, m_library->item(p)["duration"].toDouble());   // poznato iz biblioteke
    }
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
    openMedia(path,index,false);
}

void MainWindow::mediaLoaded()
{
    if (m_currentFile.isEmpty() || m_engine->getProp("path") != m_currentFile || m_mediaReady) return;
    m_mediaReady = true;
    m_video->hideDropZone();
    updatePlayerBar();
    if (!m_queuedSubtitle.isEmpty()) {
        const QString queued = m_queuedSubtitle;
        m_queuedSubtitle.clear();
        onSubtitleDropped(queued);
    } else {
        const QJsonObject saved = m_resume.subtitle(m_currentFile);
        m_engine->restoreSubtitle(saved);
        if (!saved["original"].toBool()) processSubtitle();
    }
    applyPendingResume(m_engine->getProp("duration").toDouble());
}

void MainWindow::rememberSubtitle()
{
    if (!m_mediaReady || m_currentFile.isEmpty()) return;
    m_resume.setSubtitle(m_currentFile, subtitleChoice());
}

// Izbor za pamćenje: obrađen titl je privremen, pa se pamti njegov original.
QJsonObject MainWindow::subtitleChoice() const
{
    QJsonObject choice = m_engine->subtitleChoice();
    const QString path = choice["path"].toString();
    const QString original = m_processedSubtitles.value(path);
    if (!original.isEmpty())
        choice["path"] = original;
    else if (!path.isEmpty() && m_processedSubtitles.values().contains(path))
        choice["original"] = true;   // korisnik je izabrao original umesto obrađenog
    return choice;
}

// Nudi aktivan titl iz fajla dodacima; prvi koji vrati novi fajl dobija svoju traku.
void MainWindow::processSubtitle()
{
    const QString path = m_engine->subtitleChoice()["path"].toString();
    if (path.isEmpty() || m_processedSubtitles.contains(path)) return;
    for (WaveSubtitlePlugin *plugin : m_plugins->subtitlePlugins()) {
        const QString processed = plugin->processSubtitle(path);
        if (processed.isEmpty()) continue;
        m_processedSubtitles.insert(QFileInfo(processed).absoluteFilePath(), path);
        if (!m_engine->restoreSubtitle({{"kind","external"},{"path",processed}}, plugin->subtitleTitle()))
            m_engine->restoreSubtitle({{"kind","external"},{"path",path}});
        return;
    }
}

void MainWindow::updatePlayerBar()
{
    m_controls->setVisible(m_mediaReady && !m_fullscreen && !m_video->mouseArea()->isHidden());
}

void MainWindow::onSubtitleDropped(const QString &path)
{
    if (!m_mediaReady && !m_currentFile.isEmpty()) {
        m_queuedSubtitle = path;
        return;
    }
    if (m_engine->restoreSubtitle({{"kind","external"},{"path",QFileInfo(path).absoluteFilePath()}})) {
        m_resume.setSubtitle(m_currentFile, {{"kind","external"},{"path",QFileInfo(path).absoluteFilePath()}});
        m_overlay->showTitle(tx("Titl: ") + QFileInfo(path).fileName());
        processSubtitle();
        if (m_barVisible) {
            m_previousSubPos.clear();
            m_barVisible = false;
            revealCinema(true);
        }
    } else
        m_overlay->showTitle(tx("❌ Titl nije učitan: ") + QFileInfo(path).fileName(), 4000);
}

void MainWindow::openFileDialog()
{
    const QString path = QFileDialog::getOpenFileName(this, tx("Otvori fajl"), QString(), mediaFilter());
    if (!path.isEmpty())
        loadFile(path);
}

void MainWindow::openUrlDialog()
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, tx("Mrežni stream"), tx("Unesi URL (http, https, rtsp):"),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (ok && !text.isEmpty())
        loadFile(text);
}

void MainWindow::openTorrentDialog()
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, tx("Torrent"), tx("Unesi magnet link ili ostavi prazno za .torrent fajl:"),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok)
        return;
    if (!text.isEmpty()) {
        startTorrent(text);
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, tx("Otvori .torrent"), QString(),
                                                      tx("Torrent fajlovi") + " (*.torrent);;" + tx("Svi fajlovi") + " (*)");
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
        m_overlay->showTitle(tx("Torrent otkazan"));
        return;
    }
    m_torrent->applyConfig(m_config);
    m_torrentPending = false;
    if (!m_torrent->addTorrent(source)) {
        // OSD se ne vidi dok mpv nema video — zato dijalog
        QMessageBox::warning(this, tx("Torrent"), tx("Torrent nije učitan: ") + m_torrent->status().errorMessage);
        return;
    }
    m_torrentPending = true;
    m_overlay->showTitle(tx("🧲 Torrent učitan — buffering..."));
    m_torrentOverlay->updateStatus(m_torrent->status());
}

void MainWindow::playTorrentFile(const QString &videoPath)
{
    if (!m_torrentPending) return;
    m_torrentPending = false;
    qInfo() << "Pokrećem torrent video:" << videoPath;
    if (QFileInfo(videoPath).size() <= 0) {
        qWarning() << "Torrent video fajl nedostupan:" << videoPath;
        return;
    }
    m_overlay->showTitle(tx("▶ Torrent stream spreman!"));
    openMedia(videoPath,-1,true);
    if (m_currentFile == videoPath) m_torrent->setStreaming();
}

void MainWindow::updateTorrentStatus()
{
    if (!m_torrent->isActive()) {
        m_torrentOverlay->hide();
        return;
    }
    const TorrentStatus &st = m_torrent->status();
    m_torrentOverlay->updateStatus(st);
    m_bar.buffer = st.progress;
    m_controls->setBufferRatio(st.progress);   // koliko je fajla preuzeto — u seek baru
    if (st.state == TorrentState::Streaming && m_engine->duration() > 0)
        m_torrent->updatePlaybackPosition(m_engine->position(), m_engine->duration());
}

void MainWindow::loadSubtitleDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tx("Učitaj titlove"), QFileInfo(m_currentFile).isFile() ? QFileInfo(m_currentFile).absolutePath() : QString(),
        tx("Titlovi") + " (*.srt *.ass *.ssa *.sub *.vtt *.idx *.sup *.smi);;" + tx("Svi fajlovi") + " (*)");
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
    if (m_fullscreen) return;
    if (s == PlaybackState::Playing)
        m_overlay->showPlay();
    else if (s == PlaybackState::Paused)
        m_overlay->showPause();
}

void MainWindow::stop()
{
    m_torrentPending = false;
    m_torrent->cancelPlayback();
    m_bar.buffer = 0;
    saveResumePosition(true);
    m_mediaReady = false;
    m_pendingResume.clear();
    m_engine->stop();
    m_controls->reset();
    m_video->showDropZone();
    updatePlayerBar();
    revealCinema(false);
    refreshWelcome();
}

void MainWindow::next()
{
    // -1 (van playliste) → prva stavka; "Ponovi playlist" → posle poslednje opet prva
    const int i = nextPlaylistIndex(m_playlist->currentIndex(), m_playlist->count(),
                                    m_config.get("playback.loop_mode", 0).toInt() == 1,
                                    m_config.get("playback.shuffle", false).toBool(), QRandomGenerator::global()->generate());
    if (i >= 0)
        onPlaylistItem(i);
}

void MainWindow::prev()
{
    if (m_playlist->currentIndex() > 0)
        onPlaylistItem(m_playlist->currentIndex() - 1);
}

void MainWindow::seekRelative(double seconds)
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    const double dur = m_engine->duration();
    const double target = std::clamp(m_engine->position() + seconds, 0.0, std::max(0.0, dur));
    m_resumeFloor = 0;
    m_engine->seek(target);
    if (m_fullscreen) onMouseActivity();
}

void MainWindow::stepVolume(int direction)
{
    m_engine->setVolume(m_engine->volume() + direction * m_config.get("audio.volume_step", 5).toInt());
    m_controls->setVolume(m_engine->volume());
    if (m_fullscreen) onMouseActivity();
    else m_overlay->showVolume(m_engine->volume());
}

void MainWindow::toggleMute()
{
    const bool muted = !m_engine->muted();
    m_engine->setMuted(muted);
    m_controls->setMuted(muted);
    if (m_fullscreen) onMouseActivity();
    else m_overlay->showVolume(m_engine->volume(), muted);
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
    m_controls->setSpeed(m_engine->speed());
    if (m_fullscreen) onMouseActivity();
    else m_overlay->showSpeed(m_engine->speed());
}

void MainWindow::showOsdInfo()
{
    if (m_infoClock.isValid() && m_resumeCardPosition < 0) {
        hideOsdInfo();
        return;
    }
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    m_resumeCardPosition = -1;
    m_infoClock.start();
    refreshOsdInfo();
}

void MainWindow::hideOsdInfo()
{
    if (!m_infoClock.isValid()) return;
    m_infoTimer->stop();
    m_infoClock.invalidate();
    m_resumeCardPosition = -1;
    m_engine->cinemaOverlay({}, 0, InfoLayer);
}

void MainWindow::refreshOsdInfo()
{
    if (!m_infoClock.isValid()) return;
    const auto elapsed = m_infoClock.elapsed();
    const int lifetime = m_resumeCardPosition >= 0 ? 4000 : 7000;
    if (elapsed >= lifetime || m_engine->state() == PlaybackState::Stopped) {
        hideOsdInfo();
        return;
    }
    const double opacity = qMin(1., qMin(elapsed / 180., (lifetime-elapsed) / 220.));
    m_infoTimer->start(opacity < 1 ? 25 : 400);
    const QSize screen(m_engine->getProp("osd-width").toInt(), m_engine->getProp("osd-height").toInt());
    if (screen.isEmpty() || screen.width() > 16384 || screen.height() > 16384) return;
    InfoCard card;
    card.title = m_bar.title;
    card.detail = m_bar.detail;
    card.position = m_engine->position();
    card.duration = m_engine->duration();
    card.playing = m_engine->state() == PlaybackState::Playing;
    if (m_resumeCardPosition >= 0) {
        card.resume = true;
        card.position = m_resumeCardPosition;
        m_engine->cinemaOverlay(card.draw(m_bar.theme,screen,opacity),0,InfoLayer);
        return;
    }
    card.speed = m_engine->speed();
    QStringList video;
    const int w = m_engine->videoWidth(), h = m_engine->videoHeight();
    if (w > 0 && h > 0) video << QString("%1×%2").arg(w).arg(h);
    const auto codec = m_engine->getProp("video-format").toUpper();
    if (!codec.isEmpty()) video << codec;
    const double fps = m_engine->getProp("container-fps").toDouble();
    if (fps > 0) video << QString::number(fps,'g',4)+" fps";
    card.video = video.join("  ·  ");
    const auto decoder = m_engine->getProp("hwdec-current");
    if (w > 0 && !decoder.isEmpty())
        card.decoder = decoder == "no" ? "CPU" : decoder.toUpper();
    QStringList audio;
    const auto lang = m_engine->getProp("current-tracks/audio/lang").toUpper();
    if (!lang.isEmpty()) audio << lang;
    const auto sound = m_engine->getProp("current-tracks/audio/codec").toUpper();
    if (!sound.isEmpty()) audio << sound;
    audio << (m_engine->muted() ? tx("Utišano") : QString::number(m_engine->volume())+"%");
    card.audio = audio.join("  ·  ");
    if (m_engine->getProp("sid").toInt() <= 0 || m_engine->getProp("sub-visibility") == "no")
        card.subtitles = tx("Isključeni");
    else {
        card.subtitles = m_engine->getProp("current-tracks/sub/title");
        if (card.subtitles.isEmpty()) card.subtitles = m_engine->getProp("current-tracks/sub/lang").toUpper();
        if (card.subtitles.isEmpty()) card.subtitles = tx("Uključeni");
    }
    m_engine->cinemaOverlay(card.draw(m_bar.theme,screen,opacity),0,InfoLayer);
}

void MainWindow::setTrack(const QString &type, int id)
{
    m_engine->setTrack(type, id);
    const bool sub = type == "sub";
    if (sub && id != 0) rememberSubtitle();
    if (sub && id == 0) {
        m_resume.setSubtitle(m_currentFile, {{"kind","off"}});
        m_overlay->showTitle(tx("Titlovi isključeni"));
        return;
    }
    QString name = tx("Track %1").arg(id);
    for (const Track &t : m_engine->tracks(type))
        if (t.id == id)
            name = t.name;
    m_overlay->showTitle((sub ? tx("Titl: ") : tx("Audio: ")) + name);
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
        m_overlay->showTitle(tx("Nema titlova"));
        return;
    }
    if (type == "audio" && order.size() < 2) {
        m_overlay->showTitle(order.isEmpty() ? tx("Nema audio track-ova") : tx("Samo jedan audio track"));
        return;
    }
    const int idx = order.indexOf(m_engine->currentTrack(type));
    setTrack(type, order[(idx + 1) % order.size()]);
}

void MainWindow::restartFromBeginning()
{
    if (m_engine->state() == PlaybackState::Stopped)
        return;
    hideOsdInfo();
    m_pendingResume.clear();
    m_resumeFloor = 0;
    m_engine->seek(0.0);
    if (!m_currentFile.isEmpty())
        m_resume.remove(m_currentFile);
    m_overlay->showTitle(tx("⏮ Od početka"), 2000);
}

void MainWindow::resetVideoSettings()
{
    m_engine->setAspectRatio("auto");
    m_engine->setZoom(0.0);
    m_engine->setPan(0.0, 0.0);
    m_engine->setRotation(0);
    for (const char *prop : {"brightness", "contrast", "saturation", "gamma", "hue"})
        m_engine->setVideoEq(prop, 0);
    m_overlay->showTitle(tx("Video reset"));
}

// ═══════════════════════════════════════════
//  ENGINE DOGAĐAJI
// ═══════════════════════════════════════════

void MainWindow::onStateChanged(PlaybackState state)
{
    if (state == PlaybackState::Stopped) {
        hideOsdInfo();
        m_mediaReady = false;
        m_video->showDropZone();
        revealCinema(false);
    }
    updatePlayerBar();
    m_controls->setPlaying(state == PlaybackState::Playing);
    onMouseActivity();   // pauza/stop: kontrole i kursor ostaju vidljivi; puštanje: kreće odbrojavanje
}

void MainWindow::revealCinema(bool visible)
{
    const bool next = visible && m_fullscreen && !m_video->mouseArea()->isHidden();
    if (next && m_barVisible) return;
    m_barVisible = next;
    // Move ordinary bottom-aligned captions above the controls while visible.
    if (m_barVisible && m_previousSubPos.isEmpty()) {
        const auto pos = m_engine->getProp("sub-pos");
        if (pos.toDouble() > 71 && m_engine->setProp("sub-pos", "71"))
            m_previousSubPos = pos;
    }
    if (!m_barVisible) {
        if (!m_previousSubPos.isEmpty() && m_engine->getProp("sub-pos").toDouble() == 71)
            m_engine->setProp("sub-pos", m_previousSubPos);
        m_previousSubPos.clear();
        m_bar.pressed = m_bar.hover = Cinema::None;
        m_video->mouseArea()->unsetCursor();
    }
    if (!m_fullscreen || m_video->mouseArea()->isHidden()) {
        m_barTimer->stop();
        if (m_barOpacity > 0) m_engine->cinemaOverlay({}, 0);
        m_barOpacity = 0;
        m_bar.zones.clear();
    } else if (m_barVisible != (m_barOpacity == 1.) || m_barTimer->isActive()) {
        if (!m_barTimer->isActive()) m_barTimer->start();
    }
}

void MainWindow::paintCinema()
{
    if (!m_fullscreen || m_barOpacity <= 0) return;
    const int w = m_engine->getProp("osd-width").toInt();
    const int h = m_engine->getProp("osd-height").toInt();
    if (w < 1 || h < 1 || w > 16384 || h > 16384) return;
    m_osdSize = QSize(w,h);
    m_barMinute = QTime::currentTime().minute();
    m_bar.position = m_engine->position();
    m_bar.duration = m_engine->duration();
    m_bar.playing = m_engine->state() == PlaybackState::Playing;
    m_bar.speed = m_engine->speed();
    m_bar.volume = m_engine->volume();
    m_bar.maxVolume = m_engine->volumeMax();
    m_bar.muted = m_engine->muted();
    const int v = m_engine->videoHeight();
    m_bar.quality = v >= 2160 ? "4K" : v >= 1440 ? "QHD" : v >= 1080 ? "1080p" :
                    v >= 720 ? "720p" : v > 0 ? QString::number(v)+"p" : "";
    const QImage image = m_bar.draw(w,h,m_barOpacity);
    m_engine->cinemaOverlay(image,h-image.height());
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    if (!m_fullscreen || obj != m_video->mouseArea()) return false;
    const auto type = event->type();
    if (type == QEvent::Leave || type == QEvent::UngrabMouse) {
        m_bar.hover = Cinema::None;
        if (type == QEvent::UngrabMouse) m_bar.pressed = Cinema::None;
        m_video->mouseArea()->unsetCursor();
        return false;
    }
    if (type != QEvent::MouseMove && type != QEvent::MouseButtonPress
        && type != QEvent::MouseButtonRelease && type != QEvent::MouseButtonDblClick) return false;
    auto *e = static_cast<QMouseEvent *>(event);
    if (type != QEvent::MouseMove && e->button() != Qt::LeftButton) return false;
    const auto point = e->position();
    const QPointF at(point.x()*m_osdSize.width()/qMax(1,m_video->width()),
                     point.y()*m_osdSize.height()/qMax(1,m_video->height()));
    const auto hit = m_barVisible ? m_bar.hit(at) : Cinema::None;
    if (type == QEvent::MouseButtonDblClick) return hit != Cinema::None;
    if (type == QEvent::MouseButtonPress) m_bar.pressed = hit;
    const auto action = m_bar.pressed != Cinema::None ? m_bar.pressed : hit;
    const bool changed = hit != m_bar.hover;
    m_bar.hover = hit;
    if (hit != Cinema::None) m_video->mouseArea()->setCursor(Qt::PointingHandCursor);
    else m_video->mouseArea()->unsetCursor();
    if (action == Cinema::Timeline || action == Cinema::Volume) {
        m_bar.fraction = m_bar.ratio(action, at.x());
        if (m_bar.pressed == Cinema::Volume) {
            m_engine->setVolume(qRound(m_engine->volumeMax()*m_bar.fraction));
            m_controls->setVolume(m_engine->volume());
        }
    }
    if (type == QEvent::MouseButtonRelease) {
        const auto pressed = m_bar.pressed;
        m_bar.pressed = Cinema::None;
        if (pressed == Cinema::Timeline)
            seekTo(m_engine->duration()*m_bar.fraction);
        else if (pressed == hit) {
            switch (pressed) {
            case Cinema::Play: m_engine->togglePause(); break;
            case Cinema::Back: seekRelative(-10); break;
            case Cinema::Ahead: seekRelative(10); break;
            case Cinema::Sound: toggleMute(); break;
            case Cinema::Speed:
                if (m_engine->speed() >= 2.) setSpeedOsd(.5);
                else stepSpeed(1);
                break;
            case Cinema::Audio: cycleTrack("audio"); break;
            case Cinema::Captions: openSubtitleSearch(); break;
            case Cinema::List: togglePlaylist(); break;
            case Cinema::Settings: openSettings(); break;
            case Cinema::Exit: toggleFullscreen(); break;
            default: break;
            }
        }
    }
    if (m_fullscreen && (action != Cinema::None || changed)) {
        onMouseActivity();
        if (!m_barTimer->isActive()) m_barTimer->start();
    }
    return action != Cinema::None;
}

void MainWindow::onMouseActivity()
{
    m_video->unsetCursor();
    if (m_fullscreen) revealCinema(true);
    m_hideTimer->start(m_config.get("ui.auto_hide_delay_ms", 3000).toInt());
}

void MainWindow::autoHide()
{
    if (m_engine->state() != PlaybackState::Playing)
        return;
    if (m_bar.pressed != Cinema::None || (m_controls->isVisible() && m_controls->underMouse())) {   // miš na kontrolama — ne sakrivaj
        m_hideTimer->start();
        return;
    }
    if (m_fullscreen && m_config.get("ui.auto_hide", true).toBool())
        revealCinema(false);
    if (m_config.get("ui.auto_hide_cursor", true).toBool())
        m_video->setCursor(Qt::BlankCursor);
}

void MainWindow::onDurationChanged(double duration)
{
    m_controls->setDuration(duration);
    if (m_playlist->path(m_playlist->currentIndex()) == m_currentFile)
        m_playlist->setDuration(m_playlist->currentIndex(), duration);
    if (m_mediaReady) applyPendingResume(duration);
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
    if (m_barVisible && !m_barTimer->isActive() && m_barOpacity > 0
        && (int(m_bar.position) != int(m_engine->position()) || m_bar.duration != m_engine->duration()
            || m_bar.playing != (m_engine->state() == PlaybackState::Playing)
            || m_bar.volume != m_engine->volume() || m_bar.muted != m_engine->muted()
            || m_bar.speed != m_engine->speed() || m_barMinute != QTime::currentTime().minute()
            || m_osdSize.width() != m_engine->getProp("osd-width").toInt()
            || m_osdSize.height() != m_engine->getProp("osd-height").toInt()))
        paintCinema();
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
    if (flush) rememberSubtitle();
    // m_pendingResume: fajl je tek učitan, pozicija još nije prava
    if (!m_mediaReady || m_currentFile.isEmpty() || !m_pendingResume.isEmpty() || m_engine->state() == PlaybackState::Stopped) {
        if (flush)
            m_resume.flush(true);
        return;
    }
    if (m_resumeFloor > m_engine->position()) {
        if (flush) m_resume.flush(true);
        return;
    }
    m_resumeFloor = 0;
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
    m_resumeFloor = saved->first;
    m_engine->seek(target);
    qInfo() << "Resume:" << "od" << formatTime(target);
    m_resumeCardPosition = target;
    m_infoClock.start();
    refreshOsdInfo();
}

// ═══════════════════════════════════════════
//  PROZOR
// ═══════════════════════════════════════════

void MainWindow::toggleFullscreen()
{
    m_fullscreen = !m_fullscreen;
    QWidget *central = centralWidget();
    if (m_fullscreen) {
        m_preFsMaximized = isMaximized();
        m_preFsGeometry = normalGeometry();
        m_titleBar->setVisible(false);
        updatePlayerBar();
        central->setStyleSheet("#centralFrame { border: none; border-radius: 0px; }");
        if (!Frameless::wayland()) setWindowFlags(Qt::Window);
        showFullScreen();
    } else {
        m_titleBar->setVisible(true);
        updatePlayerBar();
        central->setStyleSheet(QString());
        setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
        showNormal();
        if (Frameless::wayland())
            resize(m_preFsGeometry.size());
        else
            setGeometry(m_preFsGeometry);
        if (m_preFsMaximized) showMaximized();
        show();
    }
    m_video->unsetCursor();
    m_controls->setFullscreenIcon(m_fullscreen);
    revealCinema(m_fullscreen);
    m_hideTimer->start(m_config.get("ui.auto_hide_delay_ms", 3000).toInt());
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
    m_previousSubPos.clear();
    if (m_barVisible) {
        m_barVisible = false;
        revealCinema(true);
    }
    m_torrent->applyConfig(m_config);
    applyUiConfig();
}

void MainWindow::applyUiConfig()
{
    m_overlay->setEnabled(m_config.get("ui.show_osd", true).toBool());
    m_overlay->setDisplayMs(std::clamp(m_config.get("ui.osd_display_ms", 1500).toInt(), 500, 10000));
    m_playlist->setFixedWidth(std::clamp(m_config.get("ui.playlist_width", 320).toInt(), 200, 600));
    m_playlist->setShowDuration(m_config.get("ui.playlist_show_duration", true).toBool());
}

void MainWindow::openSubtitleSearch()
{
    if (m_currentFile.isEmpty()) {
        m_overlay->showTitle(tx("Prvo učitaj video fajl"));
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
        m_overlay->showTitle(tx("Prvo učitaj video fajl"));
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

    QMenu *addons = menu.addMenu(tx("🧩  Dodaci"));
    addons->addAction(tx("🔍  Pretraga titlova"), this, &MainWindow::openSubtitleSearch);
    addons->addAction(tx("🎬  Metapodaci filma"), this, &MainWindow::showMovieMetadata);
    addons->addAction(m_gamepad->deviceName().isEmpty() ? tx("🎮  Gamepad...") : tx("🎮  Gamepad") + "  (" + m_gamepad->deviceName() + ")...",
                      this, [this] { m_gamepad->configure(actions(), this); });
    addons->addAction("▶  YouTube...", this, &MainWindow::openYouTube);
    addons->addAction(tx("📚  Medijska biblioteka..."), this, &MainWindow::openLibrary);
    for (WavePlugin *p : m_plugins->active())
        if (!p->menuLabel().isEmpty())
            addons->addAction(p->menuLabel(), this, [this, p] { p->trigger(this); });
    addons->addSeparator();
    addons->addAction(tx("🧩  Plugini..."), this, [this] { m_plugins->showDialog(this); });
    addons->addAction(tx("⚙  Podešavanja dodataka..."), this, [this] { openSettings(SettingsDialog::Addons); });
    menu.addSeparator();

    menu.addAction(tx("📂  Otvori fajl..."), this, &MainWindow::openFileDialog);
    menu.addAction(tx("💬  Učitaj titlove..."), this, &MainWindow::loadSubtitleDialog);
    menu.addAction(tx("🧲  Otvori magnet / torrent..."), this, &MainWindow::openTorrentDialog);
    menu.addAction(tx("🌐  Otvori URL stream..."), this, &MainWindow::openUrlDialog);
    menu.addSeparator();
    menu.addAction(m_engine->state() == PlaybackState::Playing ? tx("⏸  Pauza") : tx("▶  Pusti"), this,
                   [this] { m_engine->togglePause(); });
    menu.addAction(tx("⏹  Stop"), this, &MainWindow::stop);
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
            QAction *off = sub->addAction(tx("Isključi"), this, [this] { setTrack("sub", 0); });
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
    trackMenu(tx("💬  Titlovi"), "sub", tx("Nema titlova"));
    trackMenu(tx("🔊  Audio"), "audio", tx("Nema track-ova"));
    menu.addSeparator();

    QMenu *seek = menu.addMenu(tx("⏩  Preskoči"));
    for (int s : {-60, -10, 10, 30, 60})
        seek->addAction(QString("%1%2s").arg(s > 0 ? "+" : "").arg(s), this, [this, s] { seekRelative(s); });

    QMenu *speed = menu.addMenu(tx("⚡  Brzina"));
    for (double s : {0.5, 0.75, 1.0, 1.25, 1.5, 2.0})
        speed->addAction(QString("%1x%2").arg(s).arg(std::abs(s - m_engine->speed()) < 0.01 ? "  ✓" : ""), this,
                         [this, s] { setSpeedOsd(s); });
    menu.addSeparator();

    // ── Video ──
    QMenu *video = menu.addMenu(tx("🖥  Video"));
    QMenu *ar = video->addMenu(tx("Aspect Ratio"));
    for (const QString r : {"auto", "16:9", "16:10", "4:3", "2.35:1", "1.85:1", "21:9", "1:1"})
        ar->addAction(r == "auto" ? "Auto" : r, this, [this, r] {
            m_engine->setAspectRatio(r);
            m_overlay->showTitle(tx("Aspect: ") + r);
        });
    QMenu *zoom = video->addMenu(tx("Zoom"));
    for (const auto &[label, z] : QList<QPair<QString, double>>{{tx("Normalan"), 0.0}, {"+10%", 0.1}, {"+25%", 0.22},
                                                                 {"+50%", 0.41}, {"+100%", 0.7}, {"-10%", -0.1},
                                                                 {"-25%", -0.22}, {"-50%", -0.41}})
        zoom->addAction(label, this, [this, z = z] { m_engine->setZoom(z); });
    QMenu *rot = video->addMenu(tx("Rotacija"));
    for (const auto &[label, deg] : QList<QPair<QString, int>>{{tx("0° (normalno)"), 0}, {"90° CW", 90}, {"180°", 180}, {"270° CCW", 270}})
        rot->addAction(label, this, [this, deg = deg] { m_engine->setRotation(deg); });
    video->addSeparator();
    QAction *deint = video->addAction(tx("Deinterlace"));
    deint->setCheckable(true);
    deint->setChecked(m_engine->deinterlace());
    connect(deint, &QAction::triggered, m_engine, &MpvEngine::setDeinterlace);
    video->addSeparator();
    QMenu *eq = video->addMenu(tx("Podešavanja slike"));
    for (const auto &[prop, name] : QList<QPair<QString, QString>>{{"brightness", tx("Svetlina")}, {"contrast", tx("Kontrast")},
                                                                    {"saturation", tx("Saturacija")}, {"gamma", tx("Gamma")}, {"hue", tx("Nijansa")}}) {
        const int cur = m_engine->videoEq(prop);
        QMenu *pm = eq->addMenu(QString("%1  [%2]").arg(name).arg(cur));
        for (const auto &[label, v] : QList<QPair<QString, int>>{{tx("Reset (0)"), 0}, {"+10", cur + 10}, {"+5", cur + 5},
                                                                  {"-5", cur - 5}, {"-10", cur - 10}})
            pm->addAction(label, this, [this, prop = prop, v = v] { m_engine->setVideoEq(prop, v); });
    }
    video->addSeparator();
    video->addAction(tx("Reset sve video opcije"), this, &MainWindow::resetVideoSettings);
    video->addSeparator();
    QMenu *ss = video->addMenu(tx("Screenshot"));
    ss->addAction(tx("Sa titlovima"), this, [this] { m_engine->screenshot("subtitles"); });
    ss->addAction(tx("Bez titlova"), this, [this] { m_engine->screenshot("video"); });
    menu.addSeparator();

    menu.addAction(m_fullscreen ? tx("🗗  Izađi iz fullscreen-a") : tx("⛶  Fullscreen"), this, &MainWindow::toggleFullscreen);
    QAction *pl = menu.addAction(tx("☰  Playlist"), this, &MainWindow::togglePlaylist);
    pl->setCheckable(true);
    pl->setChecked(m_playlist->isVisible());
    menu.addSeparator();
    menu.addAction(tx("⚙  Podešavanja..."), this, [this] { openSettings(); });
    menu.addAction(tx("ℹ  O programu..."), this, [this] {
        AboutDialog dlg(this);
        dlg.exec();
    });

    menu.exec(m_video->mapToGlobal(pos));
}

void MainWindow::loadSettings()
{
    if (m_config.get("ui.remember_size", true).toBool())
        resize(m_config.get("window.width", 1280).toInt(), m_config.get("window.height", 720).toInt());
    else
        resize(1280, 720);
    if (!Frameless::wayland() && m_config.get("ui.remember_position", true).toBool())
        move(m_config.get("window.x", 100).toInt(), m_config.get("window.y", 100).toInt());
    if (m_config.get("ui.start_maximized", false).toBool()
        || (Frameless::wayland() && m_config.get("ui.remember_size", true).toBool()
            && m_config.get("window.wayland_maximized", false).toBool()))
        setWindowState(Qt::WindowMaximized);   // važi kad main() pozove show()
    m_controls->setVolume(m_config.get("audio.volume", 100).toInt());
    // Playlist se ne vraća pri pokretanju — otvara se po potrebi (L)
}

void MainWindow::saveSettings()
{
    // U fullscreen-u/maksimizovano pamti normalnu veličinu, ne ceo ekran
    const QRect g = m_fullscreen ? m_preFsGeometry : normalGeometry();
    m_config.set("window.width", g.width());
    m_config.set("window.height", g.height());
    if (Frameless::wayland()) {
        m_config.set("window.wayland_maximized", m_fullscreen ? m_preFsMaximized : isMaximized());
    } else {
        m_config.set("window.x", g.x());
        m_config.set("window.y", g.y());
    }
    m_config.set("audio.volume", m_engine->volume());
    m_config.save();
}

MainWindow::~MainWindow()
{
    m_video->detachRenderer();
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
    m_barTimer->stop();
    hideOsdInfo();
    m_overlay->close();
    m_plugins->shutdownAll();
    m_library->saveIfDirty();
    m_video->detachRenderer();
    m_engine->shutdown();
    m_torrent->shutdown();
    QMainWindow::closeEvent(e);
}
