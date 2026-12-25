#include "youtubedialog.h"
#include "i18n.h"
#include "config.h"
#include "youtube.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

static QProgressBar *busyBar()
{
    auto *p = new QProgressBar;
    p->setRange(0, 0);
    p->setFixedHeight(3);
    p->setTextVisible(false);
    p->setVisible(false);
    return p;
}

static QPushButton *button(const QString &text, const char *object)
{
    auto *b = new QPushButton(text);
    b->setObjectName(object);
    return b;
}

static QString elide(const QString &s, int n) { return s.size() > n ? s.left(n - 3) + "..." : s; }

YouTubeDialog::YouTubeDialog(Config &config, QWidget *parent)
    : QDialog(parent), m_config(config), m_search(new YouTube(this)), m_playlist(new YouTube(this))
{
    setWindowTitle("YouTube");
    setObjectName("settingsDialog");   // tamna pozadina teme
    setMinimumSize(750, 550);
    setModal(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    auto *header = new QLabel("▶  YouTube");
    header->setStyleSheet("font-size: 18px; font-weight: bold;");
    layout->addWidget(header);

    // ── Pretraga ──
    auto *searchTab = new QWidget;
    auto *sl = new QVBoxLayout(searchTab);
    sl->setContentsMargins(0, 8, 0, 0);
    auto *sr = new QHBoxLayout;
    m_searchEdit = new QLineEdit;
    m_searchEdit->setObjectName("searchEdit");
    m_searchEdit->setPlaceholderText(tx("Pretraži YouTube..."));
    sr->addWidget(m_searchEdit, 1);
    m_searchBtn = button(tx("🔍  Traži"), "settingsPrimaryBtn");
    sr->addWidget(m_searchBtn);
    sl->addLayout(sr);
    sl->addWidget(m_searchProgress = busyBar());
    m_searchList = new QListWidget;
    m_searchList->setObjectName("playlistWidget");
    m_searchList->setAlternatingRowColors(true);
    m_searchList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    sl->addWidget(m_searchList, 1);
    m_searchInfo = new QLabel(YouTube::available() ? tx("Unesite pojam za pretragu") : tx("⚠ yt-dlp nije instaliran (sudo pacman -S yt-dlp)"));
    m_searchInfo->setObjectName("infoLabel");
    m_searchInfo->setAlignment(Qt::AlignCenter);
    m_searchInfo->setWordWrap(true);
    sl->addWidget(m_searchInfo);

    // ── URL / Playlista ──
    auto *urlTab = new QWidget;
    auto *ul = new QVBoxLayout(urlTab);
    ul->setContentsMargins(0, 8, 0, 0);
    ul->addWidget(new QLabel(tx("<b>YouTube URL ili Playlist URL:</b>")));
    auto *ur = new QHBoxLayout;
    m_urlEdit = new QLineEdit;
    m_urlEdit->setObjectName("searchEdit");
    m_urlEdit->setPlaceholderText("https://www.youtube.com/watch?v=...  /  playlist?list=...");
    ur->addWidget(m_urlEdit, 1);
    auto *urlPlay = button(tx("▶  Pusti"), "settingsPrimaryBtn");
    auto *urlAdd = button(tx("➕  Dodaj"), "settingsSecondaryBtn");
    ur->addWidget(urlPlay);
    ur->addWidget(urlAdd);
    ul->addLayout(ur);
    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setObjectName("settingsSeparator");
    ul->addWidget(sep);
    ul->addWidget(new QLabel(tx("<b>Playlist sadržaj:</b>")));
    ul->addWidget(m_urlProgress = busyBar());
    m_playlistList = new QListWidget;
    m_playlistList->setObjectName("playlistWidget");
    m_playlistList->setAlternatingRowColors(true);
    m_playlistList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ul->addWidget(m_playlistList, 1);
    auto *pr = new QHBoxLayout;
    m_urlInfo = new QLabel(tx("Nalepite YouTube playlist URL iznad"));
    m_urlInfo->setObjectName("infoLabel");
    m_urlInfo->setWordWrap(true);
    pr->addWidget(m_urlInfo, 1);
    m_loadBtn = button(tx("📋  Učitaj playlistu"), "settingsSecondaryBtn");
    m_addAllBtn = button(tx("➕  Dodaj sve u playlist"), "settingsPrimaryBtn");
    m_addAllBtn->setEnabled(false);
    pr->addWidget(m_loadBtn);
    pr->addWidget(m_addAllBtn);
    ul->addLayout(pr);

    m_tabs = new QTabWidget;
    m_tabs->addTab(searchTab, tx("🔍  Pretraga"));
    m_tabs->addTab(urlTab, tx("🔗  URL / Playlista"));
    layout->addWidget(m_tabs, 1);

    // ── Dno ──
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(new QLabel(tx("Kvalitet:")));
    m_quality = new QComboBox;
    m_quality->setObjectName("settingsCombo");
    m_quality->setMinimumWidth(140);
    m_quality->setToolTip(tx("Kvalitet videa/audio — „Samo zvuk” je idealan za muziku"));
    const auto qualities = youtubeQualities();
    for (const auto &q : qualities)
        m_quality->addItem(q.first, q.second);
    m_searchEdit->setFocus();
    m_quality->setCurrentIndex(qBound(0, m_config.get("plugins.youtube.default_quality", 0).toInt(), int(qualities.size()) - 1));
    bottom->addWidget(m_quality);
    bottom->addStretch();
    m_playBtn = button(tx("▶  Pusti"), "settingsPrimaryBtn");
    m_addBtn = button(tx("➕  Dodaj u playlist"), "settingsSecondaryBtn");
    auto *close = button(tx("Zatvori"), "settingsSecondaryBtn");
    m_playBtn->setEnabled(false);
    m_addBtn->setEnabled(false);
    bottom->addWidget(m_playBtn);
    bottom->addWidget(m_addBtn);
    bottom->addWidget(close);
    layout->addLayout(bottom);

    connect(m_searchEdit, &QLineEdit::returnPressed, this, &YouTubeDialog::startSearch);
    connect(m_searchBtn, &QPushButton::clicked, this, &YouTubeDialog::startSearch);
    connect(m_searchList, &QListWidget::itemSelectionChanged, this, [this] {
        const bool sel = !m_searchList->selectedItems().isEmpty();
        m_playBtn->setEnabled(sel);
        m_addBtn->setEnabled(sel);
    });
    connect(m_searchList, &QListWidget::itemDoubleClicked, this, &YouTubeDialog::onPlay);
    connect(m_urlEdit, &QLineEdit::returnPressed, this, &YouTubeDialog::onUrlAction);
    connect(urlPlay, &QPushButton::clicked, this, [this] { play(m_urlEdit->text().trimmed()); });
    connect(urlAdd, &QPushButton::clicked, this, [this] { add({m_urlEdit->text().trimmed()}, m_urlInfo); });
    connect(m_loadBtn, &QPushButton::clicked, this, &YouTubeDialog::loadPlaylist);
    connect(m_addAllBtn, &QPushButton::clicked, this, [this] {
        QStringList urls;
        for (int i = 0; i < m_playlistList->count(); ++i)
            urls << m_playlistList->item(i)->data(Qt::UserRole).toString();
        add(urls, m_urlInfo);
    });
    connect(m_playlistList, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *it) { play(it->data(Qt::UserRole).toString()); });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int tab) {
        m_playBtn->setEnabled(tab == 1 || !m_searchList->selectedItems().isEmpty());
        m_addBtn->setEnabled(m_playBtn->isEnabled());
    });
    connect(m_playBtn, &QPushButton::clicked, this, &YouTubeDialog::onPlay);
    connect(m_addBtn, &QPushButton::clicked, this, &YouTubeDialog::onAdd);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);

    connect(m_search, &YouTube::results, this, [this](const QList<YtResult> &items) {
        m_searchProgress->setVisible(false);
        m_searchBtn->setEnabled(true);
        m_searchInfo->setText(items.isEmpty() ? tx("Nema rezultata") : tx("%1 rezultata").arg(items.size()));
        for (const YtResult &r : items) {
            QStringList meta{"⏱ " + (r.isLive ? QString("LIVE") : r.durationSeconds ? formatYtDuration(r.durationSeconds) : "?")};
            if (r.views > 0)
                meta << "👁 " + formatViews(r.views);
            if (r.isLive)
                meta << "🔴 LIVE";
            auto *item = new QListWidgetItem(elide(r.title, 65) + (r.channel.isEmpty() ? "" : "  [" + r.channel + "]")
                                             + "\n    " + meta.join(" • "));
            item->setData(Qt::UserRole, r.url);
            item->setSizeHint(QSize(0, 48));
            m_searchList->addItem(item);
        }
    });
    connect(m_search, &YouTube::failed, this, [this](const QString &e) {
        m_searchProgress->setVisible(false);
        m_searchBtn->setEnabled(true);
        m_searchInfo->setText(tx("Greška: ") + e);
    });
    connect(m_playlist, &YouTube::results, this, [this](const QList<YtResult> &items) {
        m_urlProgress->setVisible(false);
        m_loadBtn->setEnabled(true);
        m_addAllBtn->setEnabled(!items.isEmpty());
        m_urlInfo->setText(items.isEmpty() ? tx("Playlista je prazna ili nije pronađena") : tx("📋  %1 stavki u playlisti").arg(items.size()));
        int n = 0;
        for (const YtResult &r : items) {
            auto *item = new QListWidgetItem(QString("%1. %2%3  ⏱ %4").arg(++n).arg(elide(r.title, 60),
                                             r.channel.isEmpty() ? "" : "  [" + r.channel + "]",
                                             r.durationSeconds ? formatYtDuration(r.durationSeconds) : "?"));
            item->setData(Qt::UserRole, r.url);
            m_playlistList->addItem(item);
        }
    });
    connect(m_playlist, &YouTube::failed, this, [this](const QString &e) {
        m_urlProgress->setVisible(false);
        m_loadBtn->setEnabled(true);
        m_urlInfo->setText(tx("Greška: ") + e);
    });
}

