#include <QMessageBox>
#include "settingsdialog.h"
#include "i18n.h"
#include "frameless.h"
#include "config.h"
#include "themes.h"
#include "welcomewidget.h"   // ClickableFrame

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

// ═══════════════════════════════════════════
//  GRADIVNI BLOKOVI STRANICA
// ═══════════════════════════════════════════

// Grupa redova sa naslovom: levo label + opis, desno kontrola
class SettingsGroup : public QFrame {
public:
    explicit SettingsGroup(const QString &title)
    {
        setObjectName("settingsGroup");
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(16, 12, 16, 12);
        m_layout->setSpacing(4);
        auto *t = new QLabel(title);
        t->setObjectName("settingsGroupTitle");
        m_layout->addWidget(t);
        m_layout->addSpacing(4);
    }

    void row(const QString &label, QWidget *widget, const QString &description = {})
    {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 6, 0, 6);
        row->setSpacing(12);
        auto *left = new QVBoxLayout;
        left->setSpacing(2);
        auto *l = new QLabel(label);
        l->setObjectName("settingsLabel");
        left->addWidget(l);
        if (!description.isEmpty()) {
            auto *d = new QLabel(description);
            d->setObjectName("settingsSubLabel");
            d->setWordWrap(true);
            left->addWidget(d);
        }
        row->addLayout(left, 1);
        row->addWidget(widget, 0, Qt::AlignRight);
        m_layout->addLayout(row);
    }

    void add(QWidget *w) { m_layout->addWidget(w); }

private:
    QVBoxLayout *m_layout;
};

// Stranica sa scroll-om; vraća layout u koji se dodaju grupe
static QScrollArea *makePage(QVBoxLayout *&layout, const QString &title, const QString &desc)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *inner = new QWidget;
    layout = new QVBoxLayout(inner);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(16);
    auto *t = new QLabel(title);
    t->setObjectName("settingsSectionTitle");
    layout->addWidget(t);
    auto *d = new QLabel(desc);
    d->setObjectName("settingsSectionDesc");
    d->setWordWrap(true);
    layout->addWidget(d);
    layout->addSpacing(4);
    scroll->setWidget(inner);
    inner->setAutoFillBackground(false);   // pozadina teme, ne sistemske palete
    scroll->viewport()->setAutoFillBackground(false);
    return scroll;
}

// ═══════════════════════════════════════════
//  HELPERI — widget vezan za config ključ
// ═══════════════════════════════════════════

QCheckBox *SettingsDialog::check(const QString &key, bool def, const QString &text)
{
    auto *w = new QCheckBox(text);
    m_loaders << [=](const Config &c) { w->setChecked(c.get(key, def).toBool()); };
    m_savers << [=](Config &c) { c.set(key, w->isChecked()); };
    return w;
}

QSpinBox *SettingsDialog::spin(const QString &key, int def, int min, int max, int step, const QString &suffix,
                               const QString &special)
{
    auto *w = new QSpinBox;
    w->setObjectName("settingsSpin");
    w->setRange(min, max);
    w->setSingleStep(step);
    w->setSuffix(suffix);
    w->setSpecialValueText(special);
    m_loaders << [=](const Config &c) { w->setValue(c.get(key, def).toInt()); };
    m_savers << [=](Config &c) { c.set(key, w->value()); };
    return w;
}

QDoubleSpinBox *SettingsDialog::dspin(const QString &key, double def, double min, double max, double step,
                                      int decimals, const QString &suffix)
{
    auto *w = new QDoubleSpinBox;
    w->setObjectName("settingsSpin");
    w->setRange(min, max);
    w->setSingleStep(step);
    w->setDecimals(decimals);
    w->setSuffix(suffix);
    m_loaders << [=](const Config &c) { w->setValue(c.get(key, def).toDouble()); };
    m_savers << [=](Config &c) { c.set(key, w->value()); };
    return w;
}

QSlider *SettingsDialog::slider(const QString &key, int def, int min, int max, int width)
{
    auto *w = new QSlider(Qt::Horizontal);
    w->setObjectName("volumeSlider");
    w->setRange(min, max);
    w->setFixedWidth(width);
    m_loaders << [=](const Config &c) { w->setValue(c.get(key, def).toInt()); };
    m_savers << [=](Config &c) { c.set(key, w->value()); };
    return w;
}

QComboBox *SettingsDialog::combo(const QString &key, const QStringList &labels, const QStringList &values,
                                 const QString &def)
{
    auto *w = new QComboBox;
    w->setObjectName("settingsCombo");
    w->addItems(labels);
    m_loaders << [=](const Config &c) {
        const int i = values.indexOf(c.get(key, def).toString());
        w->setCurrentIndex(i >= 0 ? i : values.indexOf(def));
    };
    m_savers << [=](Config &c) { c.set(key, values.value(w->currentIndex(), def)); };
    return w;
}

QComboBox *SettingsDialog::indexCombo(const QString &key, const QStringList &labels, int def)
{
    auto *w = new QComboBox;
    w->setObjectName("settingsCombo");
    w->addItems(labels);
    m_loaders << [=](const Config &c) { w->setCurrentIndex(std::clamp(c.get(key, def).toInt(), 0, int(labels.size()) - 1)); };
    m_savers << [=](Config &c) { c.set(key, w->currentIndex()); };
    return w;
}

