#include "welcomewidget.h"
#include "i18n.h"
#include "mediautil.h"
#include "resumestore.h"

#include <QDateTime>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

static const QStringList AUDIO_EXTS = {"mp3", "flac", "ogg", "wav", "m4a", "opus", "aac", "wma"};

void ClickableFrame::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        emit clicked();
    QFrame::mousePressEvent(e);
}

// QLabel koji propušta mouse evente na parent frame
static QLabel *label(const QString &text, const char *name)
{
    auto *l = new QLabel(text);
    l->setObjectName(name);
    l->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    return l;
}

// Ime fajla koje popunjava širinu, a višak skraćuje sa „…”
class ElidedLabel : public QLabel {
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(contentsRect(), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                         fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width()));
    }
};

static ClickableFrame *modeCard(const QString &icon, const QString &title, const QString &desc, const QString &hotkey)
{
    auto *card = new ClickableFrame;
    card->setObjectName("welcomeCard");
    card->setCursor(Qt::PointingHandCursor);
    card->setFixedHeight(160);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(8);
    auto *top = new QHBoxLayout;
    top->addStretch();
    top->addWidget(label(hotkey, "welcomeHotkey"));
    layout->addLayout(top);
    layout->addWidget(label(icon, "welcomeCardIcon"));
    layout->addWidget(label(title, "welcomeCardTitle"));
    auto *d = label(desc, "welcomeCardDesc");
    d->setWordWrap(true);
    layout->addWidget(d);
    layout->addStretch();
    return card;
}

static QString sizeText(qint64 size)
{
    if (size >= 1073741824)
        return QString("%1 GB").arg(size / 1073741824.0, 0, 'f', 1);
    if (size >= 1048576)
        return QString("%1 MB").arg(size / 1048576);
    if (size >= 1024)
        return QString("%1 KB").arg(size / 1024);
    return QString("%1 B").arg(size);
}

static QString relativeTime(const QFileInfo &fi)
{
    if (!fi.exists())
        return {};
    const double hours = fi.lastModified().secsTo(QDateTime::currentDateTime()) / 3600.0;
    if (hours < 1)
        return tx("Upravo");
    if (hours < 24)
        return tx("Pre %1h").arg(int(hours));
    if (hours < 48)
        return tx("Juče");
    const int days = int(hours / 24);
    return days < 30 ? tx("Pre %1d").arg(days) : fi.lastModified().toString("dd.MM.yyyy");
}

static ClickableFrame *recentItem(const QString &path, const std::optional<QPair<double, double>> &resume)
{
    auto *item = new ClickableFrame;
    item->setObjectName("recentItem");
    item->setCursor(Qt::PointingHandCursor);
    item->setFixedHeight(52);

    const QFileInfo fi(path);
    const QString ext = fi.suffix().toLower();
    const bool audio = AUDIO_EXTS.contains(ext);
    const QString icon = audio ? "🎵" : (ext == "torrent" || path.startsWith("magnet:")) ? "🧲" : "🎬";

    auto *layout = new QHBoxLayout(item);
    layout->setContentsMargins(16, 8, 16, 8);
    layout->setSpacing(12);
    auto *iconLabel = label(icon, "recentIcon");
    iconLabel->setFixedWidth(28);
    iconLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(iconLabel);

    auto *info = new QVBoxLayout;
    info->setContentsMargins(0, 0, 0, 0);
    info->setSpacing(1);
    auto *name = new ElidedLabel(fi.fileName());
    name->setObjectName("recentName");
    name->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    item->setToolTip(path);
    info->addWidget(name);

    QString meta = audio ? tx("Audio") : tx("Video");
    meta += " • " + (fi.exists() ? sizeText(fi.size()) : tx("fajl nije dostupan"));
    if (resume) {
        const auto [pos, dur] = *resume;
        const int pct = dur > 0 ? int(pos / dur * 100) : 0;
        meta += tx(" • ▶ nastavak od %1 (%2%)").arg(formatTime(pos)).arg(pct);
    }
    info->addWidget(label(meta, "recentMeta"));
    layout->addLayout(info, 1);

    const QString time = relativeTime(fi);
    if (!time.isEmpty())
        layout->addWidget(label(time, "recentTime"));
    return item;
}