QString YouTubeDialog::qualityFormat() const { return m_quality->currentData().toString(); }
QString YouTubeDialog::qualityLabel() const { return m_quality->currentText(); }

void YouTubeDialog::startSearch()
{
    const QString q = m_searchEdit->text().trimmed();
    if (q.isEmpty())
        return;
    if (isYouTubeUrl(q)) {   // URL u pretrazi → URL tab
        m_urlEdit->setText(q);
        m_tabs->setCurrentIndex(1);
        onUrlAction();
        return;
    }
    m_searchList->clear();
    m_searchProgress->setVisible(true);
    m_searchBtn->setEnabled(false);
    m_searchInfo->setText(tx("Pretražujem..."));
    m_search->search(q);
}

void YouTubeDialog::loadPlaylist()
{
    const QString url = m_urlEdit->text().trimmed();
    if (url.isEmpty())
        return;
    m_playlistList->clear();
    m_urlProgress->setVisible(true);
    m_loadBtn->setEnabled(false);
    m_addAllBtn->setEnabled(false);
    m_urlInfo->setText(tx("Učitavam playlistu..."));
    m_playlist->playlist(url, m_config.get("plugins.youtube.max_playlist_items", 100).toInt());
}

void YouTubeDialog::onUrlAction()
{
    const QString url = m_urlEdit->text().trimmed();
    if (url.contains("playlist?list=") || url.contains("&list="))
        loadPlaylist();
    else
        play(url);
}

