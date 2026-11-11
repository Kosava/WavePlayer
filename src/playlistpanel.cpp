#include "playlistpanel.h"
#include "mpvengine.h"   // isUrl

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStringDecoder>
#include <QVBoxLayout>

static const char *MEDIA_FILTER =
    "Media Files (*.mp4 *.mkv *.avi *.mov *.wmv *.flv *.webm *.mp3 *.flac *.ogg *.wav *.m4a);;"
    "Playlists (*.m3u *.m3u8);;All Files (*)";

static QString displayName(const QString &path)
{
    QString name = path.section('/', -1);
    if (name.contains('.'))
        name = name.section('.', 0, -2);   // bez ekstenzije
    return name;
}

PlaylistPanel::PlaylistPanel(QWidget *parent) : QFrame(parent)
{
    setObjectName("sidePanel");
    setFixedWidth(320);
    setVisible(false);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    auto *title = new QLabel("Playlist", this);
    title->setObjectName("panelHeader");
    auto *addBtn = new QPushButton("+", this);
    auto *clearBtn = new QPushButton("🗑", this);
    for (auto *b : {addBtn, clearBtn}) {
        b->setObjectName("panelBtn");
        b->setFixedSize(28, 28);
    }
    addBtn->setToolTip("Add files");
    clearBtn->setToolTip("Clear playlist");
    header->addWidget(title);
    header->addStretch();
    header->addWidget(addBtn);
    header->addWidget(clearBtn);

    auto *search = new QLineEdit(this);
    search->setObjectName("searchEdit");
    search->setPlaceholderText("Search...");
    search->setClearButtonEnabled(true);

    m_list = new QListWidget(this);
    m_list->setObjectName("playlistWidget");
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);

    m_info = new QLabel("0 items", this);
    m_info->setObjectName("infoLabel");
    m_info->setAlignment(Qt::AlignCenter);

    layout->addLayout(header);
    layout->addWidget(search);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_info);

    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        emit itemDoubleClicked(m_list->row(item));
    });
    connect(search, &QLineEdit::textChanged, this, [this](const QString &text) {
        for (int i = 0; i < m_list->count(); ++i)
            m_list->item(i)->setHidden(!m_list->item(i)->text().contains(text, Qt::CaseInsensitive));
    });
    connect(addBtn, &QPushButton::clicked, this, &PlaylistPanel::onAddFiles);
    connect(clearBtn, &QPushButton::clicked, this, &PlaylistPanel::clear);
}

void PlaylistPanel::addPath(const QString &path)
{
    auto *item = new QListWidgetItem(displayName(path));
    item->setToolTip(path);
    item->setData(Qt::UserRole, path);
    m_list->addItem(item);
    updateInfo();
}

void PlaylistPanel::clear()
{
    m_list->clear();
    updateInfo();
}

void PlaylistPanel::setCurrent(int index)
{
    for (int i = 0; i < m_list->count(); ++i) {
        QFont f = m_list->item(i)->font();
        f.setBold(i == index);
        m_list->item(i)->setFont(f);
    }
    m_list->setCurrentRow(index);
}

QString PlaylistPanel::path(int index) const
{
    const QListWidgetItem *item = m_list->item(index);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

int PlaylistPanel::count() const { return m_list->count(); }

void PlaylistPanel::updateInfo()
{
    const int n = m_list->count();
    m_info->setText(QString("%1 item%2").arg(n).arg(n == 1 ? "" : "s"));
}

void PlaylistPanel::onAddFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, "Add Files", QString(), MEDIA_FILTER);
    QStringList media;
    for (const QString &f : files) {
        const QString ext = QFileInfo(f).suffix().toLower();
        if (ext == "m3u" || ext == "m3u8")
            media += parseM3u(f);
        else
            media << f;
    }
    if (!media.isEmpty())
        emit filesAdded(media);
}

QStringList PlaylistPanel::parseM3u(const QString &m3uPath)
{
    QStringList entries;
    QFile f(m3uPath);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "Ne mogu da pročitam M3U:" << m3uPath;
        return entries;
    }
    const QByteArray raw = f.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString content = utf8(raw);
    if (utf8.hasError())
        content = QString::fromLatin1(raw);   // probaj UTF-8 pa latin-1

    const QDir dir = QFileInfo(m3uPath).absoluteDir();
    for (QString line : content.split('\n')) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#'))   // komentari / #EXTINF
            continue;
        if (isUrl(line))
            entries << line;
        else
            entries << QDir::cleanPath(QDir::isAbsolutePath(line) ? line : dir.filePath(line));
    }
    qInfo() << "M3U parsiran:" << m3uPath << "→" << entries.size() << "stavki";
    return entries;
}
