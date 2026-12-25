#include "playlistpanel.h"
#include "i18n.h"
#include "mpvengine.h"   // isUrl
#include "resumestore.h"   // formatTime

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
#include <QSet>
#include <QStringDecoder>
#include <QVBoxLayout>

static QString mediaFilter()
{
    return tx("Mediji") + " (*.mp4 *.mkv *.avi *.mov *.wmv *.flv *.webm *.mp3 *.flac *.ogg *.wav *.m4a);;"
           + tx("Plejliste") + " (*.m3u *.m3u8);;" + tx("Svi fajlovi") + " (*)";
}

static const int CURRENT_ROLE = Qt::UserRole + 1;
static const int DURATION_ROLE = Qt::UserRole + 2;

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
    header->setSpacing(4);
    auto *title = new QLabel(tx("Playlist"), this);
    title->setObjectName("panelHeader");
    auto *addBtn = new QPushButton("+", this);
    auto *clearBtn = new QPushButton("🗑", this);
    for (auto *b : {addBtn, clearBtn}) {
        b->setObjectName("panelBtn");
        b->setFixedSize(28, 28);
    }
    addBtn->setToolTip(tx("Dodaj fajlove"));
    clearBtn->setToolTip(tx("Isprazni plejlistu"));
    header->addWidget(title);
    header->addStretch();
    header->addWidget(addBtn);
    header->addWidget(clearBtn);
    auto *closeBtn = new QPushButton("×", this);
    closeBtn->setObjectName("playlistClose");
    closeBtn->setFixedSize(28, 28);
    closeBtn->setToolTip(tx("Zatvori plejlistu (L)"));
    closeBtn->setAccessibleName(tx("Zatvori plejlistu"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    header->addSpacing(4);
    header->addWidget(closeBtn);
    connect(closeBtn, &QPushButton::clicked, this, &PlaylistPanel::closeRequested);

    auto *search = new QLineEdit(this);
    search->setObjectName("searchEdit");
    search->setPlaceholderText(tx("Pretraži..."));
    search->setClearButtonEnabled(true);

    m_list = new QListWidget(this);
    m_list->setObjectName("playlistWidget");
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);

    m_info = new QLabel(tx("Stavki: %1").arg(0), this);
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
        m_list->item(i)->setData(CURRENT_ROLE, i == index);
    }

    m_list->setCurrentRow(index);
}

void PlaylistPanel::setDuration(int index, double seconds)
{
    if (QListWidgetItem *item = m_list->item(index)) {
        item->setData(DURATION_ROLE, seconds);
        updateText(index);
    }
}

void PlaylistPanel::setShowDuration(bool show)
{
    m_showDuration = show;
    for (int i = 0; i < m_list->count(); ++i)
        updateText(i);
}

void PlaylistPanel::updateText(int index)
{
    QListWidgetItem *item = m_list->item(index);
    const double dur = item->data(DURATION_ROLE).toDouble();
    item->setText(displayName(item->data(Qt::UserRole).toString()) + (m_showDuration && dur > 0 ? "   " + formatTime(dur) : QString()));
}

int PlaylistPanel::currentIndex() const
{
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->data(CURRENT_ROLE).toBool())
            return i;
    return -1;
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
    m_info->setText(tx("Stavki: %1").arg(n));
}

void PlaylistPanel::onAddFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tx("Dodaj fajlove"), QString(), mediaFilter());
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

static const int MAX_M3U_DEPTH = 16;

// Liste u listi se razvijaju na licu mesta. Svaka se čita jednom, pa lista koja
// sadrži samu sebe ne može da se vrti u krug.
static QStringList readM3u(const QString &m3uPath, QSet<QString> &seen, int depth)
{
    QStringList entries;
    const QString id = QFileInfo(m3uPath).canonicalFilePath();
    if (depth > MAX_M3U_DEPTH || seen.contains(id)) {
        qWarning() << "M3U preskočen, već je učitan ili je preduboko ugnežđen:" << m3uPath;
        return entries;
    }
    if (!id.isEmpty())
        seen.insert(id);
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
        if (isUrl(line)) {
            entries << line;
            continue;
        }
        const QString path = QDir::cleanPath(QDir::isAbsolutePath(line) ? line : dir.filePath(line));
        const QString ext = QFileInfo(path).suffix().toLower();
        if (ext == "m3u" || ext == "m3u8")
            entries += readM3u(path, seen, depth + 1);
        else
            entries << path;
    }
    qInfo() << "M3U parsiran:" << m3uPath << "→" << entries.size() << "stavki";
    return entries;
}

QStringList PlaylistPanel::parseM3u(const QString &m3uPath)
{
    QSet<QString> seen;
    return readM3u(m3uPath, seen, 0);
}