void YouTubeDialog::play(const QString &url)
{
    if (url.isEmpty())
        return;
    m_config.set("plugins.youtube.default_quality", m_quality->currentIndex());
    emit playRequested(url);
    accept();
}

void YouTubeDialog::add(const QStringList &urls, QLabel *info)
{
    QStringList clean = urls;
    clean.removeAll(QString());
    if (clean.isEmpty())
        return;
    m_config.set("plugins.youtube.default_quality", m_quality->currentIndex());
    emit addRequested(clean);
    info->setText(tx("➕  Dodato %1 u playlist").arg(clean.size()));
}

QStringList YouTubeDialog::selectedUrls(QListWidget *list)
{
    QStringList urls;
    for (QListWidgetItem *it : list->selectedItems())
        urls << it->data(Qt::UserRole).toString();
    return urls;
}

void YouTubeDialog::onPlay()
{
    if (m_tabs->currentIndex() == 1) {
        play(m_urlEdit->text().trimmed());
    } else if (QListWidgetItem *it = m_searchList->currentItem()) {
        play(it->data(Qt::UserRole).toString());
    }
}

void YouTubeDialog::onAdd()
{
    if (m_tabs->currentIndex() == 1)
        add({m_urlEdit->text().trimmed()}, m_urlInfo);
    else
        add(selectedUrls(m_searchList), m_searchInfo);
}
