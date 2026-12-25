#include "aboutdialog.h"
#include "i18n.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

static const char *REPO_URL = "https://github.com/Kosava/WavePlayer";

static const char *LEGAL_DISCLAIMER_SR =
    "WavePlayer je plejer — alat za puštanje sadržaja koji korisnik sam otvori "
    "(fajlovi, mrežni linkovi, magnet linkovi i .torrent fajlovi). Program ne sadrži, "
    "ne nudi, ne pretražuje i ne preporučuje nikakav sadržaj.\n\n"
    "Korisnik je odgovoran da ima pravo da pušta, preuzima i deli sadržaj koji otvara, "
    "u skladu sa zakonima zemlje u kojoj se nalazi. Autori programa ne odgovaraju za "
    "način na koji se program koristi.\n\n"
    "Primeri legalnog sadržaja: sopstveni snimci, Creative Commons filmovi (Big Buck "
    "Bunny, Sintel), Internet Archive, Linux distribucije.";

static const char *LEGAL_DISCLAIMER_EN =
    "WavePlayer is a player — a tool for playing content that the user opens "
    "(files, network links, magnet links and .torrent files). The program does not "
    "contain, offer, search for or recommend any content.\n\n"
    "Users are responsible for having the right to play, download and share the "
    "content they open, in accordance with the laws of their country. The authors "
    "are not liable for how the program is used.";

static const char *TORRENT_NOTICE_SR =
    "<b>Pre prvog torrenta</b><br><br>"
    "Kada pustiš magnet link ili .torrent fajl, WavePlayer preuzima sadržaj preko "
    "BitTorrent mreže. <b>Tokom preuzimanja BitTorrent uvek deli već preuzete delove "
    "sa drugim korisnicima</b> — tako mreža radi.<br><br>"
    "Kad se preuzimanje završi, deljenje se <b>zaustavlja</b> (podrazumevano). "
    "Možeš ga uključiti u Podešavanja → Streaming → Seeding, ali samo za sadržaj "
    "koji smeš da deliš.<br><br>"
    "Puštaj samo sadržaj na koji imaš pravo. Odgovornost za sadržaj je na korisniku.";

TorrentNoticeDialog::TorrentNoticeDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tx("🧲 Torrent — obaveštenje"));
    setMinimumWidth(480);
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(12);
    layout->setContentsMargins(18, 18, 18, 18);

    auto *text = new QLabel(tx(TORRENT_NOTICE_SR));
    text->setWordWrap(true);
    text->setTextFormat(Qt::RichText);
    layout->addWidget(text);

    m_dontShow = new QCheckBox(tx("Ne prikazuj ponovo"));
    m_dontShow->setChecked(true);
    layout->addWidget(m_dontShow);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    auto *cancel = new QPushButton(tx("Odustani"));
    auto *ok = new QPushButton(tx("Razumem, nastavi"));
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    layout->addLayout(buttons);
}

bool TorrentNoticeDialog::dontShowAgain() const { return m_dontShow->isChecked(); }

AboutDialog::AboutDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tx("O programu — WavePlayer"));
    setMinimumSize(520, 520);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(18, 18, 18, 18);
    outer->setSpacing(10);

    auto *title = new QLabel(QString("<span style='font-size:22px; font-weight:600;'>WavePlayer</span>"
                                     "&nbsp;&nbsp;<span style='color:#888;'>v%1</span>").arg(APP_VERSION));
    outer->addWidget(title);
    auto *sub = new QLabel(tx("Video plejer za Linux — C++/Qt6 + mpv &nbsp;·&nbsp; MIT licenca<br>"
                                   "<a href='%1'>%1</a>").arg(REPO_URL));
    sub->setOpenExternalLinks(true);
    outer->addWidget(sub);

    auto *body = new QWidget;
    auto *bl = new QVBoxLayout(body);
    bl->setContentsMargins(0, 6, 8, 6);
    bl->setSpacing(10);
    auto section = [bl](const QString &header, const QString &text) {
        bl->addWidget(new QLabel("<b>" + header + "</b>"));
        auto *t = new QLabel(text);
        t->setWordWrap(true);
        t->setTextFormat(Qt::PlainText);
        t->setTextInteractionFlags(Qt::TextSelectableByMouse);
        bl->addWidget(t);
    };
    section(tx("Pravna napomena"), tx(LEGAL_DISCLAIMER_SR));
    if (uiLanguage() != "en")
        section("Legal notice", LEGAL_DISCLAIMER_EN);
    section(tx("Servisi trećih strana"),
            tx("This product uses the TMDB API but is not endorsed or certified by TMDB.\n\n"
            "Titlovi: OpenSubtitles, Podnapisi.net, Titlovi.com, Subdl — sadržaj i "
            "uslovi korišćenja pripadaju tim servisima.\n"
            "Reprodukcija: mpv (libmpv). Torrent: libtorrent."));
    bl->addStretch();

    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    auto *close = new QPushButton(tx("Zatvori"));
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(close);
    outer->addLayout(row);
}