WelcomeWidget::WelcomeWidget(QWidget *parent) : QWidget(parent)
{
    setObjectName("welcomeWidget");
    setAttribute(Qt::WA_StyledBackground);   // bez ovoga Qt ne crta pozadinu iz teme, pa se vidi desktop
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *scroll = new QScrollArea;
    scroll->setObjectName("welcomeScroll");
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *content = new QWidget;
    content->setObjectName("welcomeContent");
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(48, 40, 48, 40);
    layout->setSpacing(0);

    auto *logo = new QLabel("WavePlayer");
    logo->setObjectName("welcomeLogo");
    logo->setAlignment(Qt::AlignCenter);
    layout->addWidget(logo);
    layout->addSpacing(8);
    auto *subtitle = new QLabel(tx("Izaberite način reprodukcije"));
    subtitle->setObjectName("welcomeSubtitle");
    subtitle->setAlignment(Qt::AlignCenter);
    layout->addWidget(subtitle);
    layout->addSpacing(40);

    auto *cards = new QHBoxLayout;
    cards->setSpacing(20);
    auto *open = modeCard("📂", tx("Otvori fajl"), tx("MP4, MKV, AVI, MP3, FLAC i drugi formati sa računara"), "Ctrl+O");
    auto *torrent = modeCard("🧲", tx("Torrent stream"), tx("Streamuj video iz magnet linkova ili .torrent fajlova"), "Ctrl+T");
    auto *url = modeCard("🌐", tx("Mrežni stream"), tx("Unesi URL za direktan stream sa interneta"), "Ctrl+U");
    connect(open, &ClickableFrame::clicked, this, &WelcomeWidget::openFileRequested);
    connect(torrent, &ClickableFrame::clicked, this, &WelcomeWidget::openTorrentRequested);
    connect(url, &ClickableFrame::clicked, this, &WelcomeWidget::openUrlRequested);
    cards->addWidget(open);
    cards->addWidget(torrent);
    cards->addWidget(url);
    layout->addLayout(cards);
    layout->addSpacing(40);

    auto *recent = new QFrame;
    recent->setObjectName("recentContainer");
    auto *recentLayout = new QVBoxLayout(recent);
    recentLayout->setContentsMargins(24, 20, 24, 20);
    recentLayout->setSpacing(12);

    auto *header = new QHBoxLayout;
    auto *headerLabel = new QLabel(tx("📋  Nedavno otvarani"));
    headerLabel->setObjectName("recentHeader");
    header->addWidget(headerLabel);
    header->addStretch();
    auto *clearBtn = new QPushButton(tx("Očisti istoriju"));
    clearBtn->setObjectName("recentClearBtn");
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->setFlat(true);
    connect(clearBtn, &QPushButton::clicked, this, [this] {
        emit clearRecentRequested();
        clearFileList();
        m_empty->setVisible(true);
    });
    header->addWidget(clearBtn);
    recentLayout->addLayout(header);

    m_fileList = new QVBoxLayout;
    m_fileList->setSpacing(4);
    m_fileList->setContentsMargins(0, 0, 0, 0);
    recentLayout->addLayout(m_fileList);

    m_empty = new QLabel(tx("Nema nedavnih fajlova"));
    m_empty->setObjectName("recentEmpty");
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setVisible(false);
    recentLayout->addWidget(m_empty);

    layout->addWidget(recent);
    layout->addStretch();

    auto *hint = new QLabel(tx("Ili prevucite fajl direktno u prozor"));
    hint->setObjectName("welcomeDropHint");
    hint->setAlignment(Qt::AlignCenter);
    layout->addSpacing(20);
    auto *footer = new QHBoxLayout;
    auto *playlist = new QPushButton(tx("Plejlista"));
    auto *settings = new QPushButton(tx("Podešavanja"));
    for (auto *button : {playlist, settings}) {
        button->setObjectName("recentClearBtn");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
    }
    connect(playlist, &QPushButton::clicked, this, &WelcomeWidget::playlistRequested);
    connect(settings, &QPushButton::clicked, this, &WelcomeWidget::settingsRequested);
    footer->addStretch();
    footer->addWidget(playlist);
    footer->addWidget(hint);
    footer->addWidget(settings);
    footer->addStretch();
    layout->addLayout(footer);

    scroll->setWidget(content);
    outer->addWidget(scroll);
}

void WelcomeWidget::setRecentFiles(const QStringList &paths, const QHash<QString, QPair<double, double>> &progress)
{
    clearFileList();
    m_empty->setVisible(paths.isEmpty());
    // Premešten fajl ostavlja staru putanju; ona se ne prikazuje uz novu. Opšta imena
    // (01.mkv, S01E01.mkv) i različita trajanja znače drugi fajl. Ostali
    // nedostupni ostaju, jer mogu biti na disku koji trenutno nije priključen.
    QHash<QString, QString> available;
    for (const QString &path : paths)
        if (QFileInfo::exists(path))
            available.insert(QFileInfo(path).fileName(), path);
    auto moved = [&progress](const QString &old, const QString &current) {
        if (current.isEmpty())
            return false;
        const QString title = parseMediaFilename(QFileInfo(old).fileName()).title;
        if (std::none_of(title.begin(), title.end(), [](QChar c) { return c.isLetter(); }))
            return false;
        const double a = progress.value(ResumeStore::keyFor(old)).second;
        const double b = progress.value(ResumeStore::keyFor(current)).second;
        return a <= 0 || b <= 0 || std::abs(a - b) <= 2;
    };
    int shown = 0;
    for (const QString &path : paths) {
        if (!QFileInfo::exists(path) && moved(path, available.value(QFileInfo(path).fileName())))
            continue;
        if (++shown > 8)
            break;
        const QString key = ResumeStore::keyFor(path);
        auto *item = recentItem(path, progress.contains(key) ? std::optional(progress.value(key)) : std::nullopt);
        connect(item, &ClickableFrame::clicked, this, [this, path] { emit fileSelected(path); });
        m_fileList->addWidget(item);
    }
}

void WelcomeWidget::clearFileList()
{
    while (QLayoutItem *child = m_fileList->takeAt(0)) {
        if (child->widget())
            child->widget()->deleteLater();
        delete child;
    }
}
