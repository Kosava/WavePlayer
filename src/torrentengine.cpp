#include "torrentengine.h"
#include "i18n.h"
#include "config.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <algorithm>

static const qint64 MB = 1024 * 1024;
static const QStringList VIDEO_EXTS = {"mp4", "mkv", "avi", "mov", "wmv", "flv", "webm",
                                       "m4v", "ts", "mpg", "mpeg", "3gp", "ogv"};
// MP4/MOV: indeks (moov) može biti na kraju fajla
static const QStringList TAIL_INDEX_EXTS = {"mp4", "m4v", "mov", "3gp"};

// Buffer pre puštanja = min(buffer_mb, max(MIN, % fajla))
static const qint64 MIN_START_BUFFER = 16 * MB;
static const double START_BUFFER_FRACTION = 0.03;
static const int HEADER_PIECES = 5;      // prvi komadi — max prioritet
static const int TAIL_PIECES = 30;       // poslednji komadi (moov/cues) — max prioritet
static const int END_PIECES = 2;         // uvek se skidaju odmah (hitno)
static const int READAHEAD_PIECES = 40;  // prozor ispred playback pozicije
static const int DEADLINE_STEP_MS = 400;

TorrentEngine::TorrentEngine(QObject *parent) : QObject(parent)
{
    m_downloadDir = QDir::homePath() + "/Downloads/WavePlayer";
    connect(&m_timer, &QTimer::timeout, this, &TorrentEngine::tick);
}

TorrentEngine::~TorrentEngine() { shutdown(); }

// ═══════════════════════════════════════════
//  KONFIGURACIJA
// ═══════════════════════════════════════════

void TorrentEngine::applyConfig(const Config &cfg)
{
    QString dir = cfg.get("torrent.download_dir", "").toString().trimmed();
    if (dir.startsWith('~'))
        dir = QDir::homePath() + dir.mid(1);
    m_downloadDir = dir.isEmpty() ? QDir::homePath() + "/Downloads/WavePlayer" : dir;
    m_bufferBytes = cfg.get("torrent.buffer_mb", 70).toLongLong() * MB;
    m_maxDownload = cfg.get("torrent.max_download_kbps", 0).toInt() * 1024;
    m_maxUpload = cfg.get("torrent.max_upload_kbps", 0).toInt() * 1024;
    m_portMin = cfg.get("torrent.port_min", 6881).toInt();
    m_portMax = cfg.get("torrent.port_max", 6891).toInt();
    m_seedAfter = cfg.get("torrent.seed_after_download", false).toBool();
    m_seedRatio = cfg.get("torrent.seed_ratio", 1.0).toDouble();
    m_dht = cfg.get("torrent.dht_enabled", true).toBool();
    m_encryption = cfg.get("torrent.encryption", 1).toInt();
    m_connectionsLimit = cfg.get("torrent.connections_limit", 200).toInt();
    m_prealloc = cfg.get("torrent.preallocate", false).toBool();
    m_deleteOnClose = cfg.get("torrent.delete_on_close", false).toBool();
    if (m_session)
        m_session->apply_settings(sessionSettings());
}