QLineEdit *SettingsDialog::edit(const QString &key, const QString &placeholder, bool secret)
{
    auto *w = new QLineEdit;
    w->setObjectName("settingsCombo");   // isti izgled kao combo/spin polja
    w->setPlaceholderText(placeholder);
    w->setMinimumWidth(220);
    if (secret)
        w->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_loaders << [=](const Config &c) {
        if (!c.path().isEmpty())   // "Reset to Defaults" (config bez putanje) ne briše ključeve i lozinke
            w->setText(c.get(key, "").toString());
    };
    m_savers << [=](Config &c) { c.set(key, key.endsWith("_password") ? w->text() : w->text().trimmed()); };
    return w;
}

QComboBox *SettingsDialog::textCombo(const QString &key, const QStringList &items, const QString &def, bool editable)
{
    auto *w = new QComboBox;
    w->setObjectName("settingsCombo");
    w->setEditable(editable);
    w->addItems(items);
    w->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);   // putanje i regex ne šire stranicu
    w->setMinimumContentsLength(20);
    m_loaders << [=](const Config &c) {
        const QString v = c.get(key, def).toString();
        const int i = w->findText(v, editable ? Qt::MatchExactly : Qt::MatchContains);
        if (i >= 0)
            w->setCurrentIndex(i);
        else if (editable)
            w->setEditText(v);
        else
            w->setCurrentIndex(0);
    };
    m_savers << [=](Config &c) { c.set(key, w->currentText()); };
    return w;
}

// ═══════════════════════════════════════════
//  DIJALOG
// ═══════════════════════════════════════════

SettingsDialog::SettingsDialog(Config &config, QWidget *parent, Page startPage) : QDialog(parent), m_config(config)
{
    setWindowTitle(tx("Podešavanja"));
    setObjectName("settingsDialog");
    setFixedSize(820, 580);
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);

    auto *main = new QHBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);

    // ── Sidebar ──
    auto *sidebar = new QFrame;
    sidebar->setObjectName("settingsSidebar");
    sidebar->setFixedWidth(180);
    auto *side = new QVBoxLayout(sidebar);
    side->setContentsMargins(10, 16, 10, 16);
    side->setSpacing(2);
    auto *title = new QLabel(tx("⚙  Podešavanja"));
    title->setObjectName("settingsSectionTitle");
    title->setStyleSheet("font-size: 16px; padding: 4px 6px 12px 6px;");
    side->addWidget(title);
    Frameless::install(this, this, false);

    auto *stack = new QStackedWidget;
    auto *nav = new QButtonGroup(this);
    const QList<QPair<QString, QWidget *>> pages = {
        {tx("🎨  Izgled"), appearancePage()},
        {tx("▶  Reprodukcija"), playbackPage()},
        {tx("🔊  Audio"), audioPage()},
        {"🖥  Video / Engine", videoPage()},
        {tx("💬  Titlovi"), subtitlesPage()},
        {tx("🔽  Streaming"), streamingPage()},
        {tx("🧩  Dodaci"), addonsPage()},
        {tx("🪟  Interfejs"), interfacePage()},
        {tx("⌨  Prečice"), shortcutsPage()},
        {tx("⚙  Napredno"), advancedPage()},
    };
    for (int i = 0; i < pages.size(); ++i) {
        auto *btn = new QPushButton("  " + pages[i].first);
        btn->setObjectName("settingsNavBtn");
        btn->setCheckable(true);
        btn->setFixedHeight(38);
        btn->setCursor(Qt::PointingHandCursor);
        nav->addButton(btn, i);
        side->addWidget(btn);
        stack->addWidget(pages[i].second);
    }
    nav->button(startPage)->setChecked(true);
    stack->setCurrentIndex(startPage);
    connect(nav, &QButtonGroup::idClicked, stack, &QStackedWidget::setCurrentIndex);
    side->addStretch();
    auto *ver = new QLabel(QString("WavePlayer v%1").arg(APP_VERSION));
    ver->setObjectName("settingsSubLabel");
    ver->setAlignment(Qt::AlignCenter);
    side->addWidget(ver);
    main->addWidget(sidebar);

    // ── Sadržaj + donja traka ──
    auto *content = new QFrame;
    content->setObjectName("settingsContent");
    auto *cl = new QVBoxLayout(content);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(0);
    cl->addWidget(stack, 1);

    auto *bottom = new QHBoxLayout;
    bottom->setContentsMargins(20, 10, 20, 10);
    bottom->setSpacing(10);
    auto *reset = new QPushButton(tx("Vrati podrazumevano"));
    auto *cancel = new QPushButton(tx("Odustani"));
    auto *apply = new QPushButton(tx("Primeni"));
    reset->setObjectName("settingsSecondaryBtn");
    cancel->setObjectName("settingsSecondaryBtn");
    apply->setObjectName("settingsPrimaryBtn");
    bottom->addWidget(reset);
    bottom->addStretch();
    bottom->addWidget(cancel);
    bottom->addWidget(apply);
    cl->addLayout(bottom);
    main->addWidget(content, 1);

    connect(reset, &QPushButton::clicked, this, [this] { loadValues(Config::defaultsOnly()); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this, [this] {
        for (const auto &save : m_savers)
            save(m_config);
        if (!m_config.save()) QMessageBox::warning(this, tx("Podešavanja"), tx("Nisu sve promene sačuvane. Proveri sistemski privezak i dozvole profila."));
        accept();
    });

    m_savers << [this](Config &c) { c.set("ui.theme", m_theme); };
    m_loaders << [this](const Config &c) {
        selectTheme(c.get("ui.theme", "midnight_red").toString());
        emit themeChanged(m_theme);
    };
    loadValues(m_config);
}

