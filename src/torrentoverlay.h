#pragma once
// Torrent status (buffer, brzina, peer-ovi, ETA) u donjem levom uglu videa.

#include <QWidget>

class QLabel;
class QProgressBar;
struct TorrentStatus;

class TorrentOverlay : public QWidget {
    Q_OBJECT
public:
    explicit TorrentOverlay(QWidget *parent);
    void updateStatus(const TorrentStatus &status);

protected:
    bool eventFilter(QObject *obj, QEvent *e) override;   // prati resize roditelja

private:
    void reposition();
    QLabel *m_title, *m_speed, *m_progress, *m_peers, *m_upload, *m_eta;
    QProgressBar *m_buffer;
};
