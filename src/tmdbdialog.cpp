#include "tmdbdialog.h"
#include "i18n.h"
#include "config.h"
#include "themes.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

static QLabel *label(const QString &css, bool wrap = true)
{
    auto *l = new QLabel;
    l->setWordWrap(wrap);
    l->setStyleSheet(css);
    return l;
}

TmdbDialog::TmdbDialog(const Config &config, const QString &filePath, QWidget *parent)
    : QDialog(parent), m_tmdb(config), m_filePath(filePath)
{
    setWindowTitle(tx("🎬 Metapodaci filma"));
    setMinimumSize(700, 500);
    resize(780, 600);

    const Theme c = getTheme(config.get("ui.theme", "midnight_red").toString());
    m_bgColor = c["bg_primary"];
    m_border = c["border"];
    setStyleSheet(QString("QDialog { background-color: %1; color: %2; }"
                          "QLabel { color: %2; background: transparent; }"
                          "QScrollArea { background: transparent; border: none; }"
                          "QPushButton { background-color: %3; color: %2; border: 1px solid %4; border-radius: 6px;"
                          " padding: 8px 16px; font-size: 13px; }"
                          "QPushButton:hover { background-color: %5; border-color: %5; }"
                          "QPushButton#accentBtn { background-color: %6; color: #ffffff; border: none; font-weight: bold; }"
                          "QPushButton#accentBtn:hover { background-color: %7; }")
                      .arg(c["bg_primary"], c["text_primary"], c["bg_tertiary"], c["border"], c["border_hover"],
                           c["accent"], c["accent_hover"]));

    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);

    m_backdropFrame = new QFrame;
    m_backdropFrame->setFixedHeight(220);
    main->addWidget(m_backdropFrame);
    m_backdropLabel = new QLabel(m_backdropFrame);

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    main->addWidget(scroll);
    auto *content = new QWidget;
    content->setStyleSheet("background: transparent;");
    auto *cl = new QVBoxLayout(content);
    cl->setContentsMargins(24, 0, 24, 20);
    cl->setSpacing(16);
    scroll->setWidget(content);

    auto *top = new QHBoxLayout;
    top->setSpacing(20);
    m_poster = new QLabel("🎬");
    m_poster->setFixedSize(180, 270);
    m_poster->setAlignment(Qt::AlignCenter);
    m_poster->setStyleSheet(QString("background-color: %1; border-radius: 8px; border: 1px solid %2; font-size: 48px; color: %3;")
                                .arg(c["bg_tertiary"], c["border"], c["text_muted"]));
    top->addWidget(m_poster, 0, Qt::AlignTop);

    auto *info = new QVBoxLayout;
    info->setSpacing(8);
    m_title = label(QString("font-size: 22px; font-weight: bold; color: %1;").arg(c["text_primary"]));
    m_title->setText(tx("Učitavanje..."));
    m_genres = label(QString("font-size: 13px; color: %1;").arg(c["text_secondary"]));
    m_rating = label(QString("font-size: 15px; color: %1;").arg(c["accent"]));
    m_runtime = label(QString("font-size: 13px; color: %1;").arg(c["text_secondary"]));
    for (QLabel *l : {m_title, m_genres, m_rating, m_runtime})
        info->addWidget(l);
    auto *buttons = new QHBoxLayout;
    m_imdbBtn = new QPushButton("🔗 IMDb");
    m_imdbBtn->setObjectName("accentBtn");
    m_tmdbBtn = new QPushButton("🌐 TMDb");
    for (QPushButton *b : {m_imdbBtn, m_tmdbBtn}) {
        b->setVisible(false);
        b->setCursor(Qt::PointingHandCursor);
        buttons->addWidget(b);
    }
    buttons->addStretch();
    info->addLayout(buttons);
    info->addStretch();
    top->addLayout(info, 1);
    cl->addLayout(top);

    auto *sep = new QFrame;
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(QString("background-color: %1; max-height: 1px;").arg(c["border"]));
    cl->addWidget(sep);
    m_overview = label(QString("font-size: 13px; color: %1;").arg(c["text_primary"]));
    m_director = label(QString("font-size: 13px; color: %1;").arg(c["text_secondary"]));
    m_cast = label(QString("font-size: 13px; color: %1;").arg(c["text_secondary"]));
    m_loading = label(QString("font-size: 14px; color: %1; padding: 40px;").arg(c["text_muted"]));
    m_loading->setAlignment(Qt::AlignCenter);
    m_loading->setText(tx("⏳ Preuzimanje metapodataka..."));
    for (QLabel *l : {m_overview, m_director, m_cast, m_loading})
        cl->addWidget(l);
    cl->addStretch();

    auto *bottom = new QFrame;
    bottom->setStyleSheet(QString("QFrame { background-color: %1; border-top: 1px solid %2; }").arg(c["bg_secondary"], c["border"]));
    auto *bl = new QHBoxLayout(bottom);
    bl->setContentsMargins(16, 8, 16, 8);
    QLabel *source = label(QString("font-size: 11px; color: %1;").arg(c["text_muted"]), false);
    source->setText("TMDb — The Movie Database");
    bl->addWidget(source);
    bl->addStretch();
    auto *close = new QPushButton(tx("Zatvori"));
    bl->addWidget(close);
    main->addWidget(bottom);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_imdbBtn, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl("https://www.imdb.com/title/" + m_meta.imdbId + "/"));
    });
    connect(m_tmdbBtn, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl(QString("https://www.themoviedb.org/%1/%2").arg(m_meta.mediaType).arg(m_meta.tmdbId)));
    });
    connect(&m_tmdb, &TmdbClient::found, this, &TmdbDialog::showMetadata);
    connect(&m_tmdb, &TmdbClient::imageReady, this, &TmdbDialog::onImage);
    connect(&m_tmdb, &TmdbClient::notFound, this, [this] {
        m_loading->hide();
        m_title->setText(tx("Nije pronađeno"));
        m_overview->setText(tx("Nema rezultata za:\n%1\n\nPokušaj sa tačnim nazivom filma.").arg(QFileInfo(m_filePath).fileName()));
    });
    connect(&m_tmdb, &TmdbClient::failed, this, [this](const QString &err) { m_loading->setText(tx("⚠ Greška: ") + err); });

    if (!m_tmdb.hasApiKey()) {
        m_title->setText("TMDb");
        m_loading->setText(tx("⚠ TMDb API ključ nije podešen.\n\nRegistruj se na themoviedb.org i unesi API ključ\n"
                           "u Podešavanja → Dodaci → TMDb."));
        return;
    }
    m_tmdb.lookup(filePath);
}

