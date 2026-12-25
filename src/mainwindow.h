#pragma once
// Glavni prozor — frameless; povezuje UI widgete sa mpv engine-om.
// Engine događaji već stižu u GUI nit (videti mpvengine.h).

#include "config.h"
#include "cinema.h"
#include "resumestore.h"

#include <QHash>
#include <QJsonObject>
#include <QMainWindow>
#include <QElapsedTimer>
#include <functional>

class ControlBar;
class GamepadControl;
class MediaLibrary;
class Mpris;
class PluginHost;
class PluginManager;
class MpvEngine;
class OsdOverlay;
class PlaylistPanel;
class TitleBar;
class TorrentEngine;
class TorrentOverlay;
class VideoWidget;
class QTimer;
enum class PlaybackState;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;
    void openArgs(const QStringList &args);   // prvi pusti, ostale u playlist
    void bringToFront();

    // Imenovane akcije (gamepad, MPRIS) — ime → (opis, funkcija), redosled kao u Python verziji
    bool runAction(const QString &name);   // ignoriše se dok je otvoren modalni dijalog
    QList<QPair<QString, QString>> actions() const;

    // Za MPRIS
    QString currentFile() const { return m_currentFile; }
    bool canNext() const;
    bool canPrev() const;
    void seekTo(double seconds);
    void setVolumeFromRemote(int volume);

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void setupUi();
    bool eventFilter(QObject *obj, QEvent *event) override;
    void paintCinema();
    void revealCinema(bool visible);
    Cinema m_bar;
    bool m_barVisible = false;
    double m_barOpacity = 0;
    QTimer *m_barTimer;
    QSize m_osdSize;
    QString m_previousSubPos;
    int m_barMinute = -1;
    void setupShortcuts();
    void registerActions();
    void applyTheme(const QString &theme);

    // Fajlovi
    void loadFile(const QString &path);
    void addToPlaylist(const QStringList &paths);
    void onFilesAdded(const QStringList &paths);
    void onPlaylistItem(int index);
    void onSubtitleDropped(const QString &path);
    void openFileDialog();
    void openUrlDialog();
    void openTorrentDialog();
    void startTorrent(const QString &source);
    bool confirmTorrentNotice();
    void playTorrentFile(const QString &videoPath);
    void updateTorrentStatus();
    void loadSubtitleDialog();
    void refreshWelcome();

    // Reprodukcija
    void playPauseWithOsd();
    void stop();
    void next();
    void prev();
    void seekRelative(double seconds);
    void stepVolume(int direction);
    void toggleMute();
    void stepSpeed(int direction);
    void setSpeedOsd(double speed);
    void showOsdInfo();
    void hideOsdInfo();
    void refreshOsdInfo();
    QTimer *m_infoTimer = nullptr;
    QElapsedTimer m_infoClock;
    static constexpr int InfoLayer = 43;
    void cycleTrack(const QString &type);
    void setTrack(const QString &type, int id);
    void restartFromBeginning();
    void resetVideoSettings();

    // Engine događaji
    void onStateChanged(PlaybackState state);
    void onDurationChanged(double duration);
    void onEndOfFile();
    void updatePosition();

    // Resume
    void saveResumePosition(bool flush = false);
    void applyPendingResume(double duration);

    // Prozor
    void toggleFullscreen();
    void togglePlaylist();
    void openSettings(int page = 0);   // SettingsDialog::Page
    void openSubtitleSearch();
    void showMovieMetadata();
    void openYouTube();
    void openLibrary();
    void showContextMenu(const QPoint &pos);
    void loadSettings();
    void saveSettings();
    void applyUiConfig();     // podešavanja koja važe odmah (OSD, playlist panel)
    void onMouseActivity();   // auto-hide: pokaži kontrole/kursor i ponovo pokreni tajmer
    void autoHide();

    Config m_config;
    ResumeStore m_resume;
    MpvEngine *m_engine;
    OsdOverlay *m_overlay;
    TorrentEngine *m_torrent;
    TorrentOverlay *m_torrentOverlay;
    TitleBar *m_titleBar;
    VideoWidget *m_video;
    PlaylistPanel *m_playlist;
    ControlBar *m_controls;
    QTimer *m_updateTimer;
    QTimer *m_hideTimer;
    GamepadControl *m_gamepad;
    Mpris *m_mpris;
    MediaLibrary *m_library;
    PluginHost *m_pluginHost;
    PluginManager *m_plugins;
    friend class PluginHost;
    struct Action {
        QString name, label;
        std::function<void()> run;
    };
    QList<Action> m_actions;

    QString m_currentFile;
    bool m_mediaReady = false;
    QString m_queuedSubtitle;
    double m_resumeCardPosition = -1;
    void mediaLoaded();
    void rememberSubtitle();
    QJsonObject subtitleChoice() const;
    void processSubtitle();
    QHash<QString, QString> m_processedSubtitles;   // obrađen titl → original
    void updatePlayerBar();
    double m_resumeFloor = 0;
    bool m_torrentPending = false;
    void openMedia(const QString &path, int index, bool fromTorrent);
    void showProblem(const QString &text);
    QString m_pendingResume;   // fajl koji čeka seek na zapamćenu poziciju
    int m_resumeTick = 0;
    bool m_fullscreen = false;
    QRect m_preFsGeometry;
    bool m_preFsMaximized = false;
};