lt::settings_pack TorrentEngine::sessionSettings() const
{
    using sp = lt::settings_pack;
    const int enc = m_encryption == 0 ? sp::pe_disabled : m_encryption == 2 ? sp::pe_forced : sp::pe_enabled;
    sp p;
    p.set_str(sp::listen_interfaces, QString("0.0.0.0:%1,[::]:%1").arg(m_portMin).toStdString());
    p.set_int(sp::max_retry_port_bind, std::max(0, m_portMax - m_portMin));   // zauzet port → probaj sledeće do port_max
    p.set_int(sp::download_rate_limit, std::max(0, m_maxDownload));
    p.set_int(sp::upload_rate_limit, std::max(0, m_maxUpload));
    p.set_int(sp::connections_limit, std::max(10, m_connectionsLimit));
    p.set_bool(sp::enable_dht, m_dht);
    p.set_bool(sp::enable_lsd, true);
    p.set_bool(sp::enable_upnp, true);
    p.set_bool(sp::enable_natpmp, true);
    p.set_int(sp::in_enc_policy, enc);
    p.set_int(sp::out_enc_policy, enc);
    // Streaming: brže odustajanje od sporih peer-ova i zahteva
    p.set_int(sp::request_timeout, 10);
    p.set_int(sp::peer_timeout, 20);
    p.set_int(sp::piece_timeout, 5);
    p.set_int(sp::request_queue_time, 1);
    p.set_bool(sp::close_redundant_connections, true);
    p.set_bool(sp::strict_end_game_mode, false);
    p.set_str(sp::user_agent, "WavePlayer/" APP_VERSION " libtorrent");
    return p;
}

// ═══════════════════════════════════════════
//  DODAVANJE / UKLANJANJE
// ═══════════════════════════════════════════

bool TorrentEngine::addTorrent(const QString &source)
{
    try {
        if (!m_session) {
            m_session = std::make_unique<lt::session>(lt::session_params(sessionSettings()));
            qInfo() << "Torrent engine inicijalizovan (libtorrent" << LIBTORRENT_VERSION << ", dir:" << m_downloadDir << ")";
        }
        cancelPlayback();

        lt::add_torrent_params params;
        if (source.startsWith("magnet:"))
            params = lt::parse_magnet_uri(source.toStdString());
        else
            params.ti = std::make_shared<lt::torrent_info>(source.toStdString());
        QDir().mkpath(m_downloadDir);
        params.save_path = m_downloadDir.toStdString();
        params.storage_mode = m_prealloc ? lt::storage_mode_allocate : lt::storage_mode_sparse;
        params.flags |= lt::torrent_flags::sequential_download;
        m_handle = m_session->add_torrent(params);
        if (m_retired.removeAll(m_handle)) m_handle.resume();
    } catch (const std::exception &e) {
        qWarning() << "Greška pri dodavanju torrenta:";
        m_status.errorMessage = QString::fromUtf8(e.what());
        setState(TorrentState::Error);
        return false;
    }
    setState(TorrentState::LoadingMetadata);
    m_timer.start(1000);
    qInfo().noquote() << "Torrent dodat:";
    return true;
}

void TorrentEngine::removeHandle(bool deleteFiles)
{
    if (!m_session || !m_handle.is_valid())
        return;
    m_session->remove_torrent(m_handle, deleteFiles ? lt::session::delete_files : lt::remove_flags_t{});
    m_handle = lt::torrent_handle();
}

void TorrentEngine::resetTorrentState()
{
    m_videoPath.clear();
    m_firstPiece = m_lastPiece = m_pieceLength = 0;
    m_fileSize = m_fileOffset = 0;
    m_metadataReady = m_readyTriggered = m_seedingStopped = false;
    m_lastPlaybackPiece = -1;
    m_tailNeeded.reset();
    m_tailFirstPiece = -1;
    m_lastWaitLog = 0;
    m_status = TorrentStatus();
}

void TorrentEngine::cancelPlayback()
{
    m_timer.stop();
    if (m_handle.is_valid() && m_deleteOnClose) {
        // Keep the handle for cleanup on exit. Never delete files on Stop.
        m_handle.unset_flags(lt::torrent_flags::auto_managed);
        m_handle.pause();
        m_retired.append(m_handle);
        m_handle = {};
    } else removeHandle(false);
    resetTorrentState();
    emit statusUpdated();
}

void TorrentEngine::stop()
{
    m_timer.stop();
    removeHandle(m_deleteOnClose);
    resetTorrentState();
}

void TorrentEngine::shutdown()
{
    stop();
    for (const auto &handle : std::as_const(m_retired))
        if (handle.is_valid()) m_session->remove_torrent(handle,m_deleteOnClose ? lt::session::delete_files : lt::remove_flags_t{});
    m_retired.clear();
    m_session.reset();
}