void TmdbDialog::showMetadata(const MediaMetadata &m)
{
    m_meta = m;
    m_loading->hide();
    m_title->setText(m.year ? QString("%1  (%2)").arg(m.title).arg(m.year) : m.title);

    QStringList parts;
    if (!m.genres.isEmpty())
        parts << m.genres.mid(0, 4).join(" · ");
    parts << (m.mediaType == "tv" ? tx("📺 Serija") : tx("🎬 Film"));
    m_genres->setText(parts.join("   "));

    if (m.rating > 0) {
        const int full = int(m.rating / 2);
        const bool half = m.rating / 2 - full >= 0.5;
        const QString stars = QString("★").repeated(full) + (half ? "½" : "") + QString("☆").repeated(5 - full - half);
        m_rating->setText(tx("%1  %2 / 10   (%3 glasova)").arg(stars).arg(m.rating, 0, 'f', 1).arg(QLocale().toString(m.voteCount)));
    }
    QString runtime;
    if (m.runtime > 0)
        runtime = m.runtime >= 60 ? QString("⏱ %1h %2min").arg(m.runtime / 60).arg(m.runtime % 60) : QString("⏱ %1 min").arg(m.runtime);
    if (m.season && m.episode) {
        QString ep = tx("Sezona %1, Epizoda %2").arg(m.season).arg(m.episode);
        if (!m.episodeTitle.isEmpty())
            ep += " — " + m.episodeTitle;
        runtime = runtime.isEmpty() ? ep : runtime + "   |   " + ep;
    }
    m_runtime->setText(runtime);
    m_overview->setText(m.overview.isEmpty() ? tx("Opis nije dostupan.") : m.overview);
    if (!m.director.isEmpty())
        m_director->setText(tx("🎬  Režija: ") + m.director);
    if (!m.cast.isEmpty())
        m_cast->setText(tx("👥  Glumci: ") + m.cast.join(", "));
    m_imdbBtn->setVisible(!m.imdbId.isEmpty());
    m_tmdbBtn->setVisible(true);

    if (!m.posterUrl.isEmpty())
        m_tmdb.fetchImage(m.posterUrl);
    if (!m.backdropUrl.isEmpty())
        m_tmdb.fetchImage(m.backdropUrl);
}

void TmdbDialog::onImage(const QString &url, const QByteArray &data)
{
    QPixmap pix;
    if (!pix.loadFromData(data))
        return;
    if (url == m_meta.posterUrl) {
        m_poster->setPixmap(pix.scaled(180, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_poster->setStyleSheet(QString("border-radius: 8px; border: 1px solid %1;").arg(m_border));
    } else {
        m_backdrop = pix;
        updateBackdrop();
    }
}

void TmdbDialog::updateBackdrop()
{
    const int w = m_backdropFrame->width(), h = m_backdropFrame->height();
    m_backdropLabel->setGeometry(0, 0, w, h);
    if (m_backdrop.isNull() || w <= 0 || h <= 0)
        return;
    QPixmap scaled = m_backdrop.scaled(w, h, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    scaled = scaled.copy((scaled.width() - w) / 2, (scaled.height() - h) / 2, w, h);   // crop na centar

    QPainter p(&scaled);
    QColor bg(m_bgColor);
    QLinearGradient topGrad(0, 0, 0, h * 0.3);   // blago odozgo
    bg.setAlpha(160);
    topGrad.setColorAt(0, bg);
    bg.setAlpha(0);
    topGrad.setColorAt(1, bg);
    p.fillRect(0, 0, w, int(h * 0.3), topGrad);
    QLinearGradient bottomGrad(0, h * 0.4, 0, h);   // jače odozdo, stapa se sa pozadinom
    bottomGrad.setColorAt(0, bg);
    bg.setAlpha(240);
    bottomGrad.setColorAt(0.7, bg);
    bg.setAlpha(255);
    bottomGrad.setColorAt(1, bg);
    p.fillRect(0, int(h * 0.4), w, h - int(h * 0.4), bottomGrad);
    bg.setAlpha(80);
    p.fillRect(0, 0, w, h, bg);   // opšte zatamnjenje
    p.end();
    m_backdropLabel->setPixmap(scaled);
}

void TmdbDialog::resizeEvent(QResizeEvent *e)
{
    QDialog::resizeEvent(e);
    updateBackdrop();
}
