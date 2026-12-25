#include "torrentoverlay.h"
#include "i18n.h"
#include "torrentengine.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QVBoxLayout>

static QLabel *styledLabel(const QString &text, const char *css)
{
    auto *l = new QLabel(text);
    l->setStyleSheet(QString("background: transparent; %1").arg(css));
    return l;
}

TorrentOverlay::TorrentOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedSize(320, 130);
    parent->installEventFilter(this);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *box = new QFrame(this);
    box->setStyleSheet("QFrame { background-color: rgba(0, 0, 0, 185); border-radius: 10px;"
                       " border: 1px solid rgba(255, 255, 255, 0.08); }");
    layout->addWidget(box);

    auto *c = new QVBoxLayout(box);
    c->setContentsMargins(14, 10, 14, 10);
    c->setSpacing(5);

    m_title = styledLabel(tx("⏳ Buffering torrent..."), "color: #ffffff; font-size: 13px; font-weight: bold;");
    c->addWidget(m_title);

    m_buffer = new QProgressBar;
    m_buffer->setFixedHeight(6);
    m_buffer->setRange(0, 1000);
    m_buffer->setTextVisible(false);
    c->addWidget(m_buffer);

    const char *mono = "font-size: 11px; font-family: 'Consolas', monospace;";
    m_speed = styledLabel("↓ 0 KB/s", QString("color: #10b981; %1").arg(mono).toUtf8());
    m_progress = styledLabel("0%", QString("color: #999999; %1").arg(mono).toUtf8());
    auto *row1 = new QHBoxLayout;
    row1->addWidget(m_speed);
    row1->addStretch();
    row1->addWidget(m_progress);
    c->addLayout(row1);

    m_peers = styledLabel("👥 0", "color: #666666; font-size: 10px;");
    m_upload = styledLabel("↑ 0 KB/s", "color: #666666; font-size: 10px; font-family: 'Consolas', monospace;");
    m_eta = styledLabel("", "color: #666666; font-size: 10px;");
    auto *row2 = new QHBoxLayout;
    row2->setSpacing(8);
    row2->addWidget(m_peers);
    row2->addWidget(m_upload);
    row2->addStretch();
    row2->addWidget(m_eta);
    c->addLayout(row2);

    setVisible(false);
}

void TorrentOverlay::updateStatus(const TorrentStatus &st)
{
    QString title;
    switch (st.state) {
    case TorrentState::LoadingMetadata: title = tx("🔍 Učitavanje metapodataka..."); break;
    case TorrentState::Downloading: title = tx("⬇ Preuzimanje..."); break;
    case TorrentState::Buffering:
        title = tx("⏳ Buffering (%1%)").arg(int(st.bufferProgress * 100));
        if (!st.detail.isEmpty())
            title += " — " + st.detail;
        break;
    case TorrentState::Ready: title = tx("✅ Spreman za reprodukciju"); break;
    case TorrentState::Streaming: title = tx("▶ Streaming..."); break;
    case TorrentState::Seeding: title = tx("⬆ Seeding"); break;
    case TorrentState::Paused: title = tx("⏸ Pauzirano"); break;
    case TorrentState::Error: title = "❌ " + st.errorMessage.left(40); break;
    case TorrentState::Idle: break;
    }
    m_title->setText(title);

    m_buffer->setValue(int(st.bufferProgress * 1000));
    const char *chunk = st.bufferProgress >= 1.0 ? "#10b981" : st.bufferProgress > 0.5 ? "#f59e0b" : "#e50914";
    m_buffer->setStyleSheet(QString("QProgressBar { background-color: rgba(255, 255, 255, 0.12); border-radius: 3px; border: none; }"
                                    "QProgressBar::chunk { background-color: %1; border-radius: 3px; }").arg(chunk));

    m_speed->setText("↓ " + TorrentEngine::formatSpeed(st.downloadRate));
    m_upload->setText("↑ " + TorrentEngine::formatSpeed(st.uploadRate));
    m_progress->setText(QString("%1 / %2  (%3%)")
                            .arg(TorrentEngine::formatSize(st.downloaded),
                                 st.totalSize > 0 ? TorrentEngine::formatSize(st.totalSize) : "?")
                            .arg(st.progress * 100, 0, 'f', 1));
    m_peers->setText(tx("👥 %1 (%2 seeds)").arg(st.numPeers).arg(st.numSeeds));

    const qint64 eta = st.etaSeconds, h = eta / 3600, m = (eta % 3600) / 60, s = eta % 60;
    m_eta->setText(eta <= 0 ? QString() : h > 0 ? QString("ETA %1h %2m").arg(h).arg(m)
                                       : m > 0 ? QString("ETA %1m %2s").arg(m).arg(s)
                                               : QString("ETA %1s").arg(s));
    reposition();
    setVisible(true);
    raise();
}

bool TorrentOverlay::eventFilter(QObject *obj, QEvent *e)
{
    if (obj == parentWidget() && e->type() == QEvent::Resize)
        reposition();
    return QWidget::eventFilter(obj, e);
}

void TorrentOverlay::reposition() { move(12, parentWidget()->height() - height() - 12); }