// ═══════════════════════════════════════════
//  TICK (1 s)
// ═══════════════════════════════════════════

void TorrentEngine::tick()
{
    if (!m_handle.is_valid() || state() == TorrentState::Paused) {
        emit statusUpdated();
        return;
    }
    const lt::torrent_status s = m_handle.status();

    TorrentStatus &st = m_status;
    st.progress = s.progress;
    st.downloadRate = s.download_rate;
    st.uploadRate = s.upload_rate;
    st.numPeers = s.num_peers;
    st.numSeeds = s.num_seeds;
    st.downloaded = s.total_done;
    st.etaSeconds = (s.download_rate > 0 && s.total_wanted > 0) ? (s.total_wanted - s.total_done) / s.download_rate : 0;
    if (s.errc) {
        const QString msg = QString::fromStdString(s.errc.message());
        if (msg != st.errorMessage)
            qWarning() << "Torrent greška:" << msg;
        st.errorMessage = msg;
    }

    // Metadata faza (magnet)
    if (s.state == lt::torrent_status::downloading_metadata || !s.has_metadata) {
        setState(TorrentState::LoadingMetadata);
        emit statusUpdated();
        return;
    }
    if (!m_metadataReady)
        onMetadataReady();
    if (!m_metadataReady) {
        emit statusUpdated();
        return;
    }

    const bool complete = s.state == lt::torrent_status::seeding || s.state == lt::torrent_status::finished;
    const qint64 buffered = complete ? m_fileSize : contiguousBytes(s);
    const qint64 needed = startThreshold();
    if (!complete && !m_readyTriggered) {
        probeMp4Index(buffered);
        reassertEndDeadlines(s);
    }
    const bool tailOk = complete || tailReady(s);

    double progress = std::min(1.0, double(buffered) / std::max<qint64>(1, needed));
    if (!tailOk) {
        progress = std::min(progress, 0.99);
        st.detail = tx("čekam kraj fajla");
    } else {
        st.detail = buffered < needed ? QString("%1/%2 MB").arg(buffered / MB).arg(needed / MB) : QString();
    }
    st.bufferProgress = progress;

    if (!m_readyTriggered) {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (now - m_lastWaitLog >= 10) {   // na 10 s zapiši zašto još čekamo
            m_lastWaitLog = now;
            qInfo().noquote() << QString("Buffering: uzastopno %1/%2 MB, kraj fajla: %3, ↓ %4 KB/s, peers %5")
                                     .arg(buffered / MB).arg(needed / MB)
                                     .arg(tailOk ? "OK" : !endReady(s) ? "čekam poslednje komade" : "čekam MP4 indeks")
                                     .arg(s.download_rate / 1024).arg(s.num_peers);
        }
        if (buffered >= needed && tailOk && QFile::exists(m_videoPath)) {
            m_readyTriggered = true;
            qInfo() << "Buffer spreman (" << buffered / MB << "MB uzastopno), pokrećem playback";
            setState(TorrentState::Ready);
            emit readyToPlay(m_videoPath);
        } else if (s.state == lt::torrent_status::checking_files || s.state == lt::torrent_status::checking_resume_data) {
            setState(TorrentState::Downloading);
        } else {
            setState(TorrentState::Buffering);
        }
    } else if (complete && state() != TorrentState::Streaming) {
        setState(TorrentState::Seeding);
    }

    if (complete && !m_seedingStopped)
        applySeedingPolicy(s);
    emit statusUpdated();
}

void TorrentEngine::setState(TorrentState s) { m_status.state = s; }

bool TorrentEngine::isActive() const
{
    const TorrentState s = state();
    return s != TorrentState::Idle && s != TorrentState::Error && s != TorrentState::Paused;
}

// ═══════════════════════════════════════════
//  METADATA / PRIORITETI
// ═══════════════════════════════════════════

