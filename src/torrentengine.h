#pragma once
// Torrent streaming (libtorrent 2.x C++ API, bez deprecated poziva).
//
// Strategija:
//   1. metadata (magnet) ili .torrent → najveći video fajl, ostali se ne skidaju
//   2. sequential + najviši prioritet za početak i kraj fajla
//   3. READY kad je dovoljno bajtova UZASTOPNO od početka (mpv čita redom —
//      "rupe" u sparse fajlu bi čitao kao nule)
//   4. tokom playback-a prozor prioriteta i deadline-ovi prate poziciju
//
// THREAD MODEL: tick() ide iz QTimer-a u GUI niti (torrent_handle pozivi su
// brzi i thread-safe), pa nema monitor niti ni lock-ova kao u Python verziji.

#include <QObject>
#include <QString>
#include <QTimer>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <memory>
#include <optional>

class Config;

enum class TorrentState { Idle, LoadingMetadata, Downloading, Buffering, Ready, Streaming, Seeding, Paused, Error };

struct TorrentStatus {
    TorrentState state = TorrentState::Idle;
    double progress = 0.0;         // 0-1 ukupno
    qint64 downloadRate = 0;       // B/s
    qint64 uploadRate = 0;
    int numPeers = 0;
    int numSeeds = 0;
    qint64 totalSize = 0;
    qint64 downloaded = 0;
    double bufferProgress = 0.0;   // 0-1 buffer pre puštanja
    qint64 etaSeconds = 0;
    QString errorMessage;
    QString detail;                // "čekam kraj fajla", "12/40 MB"
};

class TorrentEngine : public QObject {
    Q_OBJECT
public:
    explicit TorrentEngine(QObject *parent = nullptr);
    ~TorrentEngine() override;

    void applyConfig(const Config &cfg);
    bool addTorrent(const QString &source);
    void updatePlaybackPosition(double position, double duration);
    void setStreaming();
    void stop();
    void cancelPlayback();
    void shutdown();

    TorrentState state() const { return m_status.state; }
    const TorrentStatus &status() const { return m_status; }
    QString downloadDir() const { return m_downloadDir; }
    bool isActive() const;

    static bool isTorrentSource(const QString &source);
    static QString formatSize(qint64 bytes);
    static QString formatSpeed(qint64 bytesPerSec);

signals:
    void readyToPlay(const QString &videoPath);
    void statusUpdated();   // svake sekunde dok postoji torrent

private:
    void tick();
    void setState(TorrentState s);
    lt::settings_pack sessionSettings() const;
    void onMetadataReady();
    qint64 startThreshold() const;
    void prioritizeForStreaming(int playbackPiece);
    qint64 contiguousBytes(const lt::torrent_status &s) const;
    bool hasPiece(const lt::torrent_status &s, int piece) const;
    bool isMp4() const;
    void probeMp4Index(qint64 contiguous);
    void markTailNeeded(qint64 moovStartByte);
    void reassertEndDeadlines(const lt::torrent_status &s);
    bool endReady(const lt::torrent_status &s) const;
    bool tailReady(const lt::torrent_status &s) const;
    void applySeedingPolicy(const lt::torrent_status &s);
    void removeHandle(bool deleteFiles);
    void resetTorrentState();

    std::unique_ptr<lt::session> m_session;
    QList<lt::torrent_handle> m_retired;
    lt::torrent_handle m_handle;
    QTimer m_timer;
    TorrentStatus m_status;

    // Po-torrent stanje
    QString m_videoPath;
    int m_firstPiece = 0, m_lastPiece = 0, m_pieceLength = 0;
    qint64 m_fileSize = 0, m_fileOffset = 0;
    bool m_metadataReady = false, m_readyTriggered = false, m_seedingStopped = false;
    int m_lastPlaybackPiece = -1;
    std::optional<bool> m_tailNeeded;   // MP4: nullopt = ne znamo, true = moov na kraju
    int m_tailFirstPiece = -1;
    qint64 m_lastWaitLog = 0;

    // Konfiguracija
    QString m_downloadDir;
    qint64 m_bufferBytes = 70LL << 20;
    int m_maxDownload = 0, m_maxUpload = 0, m_portMin = 6881, m_portMax = 6891;
    bool m_seedAfter = false, m_dht = true, m_prealloc = false, m_deleteOnClose = false;
    double m_seedRatio = 1.0;
    int m_encryption = 1;   // 0=off, 1=enabled, 2=forced
    int m_connectionsLimit = 200;
};