void SettingsDialog::loadValues(const Config &c)
{
    for (const auto &load : m_loaders)
        load(c);
}

void SettingsDialog::selectTheme(const QString &key)
{
    m_theme = key;
    for (auto it = m_themeCards.begin(); it != m_themeCards.end(); ++it) {
        it.value()->setProperty("selected", it.key() == key ? "true" : "false");
        it.value()->style()->unpolish(it.value());
        it.value()->style()->polish(it.value());
    }
}

// ═══════════════════════════════════════════
//  STRANICE
// ═══════════════════════════════════════════

QWidget *SettingsDialog::appearancePage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Izgled"), tx("Odaberite temu za player i OSD overlay"));

    auto *themes = new SettingsGroup(tx("Player tema"));
    auto *grid = new QGridLayout;
    grid->setSpacing(7);
    grid->setContentsMargins(0, 0, 0, 0);
    int i = 0;
    for (const ThemeInfo &info : themeList()) {
        const Theme t = getTheme(info.key);
        auto *card = new ClickableFrame;
        card->setObjectName("themeCard");
        card->setFixedSize(124, 100);
        card->setCursor(Qt::PointingHandCursor);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(4, 8, 4, 6);
        cl->setSpacing(4);
        auto *preview = new QFrame;
        preview->setFixedHeight(40);
        preview->setStyleSheet(QString("QFrame { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, "
                                       "stop:0 %1, stop:0.45 %1, stop:0.5 %2, stop:0.55 %2, stop:1 %3); "
                                       "border-radius: 6px; border: 1px solid rgba(255, 255, 255, 0.06); }")
                                   .arg(t.value("bg_primary"), t.value("accent"), t.value("bg_tertiary")));
        auto *name = new QLabel(info.icon + "  " + info.name);
        name->setObjectName("themeCardName");
        for (QWidget *w : QList<QWidget *>{preview, name}) {
            w->setAttribute(Qt::WA_TransparentForMouseEvents);
            cl->addWidget(w);
        }
        connect(card, &ClickableFrame::clicked, this, [this, key = info.key] {
            selectTheme(key);
            emit themeChanged(key);
        });
        m_themeCards.insert(info.key, card);
        grid->addWidget(card, i / 4, i % 4);
        ++i;
    }
    auto *container = new QWidget;
    container->setLayout(grid);
    container->setStyleSheet("background: transparent;");
    themes->add(container);
    layout->addWidget(themes);

    auto *osd = new SettingsGroup(tx("OSD podešavanja"));
    osd->row(tx("Trajanje prikaza"), spin("ui.osd_display_ms", 1500, 500, 10000, 100, " ms"),
             tx("Koliko dugo OSD poruka ostaje na ekranu"));
    osd->row(tx("Prikaži OSD"), check("ui.show_osd", true), tx("Prikaži indikatore za volume, seek, play/pause"));
    layout->addWidget(osd);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::playbackPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Reprodukcija"), tx("Podešavanja reprodukcije medija"));

    auto *g1 = new SettingsGroup(tx("Opšte"));
    g1->row(tx("Nastavi reprodukciju"), check("playback.resume_playback", true),
            tx("Nastavi od poslednje pozicije pri otvaranju fajla"));
    g1->row(tx("Podrazumevana brzina"), dspin("playback.speed", 1.0, 0.25, 4.0, 0.25, 2, "x"),
            tx("Brzina reprodukcije pri pokretanju"));
    g1->row(tx("Auto-play"), check("playback.auto_play", true), tx("Automatski pusti fajl kad se učita"));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup(tx("Seeking"));
    g2->row(tx("Korak preskakanja"), spin("playback.seek_step", 10, 1, 60, 1, " sec"),
            tx("Koliko sekundi preskoči strelicama levo/desno"));
    g2->row(tx("Precizan seek"), check("playback.precise_seek", false), tx("Precizniji ali sporiji seek do tačnog frejma"));
    layout->addWidget(g2);

    auto *g3 = new SettingsGroup(tx("Playlist"));
    g3->row(tx("Ponavljanje"), indexCombo("playback.loop_mode", {tx("Bez ponavljanja"), tx("Ponovi playlist"), tx("Ponovi fajl")}, 0));
    g3->row(tx("Nasumičan redosled"), check("playback.shuffle", false));
    layout->addWidget(g3);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::audioPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Audio"), tx("Podešavanja zvuka"));

    auto *g1 = new SettingsGroup(tx("Jačina zvuka"));
    g1->row(tx("Podrazumevana jačina"), slider("audio.volume", 100, 0, 100, 180), tx("Početna jačina zvuka pri pokretanju"));
    g1->row(tx("Korak jačine"), spin("audio.volume_step", 5, 1, 25, 1, "%"), tx("Koliko % menja strelica gore/dole"));
    g1->row(tx("Pojačanje zvuka"), check("audio.volume_boost", false, tx("Omogući (do 150%)")), tx("Dozvoli pojačanje iznad 100%"));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup(tx("Audio izlaz"));
    g2->row(tx("Audio uređaj"), combo("audio.device", {tx("Sistemski default"), "PulseAudio", "ALSA", "JACK"},
                                   {"default", "pulse", "alsa", "jack"}, "default"));
    g2->row(tx("Normalizacija"), check("audio.normalize", false), tx("Ujednači jačinu zvuka između fajlova"));
    layout->addWidget(g2);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::videoPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Video / Engine", tx("Podešavanja video renderovanja"));

    auto *g1 = new SettingsGroup(tx("Renderovanje"));
    g1->row(tx("Hardversko dekodiranje"),
            combo("engine.hardware_decoding", {"Auto", "vaapi", "vdpau", "nvdec", tx("Isključeno")},
                  {"auto", "vaapi", "vdpau", "nvdec", "no"}, "auto"),
            tx("Koristite GPU za dekodiranje videa"));
    const QStringList vo = {"gpu", "gpu-next", "x11"};   // wayland bi otvorio poseban prozor
    auto *output = combo("engine.vo", vo, vo, "gpu");
    output->setEnabled(!Frameless::wayland());
    g1->row(tx("Video output"), output, Frameless::wayland() ? tx("Wayland koristi ugrađeni libmpv OpenGL prikaz") : tx("MPV video output backend (važi posle restarta)"));
    g1->row(tx("Deinterlacing"), check("engine.deinterlace", false), tx("Automatski deinterlace za stari sadržaj"));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup(tx("Kvalitet"));
    const QStringList scale = {"bilinear", "spline36", "ewa_lanczos", "ewa_lanczossharp"};
    g2->row(tx("Scaling algoritam"), combo("engine.scale", scale, scale, "spline36"), tx("Metod za skaliranje videa"));
    g2->row(tx("Dithering"), check("engine.dither", true));
    g2->row(tx("ICC profil"), check("engine.icc_profile", false), tx("Koristi ICC kolor profil monitora"));
    layout->addWidget(g2);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::subtitlesPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Titlovi"),
                          tx("Kompletna podešavanja titlova — učitavanje, izgled, pozicija i sinhronizacija"));

    auto *style = new SettingsGroup(tx("Izgled titlova"));
    auto *tvStyle = check("subtitles.tv_style", false);
    style->row(tx("TV stil"), tvStyle, tx("Bela slova i poluprovidna crna traka za svaki red. Isključi za povratak na svoj stil."));
    layout->addWidget(style);

    auto *load = new SettingsGroup(tx("Učitavanje titlova"));
    load->row(tx("Automatsko učitavanje"),
              combo("subtitles.auto_load", {tx("Tačan naziv fajla"), tx("Sadrži naziv videa"), tx("Svi iz istog foldera"), tx("Isključeno")},
                    {"exact", "contains", "all", "no"}, "exact"),
              tx("Kako tražiti titlove pored video fajla"));
    load->row(tx("Preferiran jezik"),
              textCombo("subtitles.preferred_lang", {"sr", "srp", "serbian", "hr", "bs", "en", "eng", "english", "de",
                                                     "fr", "es", "it", "pt", "ru", "ja", "ko", "zh"}, "sr"),
              tx("ISO 639 kod ili naziv jezika (mpv --slang)"));
    load->row(tx("Rezervni jezik"),
              textCombo("subtitles.fallback_lang", {"en", "eng", "english", "sr", "srp", "hr"}, "en"),
              tx("Koristi ako preferiran jezik nije dostupan"));
    load->row(tx("Auto-selekcija"), check("subtitles.auto_select", true), tx("Automatski odaberi prvi titl koji odgovara jeziku"));
    load->row(tx("Enkodiranje"),
              textCombo("subtitles.encoding",
                        {"Auto-detect", "UTF-8", "UTF-8-BOM", "Windows-1250 (Central European)", "Windows-1251 (Cyrillic)",
                         "Windows-1252 (Western)", "ISO-8859-1 (Latin-1)", "ISO-8859-2 (Latin-2 / Central)",
                         "ISO-8859-5 (Cyrillic)", "ISO-8859-9 (Turkish)", "ISO-8859-15 (Latin-9)",
                         "ISO-8859-16 (Romanian)", "EUC-JP", "Shift_JIS", "EUC-KR", "Big5", "GB2312", "GBK",
                         "GB18030", "KOI8-R", "KOI8-U"},
                        "Auto-detect", false),
              tx("Kodna strana za SRT/ASS tekstualne titlove"));
    load->row(tx("Popravi tajming"), check("subtitles.fix_timing", false),
              tx("Pokušaj ispraviti neusklađen tajming titla (--sub-fix-timing)"));
    layout->addWidget(load);

    auto *font = new SettingsGroup(tx("Font i tekst"));
    font->row(tx("Font"),
              textCombo("subtitles.font_family",
                        {"Sans-Serif", "Arial", "Helvetica", "Noto Sans", "Roboto", "Open Sans", "Liberation Sans",
                         "DejaVu Sans", "Segoe UI", "SF Pro Display", "Verdana", "Tahoma", "Trebuchet MS", "Ubuntu",
                         "Cantarell"},
                        "Arial"),
              tx("Može biti bilo koji instalirani sistemski font"));
    font->row(tx("Veličina fonta"), spin("subtitles.font_size", 46, 12, 120, 1, " px"));
    font->row(tx("Podebljano (Bold)"), check("subtitles.bold", true));
    font->row(tx("Kurziv (Italic)"), check("subtitles.italic", false));
    layout->addWidget(font);

    auto *colors = new SettingsGroup(tx("Boje"));
    colors->row(tx("Boja teksta"),
                combo("subtitles.color",
                      {tx("Bela (#FFFFFF)"), tx("Žuta (#FFFF00)"), tx("Svetložuta (#FFFACD)"), tx("Zelena (#00FF00)"),
                       tx("Svetloplava (#00FFFF)"), tx("Svetlonarandžasta (#FFD700)"), tx("Svetloružičasta (#FFB6C1)"), tx("Prilagođena...")},
                      {"#FFFFFF", "#FFFF00", "#FFFACD", "#00FF00", "#00FFFF", "#FFD700", "#FFB6C1", "custom"}, "#FFFFFF"),
                tx("Primarna boja titla"));
    colors->row(tx("Boja ivice"),
                combo("subtitles.border_color",
                      {tx("Crna (#000000)"), tx("Tamnosiva (#333333)"), tx("Siva (#808080)"), tx("Providna"), tx("Prilagođena...")},
                      {"#000000", "#333333", "#808080", "transparent", "custom"}, "#000000"),
                tx("Boja obruba oko teksta"));
    colors->row(tx("Debljina ivice"), dspin("subtitles.border_size", 3.0, 0.0, 10.0, 0.5, 1, " px"),
                tx("Debljina obruba oko slova (0 = bez)"));
    colors->row(tx("Boja senke"),
                combo("subtitles.shadow_color",
                      {tx("Crna (#000000)"), tx("Tamnosiva (#222222)"), tx("Providna (bez senke)"), tx("Prilagođena...")},
                      {"#000000", "#222222", "transparent", "custom"}, "#000000"));
    colors->row(tx("Pomeraj senke"), dspin("subtitles.shadow_offset", 1.0, 0.0, 10.0, 0.5, 1, " px"),
                tx("Rastojanje senke od teksta"));
    colors->row(tx("Pozadina iza teksta"), check("subtitles.bg_enabled", false), tx("Poluprovidni pravougaonik iza titla"));
    colors->row(tx("Boja pozadine"),
                combo("subtitles.bg_opacity",
                      {tx("Crna (80% providna)"), tx("Crna (50% providna)"), tx("Crna (potpuna)"), tx("Tamnosiva"), tx("Prilagođena...")},
                      {"80", "50", "100", "darkgray", "custom"}, "80"));
    colors->row(tx("Padding pozadine"), spin("subtitles.bg_padding", 8, 0, 50, 1, " px"), tx("Prostor oko teksta unutar pozadine"));
    layout->addWidget(colors);

    auto *pos = new SettingsGroup(tx("Pozicija i raspored"));
    pos->row(tx("Vertikalna pozicija"), slider("subtitles.position", 98, 0, 100, 200), tx("0 = vrh ekrana, 100 = dno ekrana"));
    pos->row(tx("Donja margina"), spin("subtitles.margin_v", 20, 0, 200, 1, " px"), tx("Razmak od dna videa do titla"));
    pos->row(tx("Bočna margina"), spin("subtitles.margin_h", 25, 0, 300, 1, " px"), tx("Horizontalno ograničenje teksta"));
    pos->row(tx("Poravnanje"),
             combo("subtitles.alignment", {tx("Centar (dole)"), tx("Centar (gore)"), tx("Centar (sredina)"), tx("Levo (dole)"), tx("Desno (dole)")},
                   {"bottom_center", "top_center", "center", "bottom_left", "bottom_right"}, "bottom_center"),
             tx("Pozicija titla na ekranu"));
    pos->row(tx("Skaliraj sa prozorom"), check("subtitles.scale_with_window", true), tx("Veličina titla prati veličinu prozora"));
    pos->row(tx("Poravnanje teksta"),
             combo("subtitles.justify", {"Auto", tx("Levo"), tx("Centar"), tx("Desno")}, {"auto", "left", "center", "right"}, "center"),
             tx("Horizontalno poravnanje višelinijskih titlova"));
    layout->addWidget(pos);
    for (auto *group : {font, colors, pos}) {
        group->setDisabled(tvStyle->isChecked());
        connect(tvStyle, &QCheckBox::toggled, group, &QWidget::setDisabled);
    }

    auto *sync = new SettingsGroup(tx("Sinhronizacija"));
    sync->row(tx("Kašnjenje titla"), dspin("subtitles.delay", 0.0, -30.0, 30.0, 0.1, 1, " sec"),
              tx("Pomeri titl napred (+) ili nazad (-) u vremenu"));
    sync->row(tx("Brzina titla"), dspin("subtitles.speed", 1.0, 0.1, 10.0, 0.01, 2, "x"),
              tx("Ubrzaj/uspori tajming (za film vs. TV verzije)"));
    sync->row(tx("FPS titla"),
              textCombo("subtitles.fps_override", {"Auto", "23.976", "24.000", "25.000", "29.970", "30.000"}, "Auto"),
              tx("Zameni frame rate za tajming MicroDVD titlova"));
    layout->addWidget(sync);

    auto *ass = new SettingsGroup(tx("ASS / SSA stilovi"));
    ass->row(tx("ASS override"),
             combo("subtitles.ass_override",
                   {tx("Poštuj originalni stil"), tx("Zameni samo font"), tx("Zameni sve stilove"), tx("Forsiraj moja podešavanja")},
                   {"no", "font", "style", "force"}, "no"),
             tx("Koliko tvojih podešavanja primeni na ASS titlove"));
    ass->row(tx("Font hinting"),
             combo("subtitles.ass_hinting", {tx("Bez (none)"), tx("Lagan (light)"), tx("Normalan (normal)"), tx("Nativni (native)")},
                   {"none", "light", "normal", "native"}, "none"),
             tx("Način renderovanja ivica slova"));
    ass->row(tx("Text shaping"),
             combo("subtitles.ass_shaping", {tx("Jednostavan (simple)"), tx("Složen (complex / HarfBuzz)")},
                   {"simple", "complex"}, "complex"),
             tx("Complex je bolji za ne-latinska pisma"));
    ass->row(tx("VSFilter kompatibilnost"), check("subtitles.vsfilter_compat", true),
             tx("Skaliraj ASS stilove kao VSFilter (za stare titlove)"));
    ass->row(tx("Forsiraj margine"), check("subtitles.ass_force_margins", false), tx("Primeni tvoje margine i na ASS titlove"));
    ass->row(tx("Razvuci za prikaz"), check("subtitles.stretch_ass", false),
             tx("Razvuci ASS titlove ako se aspect ratio razlikuje"));
    layout->addWidget(ass);

    auto *adv = new SettingsGroup(tx("Napredne opcije"));
    adv->row(tx("Dvojni titlovi"), check("subtitles.secondary_enabled", false),
             tx("Prikaži dva titla istovremeno (npr. original + prevod)"));
    adv->row(tx("Jezik drugog titla"),
             textCombo("subtitles.secondary_lang", {"en", "eng", "english", "sr", "srp", "hr", "de", "fr", "es", "ja"}, "en"),
             tx("Jezik za sekundarni titl (--secondary-sid)"));
    adv->row(tx("Blendovanje u video"),
             combo("subtitles.blend", {tx("Isključeno"), tx("Da (video frame)"), tx("Da (video + OSD)")}, {"no", "video", "video_osd"}, "no"),
             tx("Renderiši titl direktno u video frame"));
    adv->row(tx("Obriši pri seek-u"), check("subtitles.clear_on_seek", true), tx("Ukloni trenutni titl pri preskakanju"));
    adv->row(tx("Crno-beli titlovi"), check("subtitles.gray", false), tx("Konvertuj obojene titlove u sive tonove"));
    adv->row(tx("Filtriraj SDH"), check("subtitles.filter_sdh", false), tx("Ukloni opise zvukova [music], (laughter) itd."));
    adv->row(tx("Regex filter"),
             textCombo("subtitles.filter_regex", {"", R"(\[.*?\])", R"(\(.*?\))", "<[^>]+>", "♪.*?♪"}, ""),
             tx("Custom regex za filtriranje teksta iz titlova"));
    layout->addWidget(adv);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::streamingPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Streaming"), tx("YouTube, torrent i mrežni streamovi"));

    auto *yt = new SettingsGroup("YouTube (yt-dlp)");
    yt->row(tx("Podrazumevani kvalitet"),
            indexCombo("plugins.youtube.default_quality", {tx("Samo zvuk"), "360p", "480p", "720p", "1080p", tx("Najbolji")}, 0),
            tx("Default kvalitet za YouTube — može se promeniti i u YouTube dialogu"));
    yt->row(tx("Max stavki u playlisti"), spin("plugins.youtube.max_playlist_items", 100, 10, 500, 10, ""),
            tx("Koliko stavki maksimalno izvući iz YouTube playliste"));
    layout->addWidget(yt);

    auto *dl = new SettingsGroup(tx("Preuzimanje"));
    dl->row(tx("Download folder"),
            textCombo("torrent.download_dir",
                      {"", QDir::homePath() + "/Downloads/WavePlayer", QDir::homePath() + "/Downloads", "/tmp/waveplayer"}, ""),
            tx("Gde se čuvaju preuzeti fajlovi (prazno = ~/Downloads/WavePlayer)"));
    dl->row(tx("Buffer pre reprodukcije"), spin("torrent.buffer_mb", 70, 50, 5000, 50, " MB"),
            tx("Najviše MB pre puštanja — stvarno se čeka ~3% filma (min 16 MB), uzastopno od početka"));
    dl->row(tx("Pre-alokacija diska"), check("torrent.preallocate", false),
            tx("Zauzmi prostor na disku unapred (sporije ali manje fragmentacije)"));
    dl->row(tx("Obriši pri zatvaranju"), check("torrent.delete_on_close", false), tx("Obriši preuzete fajlove kad se player zatvori"));
    layout->addWidget(dl);

    auto *speed = new SettingsGroup(tx("Ograničenja brzine"));
    speed->row(tx("Max download"), spin("torrent.max_download_kbps", 0, 0, 100000, 100, " KB/s", tx("Neograničeno")), tx("0 = neograničeno"));
    speed->row(tx("Max upload"), spin("torrent.max_upload_kbps", 0, 0, 100000, 100, " KB/s", tx("Neograničeno")), tx("0 = neograničeno"));
    speed->row(tx("Max konekcija"), spin("torrent.connections_limit", 200, 10, 1000, 10, ""),
               tx("Maksimalan broj istovremenih konekcija"));
    layout->addWidget(speed);

    auto *net = new SettingsGroup(tx("Mreža"));
    net->row(tx("Port (od)"), spin("torrent.port_min", 6881, 1024, 65535, 1, ""), tx("Početni port za slušanje"));
    net->row(tx("Port (do)"), spin("torrent.port_max", 6891, 1024, 65535, 1, ""), tx("Ako je početni port zauzet, probaju se sledeći do ovog"));
    net->row("DHT", check("torrent.dht_enabled", true), tx("Distributed Hash Table za pronalaženje peer-ova"));
    net->row(tx("Enkripcija"), indexCombo("torrent.encryption", {tx("Isključeno"), tx("Omogućeno"), tx("Forsirano")}, 1),
             tx("Enkriptovana komunikacija sa peer-ovima"));
    layout->addWidget(net);

    auto *seed = new SettingsGroup(tx("Seeding"));
    seed->row(tx("Seed nakon preuzimanja"), check("torrent.seed_after_download", false),
              tx("Nastavi da deliš fajl drugima kad se preuzme. Uključi samo za sadržaj koji smeš da deliš. "
              "(Tokom preuzimanja BitTorrent uvek razmenjuje delove sa drugima.)"));
    seed->row(tx("Seed ratio"), dspin("torrent.seed_ratio", 1.0, 0.0, 100.0, 0.1, 1, "x"),
              tx("Zaustavi seed kad dostigne ovaj ratio (0 = seed zauvek)"));
    layout->addWidget(seed);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::addonsPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Dodaci"), tx("Pretraga titlova i metapodaci filmova (ključevi se čuvaju u sistemskom privesku)"));
    const QString sub = "plugins.subtitle_search.";

    auto *os = new SettingsGroup("🔑 OpenSubtitles.com (REST API)");
    os->row(tx("Omogući"), check(sub + "providers.opensubtitles", true),
            tx("API ključ se dobija na opensubtitles.com/consumers"));
    os->row(tx("API ključ"), edit(sub + "api_key", tx("API ključ"), true));
    os->row(tx("Korisničko ime"), edit(sub + "os_username", tx("Opciono")));
    os->row(tx("Lozinka"), edit(sub + "os_password", tx("Opciono"), true));
    layout->addWidget(os);

    auto *free = new SettingsGroup(tx("🌍 Ostali provajderi"));
    free->row("OpenSubtitles.org", check(sub + "providers.legacy_os_org", false), tx("Stari API ima ograničen pristup. Preporuka je OpenSubtitles.com."));
    free->row("Podnapisi.net", check(sub + "providers.podnapisi", true), tx("Potpuno besplatan, bez registracije"));
    layout->addWidget(free);

    auto *subdl = new SettingsGroup("📥 Subdl.com");
    subdl->row(tx("Omogući"), check(sub + "providers.subdl", false), tx("Besplatan nivo sa API ključem (subdl.com)"));
    subdl->row(tx("API ključ"), edit(sub + "subdl_api_key", tx("API ključ"), true));
    layout->addWidget(subdl);

    auto *titlovi = new SettingsGroup("🇷🇸 Titlovi.com");
    titlovi->row(tx("Omogući"), check(sub + "providers.titlovi", false), tx("Najveća ex-YU baza — besplatan nalog na titlovi.com"));
    titlovi->row(tx("Korisničko ime"), edit(sub + "titlovi_username", tx("Korisničko ime")));
    titlovi->row(tx("Lozinka"), edit(sub + "titlovi_password", tx("Lozinka"), true));
    layout->addWidget(titlovi);

    auto *tmdb = new SettingsGroup(tx("🎬 TMDb metapodaci"));
    tmdb->row(tx("API ključ (v3)"), edit("plugins.tmdb.api_key", tx("Ključ sa themoviedb.org/settings/api"), true));
    tmdb->row(tx("Jezik metapodataka"),
              combo("plugins.tmdb.language",
                    {tx("Engleski"), tx("Srpski"), tx("Hrvatski"), tx("Nemački"), tx("Francuski"), tx("Španski"), tx("Italijanski"), tx("Portugalski"),
                     tx("Ruski"), tx("Japanski"), tx("Korejski"), tx("Kineski")},
                    {"en-US", "sr-RS", "hr-HR", "de-DE", "fr-FR", "es-ES", "it-IT", "pt-PT", "ru-RU", "ja-JP", "ko-KR", "zh-CN"},
                    "en-US"));
    layout->addWidget(tmdb);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::interfacePage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Interfejs"), tx("Podešavanja korisničkog interfejsa"));

    auto *lang = new SettingsGroup(uiLanguage() == "en" ? "Language" : tx("Jezik") + " / Language");
    lang->row(tx("Jezik"), combo("ui.language", {tx("Automatski (jezik sistema)"), "Srpski", "English", "Deutsch", "Русский", "Italiano", "Español"},
                                 {"auto", "sr", "en", "de", "ru", "it", "es"}, "auto"),
              tx("Važi posle ponovnog pokretanja plejera"));
    layout->addWidget(lang);

    auto *g1 = new SettingsGroup(tx("Prozor"));
    g1->row(tx("Pamti veličinu prozora"), check("ui.remember_size", true), tx("Sačuvaj veličinu pri zatvaranju"));
    auto *position = check("ui.remember_position", true);
    position->setEnabled(!Frameless::wayland());
    g1->row(tx("Pamti poziciju"), position, Frameless::wayland() ? tx("Položaj određuje Wayland. Uvek iznad: WaveWM → Pravila prozora → waveplayer") : "");
    g1->row(tx("Pokreni maksimizovano"), check("ui.start_maximized", false));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup(tx("Auto-hide kontrola"));
    g2->row(tx("Auto-hide kontrole"), check("ui.auto_hide", true), tx("Automatski sakrij kontrole tokom reprodukcije"));
    g2->row(tx("Kašnjenje sakrivanja"), spin("ui.auto_hide_delay_ms", 3000, 500, 10000, 500, " ms"),
            tx("Vreme pre nego što se kontrole sakriju"));
    g2->row(tx("Sakrij kursor"), check("ui.auto_hide_cursor", true), tx("Sakrij kursor miša zajedno sa kontrolama"));
    layout->addWidget(g2);

    auto *g3 = new SettingsGroup(tx("Playlist panel"));
    g3->row(tx("Širina panela"), spin("ui.playlist_width", 320, 200, 600, 10, " px"));
    g3->row(tx("Prikaži trajanje"), check("ui.playlist_show_duration", true), tx("Prikaži trajanje pored naziva stavke"));
    layout->addWidget(g3);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::shortcutsPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Prečice"), tx("Tastaturne prečice"));
    auto *group = new SettingsGroup(tx("Tastaturne prečice"));
    const QList<QPair<QString, QString>> shortcuts = {
        {tx("Play / Pause"), "Space"},          {tx("Stop (početni ekran)"), "Home"},
        {tx("Fullscreen"), "F / F11"},          {tx("Izlaz iz fullscreen-a"), "Escape"},
        {tx("Jačina zvuka +"), "↑ (Up)"},       {tx("Jačina zvuka -"), "↓ (Down)"},
        {tx("Preskoči napred"), "→ (Right)"},   {tx("Preskoči nazad"), "← (Left)"},
        {tx("Mute / Unmute"), "M"},             {tx("Sledeći titl"), "S"},
        {tx("Sledeći audio track"), "A"},       {tx("Od početka"), "R"},
        {tx("OSD info"), "O"},                  {tx("Otvori fajl"), "Ctrl+O"},
        {tx("Mrežni stream"), "Ctrl+U"},        {tx("Torrent stream"), "Ctrl+T"},
        {tx("Pretraga titlova"), "Ctrl+Shift+S"},
        {"YouTube", "Ctrl+Y"},
        {tx("Prikaži/sakrij playlist"), "L"},      {tx("Sledeći u playlisti"), "N"},
        {tx("Prethodni u playlisti"), "P"},     {tx("Podešavanja"), "Ctrl+,"},
        {tx("Zatvori"), "Ctrl+Q"},
    };
    for (const auto &[action, key] : shortcuts) {
        auto *k = new QLabel(key);
        k->setObjectName("settingsValue");
        k->setStyleSheet("padding: 4px 10px; border-radius: 4px; background-color: rgba(255,255,255,0.05);");
        group->row(action, k);
    }
    layout->addWidget(group);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::advancedPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, tx("Napredno"), tx("Napredna podešavanja za iskusne korisnike"));

    auto *g1 = new SettingsGroup(tx("MPV opcije"));
    const QStringList levels = {"no", "fatal", "error", "warn", "info", "v", "debug"};
    g1->row(tx("Log nivo"), combo("engine.log_level", levels, levels, "warn"), tx("Nivo mpv poruka u terminalu"));
    g1->row(tx("Veličina keša"), spin("engine.cache_size_mb", 128, 0, 2048, 64, " MB"), tx("Keš za mrežne streamove (0 = default)"));
    g1->row(tx("Demuxer readahead"), dspin("engine.demuxer_readahead", 5.0, 0.0, 60.0, 1.0, 2, " sec"));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup(tx("Podaci"));
    auto *clearRecent = new QPushButton(tx("Obriši"));
    clearRecent->setObjectName("settingsSecondaryBtn");
    clearRecent->setMinimumWidth(100);
    connect(clearRecent, &QPushButton::clicked, this, [this] {
        m_config.clearRecentFiles();
        m_config.save();
    });
    g2->row(tx("Nedavni fajlovi"), clearRecent, tx("Obriši listu nedavno otvorenih fajlova"));
    auto *resetAll = new QPushButton(tx("Reset"));
    resetAll->setObjectName("settingsSecondaryBtn");
    resetAll->setMinimumWidth(100);
    connect(resetAll, &QPushButton::clicked, this, [this] { loadValues(Config::defaultsOnly()); });
    g2->row(tx("Sva podešavanja"), resetAll, tx("Vrati sva podešavanja na podrazumevane vrednosti"));
    layout->addWidget(g2);

    auto *g3 = new SettingsGroup(tx("Informacije"));
    for (const auto &[label, value] : QList<QPair<QString, QString>>{
             {tx("Config putanja"), m_config.path()}, {"Engine", "MPV (libmpv)"}, {tx("Qt verzija"), qVersion()}}) {
        auto *v = new QLineEdit(value);   // duga putanja se pomera u polju umesto da raširi stranicu
        v->setObjectName("settingsValue");
        v->setReadOnly(true);
        v->setFrame(false);
        v->setAlignment(Qt::AlignRight);
        v->setMinimumWidth(320);
        v->setToolTip(value);
        g3->row(label, v);
    }
    layout->addWidget(g3);
    layout->addStretch();
    return page;
}