void TorrentEngine::onMetadataReady()
{
    const auto ti = m_handle.torrent_file();
    if (!ti)
        return;
#if LIBTORRENT_VERSION_NUM >= 20100
    const auto &fs = ti->layout();
#else
    const auto &fs = ti->files();
#endif

    // Najveći video fajl; ako nema poznatog formata — najveći fajl uopšte
    int best = -1;
    qint64 bestSize = 0;
    for (bool anyFile : {false, true}) {
        for (int i = 0; i < fs.num_files(); ++i) {
            const lt::file_index_t idx(i);
            const QString ext = QFileInfo(QString::fromStdString(fs.file_path(idx))).suffix().toLower();
            if ((anyFile || VIDEO_EXTS.contains(ext)) && fs.file_size(idx) > bestSize) {
                best = i;
                bestSize = fs.file_size(idx);
            }
        }
        if (best >= 0)
            break;
    }
    if (best < 0) {
        m_status.errorMessage = tx("Torrent ne sadrži fajlove");
        setState(TorrentState::Error);
        return;
    }

    const lt::file_index_t idx(best);
    m_videoPath = m_downloadDir + "/" + QString::fromStdString(fs.file_path(idx));
    m_pieceLength = ti->piece_length();
    m_fileSize = bestSize;
    m_fileOffset = fs.file_offset(idx);
    m_firstPiece = int(m_fileOffset / m_pieceLength);
    m_lastPiece = std::min(int((m_fileOffset + bestSize - 1) / m_pieceLength), ti->num_pieces() - 1);
    m_metadataReady = true;
    m_status.totalSize = ti->total_size();
    qInfo().noquote() << QString("Video fajl: %1 (%2 MB, komadi %3-%4 à %5 KB)")
                             .arg(m_videoPath).arg(bestSize / MB).arg(m_firstPiece).arg(m_lastPiece).arg(m_pieceLength / 1024);

    // Preuzimaj samo video fajl
    std::vector<lt::download_priority_t> files(fs.num_files(), lt::dont_download);
    files[best] = lt::top_priority;
    m_handle.prioritize_files(files);
    prioritizeForStreaming(m_firstPiece);
}

qint64 TorrentEngine::startThreshold() const
{
    const qint64 byFraction = std::max(MIN_START_BUFFER, qint64(m_fileSize * START_BUFFER_FRACTION));
    return std::max<qint64>(1, std::min({m_bufferBytes, byFraction, m_fileSize}));
}

void TorrentEngine::prioritizeForStreaming(int playbackPiece)
{
    const auto ti = m_handle.torrent_file();
    if (!m_metadataReady || !ti)
        return;
    const int first = m_firstPiece, last = m_lastPiece;
    const int start = std::clamp(playbackPiece, first, last);
    const int readahead = std::max<int>(READAHEAD_PIECES, startThreshold() / std::max(1, m_pieceLength));

    std::vector<lt::download_priority_t> prio(ti->num_pieces(), lt::dont_download);
    for (int i = first; i <= last; ++i)
        prio[i] = lt::low_priority;
    for (int i = start; i < std::min(start + readahead, last + 1); ++i)
        prio[i] = lt::top_priority;
    for (int i = first; i < std::min(first + HEADER_PIECES, last + 1); ++i)
        prio[i] = lt::top_priority;
    for (int i = std::max(first, last - TAIL_PIECES); i <= last; ++i)
        prio[i] = lt::top_priority;
    m_handle.prioritize_pieces(prio);

    // Deadline-ovi: komadi ispred pozicije stižu prvi i redom. Pre puštanja i
    // poslednji komadi fajla odmah (MKV Cues / MP4 moov / trajanje su na kraju).
    m_handle.clear_piece_deadlines();
    if (!m_readyTriggered)
        for (int i = std::max(first, last - END_PIECES + 1), n = 0; i <= last; ++i, ++n)
            m_handle.set_piece_deadline(lt::piece_index_t(i), 150 + n * 50);
    for (int i = start, n = 0; i < std::min(start + readahead, last + 1); ++i, ++n)
        m_handle.set_piece_deadline(lt::piece_index_t(i), (n + 1) * DEADLINE_STEP_MS);
}

bool TorrentEngine::hasPiece(const lt::torrent_status &s, int piece) const
{
    return piece < s.pieces.size() && s.pieces.get_bit(lt::piece_index_t(piece));
}

qint64 TorrentEngine::contiguousBytes(const lt::torrent_status &s) const
{
    // Samo uzastopno od početka — mpv čita redom
    int count = 0;
    for (int i = m_firstPiece; i <= m_lastPiece && hasPiece(s, i); ++i)
        ++count;
    return std::min(qint64(count) * m_pieceLength, m_fileSize);
}

// ── MP4 indeks (moov) ──

bool TorrentEngine::isMp4() const { return TAIL_INDEX_EXTS.contains(QFileInfo(m_videoPath).suffix().toLower()); }

void TorrentEngine::probeMp4Index(qint64 contiguous)
{
    // MP4 = niz box-ova [veličina 4B][tip 4B]. moov pre mdat → "faststart", kraj ne
    // treba čekati; mdat prvi → moov počinje posle mdat-a, ti komadi su hitni.
    if (m_tailNeeded)
        return;
    if (!isMp4()) {
        m_tailNeeded = false;
        return;
    }
    QFile f(m_videoPath);
    if (contiguous < 64 || !f.open(QIODevice::ReadOnly))
        return;   // zaglavlje još nije na disku — sledeći put
    qint64 offset = 0;
    for (int n = 0; n < 16; ++n) {
        if (offset + 16 > contiguous)
            return;
        f.seek(offset);
        const QByteArray h = f.read(16);
        if (h.size() < 16)
            return;
        qint64 size = qFromBigEndian<quint32>(h.constData());
        const QByteArray box = h.mid(4, 4);
        if (size == 1)
            size = qint64(qFromBigEndian<quint64>(h.constData() + 8));
        else if (size == 0)
            size = m_fileSize - offset;   // do kraja fajla
        if (box == "moov") {
            m_tailNeeded = false;
            qInfo() << "MP4: indeks (moov) je na početku — ne čekam kraj fajla";
            return;
        }
        if (box == "mdat") {
            const qint64 moovStart = offset + size;
            markTailNeeded(moovStart < m_fileSize ? moovStart : std::max<qint64>(0, m_fileSize - 3 * m_pieceLength));
            return;
        }
        if (size < 8)
            break;   // neispravan box — ne pogađaj dalje
        offset += size;
    }
    // Nije prepoznato — sigurnije je sačekati kraj fajla
    markTailNeeded(std::max<qint64>(0, m_fileSize - 3 * m_pieceLength));
}

void TorrentEngine::markTailNeeded(qint64 moovStartByte)
{
    const int first = std::clamp(int((m_fileOffset + moovStartByte) / std::max(1, m_pieceLength)), m_firstPiece, m_lastPiece);
    m_tailNeeded = true;
    m_tailFirstPiece = first;
    qInfo() << "MP4: indeks (moov) je na kraju — hitno preuzimam komade" << first << "-" << m_lastPiece;
    for (int i = first, n = 0; i <= m_lastPiece; ++i, ++n) {
        m_handle.piece_priority(lt::piece_index_t(i), lt::top_priority);
        m_handle.set_piece_deadline(lt::piece_index_t(i), 100 + n * 50);
    }
}

void TorrentEngine::reassertEndDeadlines(const lt::torrent_status &s)
{
    // libtorrent zna da "zaboravi" deadline tokom prelaza metadata → downloading
    int from = std::max(m_firstPiece, m_lastPiece - END_PIECES + 1);
    if (m_tailNeeded.value_or(false) && m_tailFirstPiece >= 0)
        from = m_tailFirstPiece;
    for (int i = from, n = 0; i <= m_lastPiece; ++i) {
        if (hasPiece(s, i))
            continue;
        m_handle.piece_priority(lt::piece_index_t(i), lt::top_priority);
        m_handle.set_piece_deadline(lt::piece_index_t(i), 100 + n++ * 50);
    }
}

bool TorrentEngine::endReady(const lt::torrent_status &s) const
{
    for (int i = std::max(m_firstPiece, m_lastPiece - END_PIECES + 1); i <= m_lastPiece; ++i)
        if (!hasPiece(s, i))
            return false;
    return true;
}

bool TorrentEngine::tailReady(const lt::torrent_status &s) const
{
    if (!endReady(s))
        return false;
    if (!m_tailNeeded)
        return !isMp4();   // za MP4 sačekaj probe
    if (!*m_tailNeeded)
        return true;
    for (int i = m_tailFirstPiece; i <= m_lastPiece; ++i)
        if (!hasPiece(s, i))
            return false;
    return true;
}

void TorrentEngine::applySeedingPolicy(const lt::torrent_status &s)
{
    // Posle preuzimanja: prestani da deliš (podrazumevano) ili deli do ratio-a.
    // Pauziran torrent zadržava fajl na disku — puštanje se nastavlja normalno.
    QString reason = "seeding posle preuzimanja je isključen";
    if (m_seedAfter) {
        const double wanted = std::max<qint64>(1, s.total_wanted ? s.total_wanted : m_fileSize);
        if (m_seedRatio <= 0 || s.all_time_upload / wanted < m_seedRatio)
            return;   // nastavi seeding (ratio 0 = zauvek)
        reason = QString("dostignut seed ratio %1").arg(m_seedRatio, 0, 'f', 1);
    }
    m_seedingStopped = true;
    m_handle.pause();
    setState(TorrentState::Paused);
    qInfo().noquote() << "Torrent preuzet — prestajem sa deljenjem (" + reason + ")";
}

void TorrentEngine::updatePlaybackPosition(double position, double duration)
{
    if (!m_handle.is_valid() || !m_metadataReady || duration <= 0)
        return;
    const double ratio = std::clamp(position / duration, 0.0, 1.0);
    const qint64 bytePos = qint64(m_firstPiece) * m_pieceLength + qint64(m_fileSize * ratio);
    const int piece = int(bytePos / std::max(1, m_pieceLength));
    // Ponovo prioritizuj samo kad se pozicija pomeri (seek ili par komada)
    if (std::abs(piece - m_lastPlaybackPiece) >= 4) {
        m_lastPlaybackPiece = piece;
        prioritizeForStreaming(piece);
    }
    setStreaming();
}

void TorrentEngine::setStreaming()
{
    if (state() == TorrentState::Ready)
        setState(TorrentState::Streaming);
}

// ═══════════════════════════════════════════
//  POMOĆNE
// ═══════════════════════════════════════════

bool TorrentEngine::isTorrentSource(const QString &source)
{
    return source.startsWith("magnet:") || (source.toLower().endsWith(".torrent") && QFileInfo(source).isFile());
}

QString TorrentEngine::formatSize(qint64 b)
{
    if (b < 1024)
        return QString("%1 B").arg(b);
    if (b < MB)
        return QString("%1 KB").arg(b / 1024.0, 0, 'f', 1);
    if (b < 1024 * MB)
        return QString("%1 MB").arg(double(b) / MB, 0, 'f', 1);
    return QString("%1 GB").arg(double(b) / (1024 * MB), 0, 'f', 2);
}

QString TorrentEngine::formatSpeed(qint64 bps)
{
    if (bps < 1024)
        return QString("%1 B/s").arg(bps);
    if (bps < MB)
        return QString("%1 KB/s").arg(bps / 1024.0, 0, 'f', 1);
    return QString("%1 MB/s").arg(double(bps) / MB, 0, 'f', 2);
}
