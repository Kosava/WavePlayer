#include <QMessageBox>
#include "settingsdialog.h"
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
    setWindowTitle("Settings");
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
    auto *title = new QLabel("⚙  Settings");
    title->setObjectName("settingsSectionTitle");
    title->setStyleSheet("font-size: 16px; padding: 4px 6px 12px 6px;");
    side->addWidget(title);
    Frameless::install(this, this, false);

    auto *stack = new QStackedWidget;
    auto *nav = new QButtonGroup(this);
    const QList<QPair<QString, QWidget *>> pages = {
        {"🎨  Izgled", appearancePage()},
        {"▶  Reprodukcija", playbackPage()},
        {"🔊  Audio", audioPage()},
        {"🖥  Video / Engine", videoPage()},
        {"💬  Titlovi", subtitlesPage()},
        {"🔽  Streaming", streamingPage()},
        {"🧩  Dodaci", addonsPage()},
        {"🪟  Interfejs", interfacePage()},
        {"⌨  Prečice", shortcutsPage()},
        {"⚙  Napredno", advancedPage()},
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
    auto *reset = new QPushButton("Reset to Defaults");
    auto *cancel = new QPushButton("Cancel");
    auto *apply = new QPushButton("Apply");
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
        if (!m_config.save()) QMessageBox::warning(this, "Podešavanja", "Nisu sve promene sačuvane. Proveri sistemski privezak i dozvole profila.");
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
    auto *page = makePage(layout, "Izgled", "Odaberite temu za player i OSD overlay");

    auto *themes = new SettingsGroup("Player tema");
    auto *grid = new QGridLayout;
    grid->setSpacing(10);
    int i = 0;
    for (const ThemeInfo &info : themeList()) {
        const Theme t = getTheme(info.key);
        auto *card = new ClickableFrame;
        card->setObjectName("themeCard");
        card->setFixedSize(130, 100);
        card->setCursor(Qt::PointingHandCursor);
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 8, 8, 6);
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

    auto *osd = new SettingsGroup("OSD podešavanja");
    osd->row("Trajanje prikaza", spin("ui.osd_display_ms", 1500, 500, 10000, 100, " ms"),
             "Koliko dugo OSD poruka ostaje na ekranu");
    osd->row("Prikaži OSD", check("ui.show_osd", true), "Prikaži indikatore za volume, seek, play/pause");
    layout->addWidget(osd);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::playbackPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Reprodukcija", "Podešavanja reprodukcije medija");

    auto *g1 = new SettingsGroup("Opšte");
    g1->row("Nastavi reprodukciju", check("playback.resume_playback", true),
            "Nastavi od poslednje pozicije pri otvaranju fajla");
    g1->row("Podrazumevana brzina", dspin("playback.speed", 1.0, 0.25, 4.0, 0.25, 2, "x"),
            "Brzina reprodukcije pri pokretanju");
    g1->row("Auto-play", check("playback.auto_play", true), "Automatski pusti fajl kad se učita");
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup("Seeking");
    g2->row("Korak preskakanja", spin("playback.seek_step", 10, 1, 60, 1, " sec"),
            "Koliko sekundi preskoči strelicama levo/desno");
    g2->row("Precizan seek", check("playback.precise_seek", false), "Precizniji ali sporiji seek do tačnog frejma");
    layout->addWidget(g2);

    auto *g3 = new SettingsGroup("Playlist");
    g3->row("Ponavljanje", indexCombo("playback.loop_mode", {"Bez ponavljanja", "Ponovi playlist", "Ponovi fajl"}, 0));
    g3->row("Nasumičan redosled", check("playback.shuffle", false));
    layout->addWidget(g3);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::audioPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Audio", "Podešavanja zvuka");

    auto *g1 = new SettingsGroup("Jačina zvuka");
    g1->row("Podrazumevana jačina", slider("audio.volume", 100, 0, 100, 180), "Početna jačina zvuka pri pokretanju");
    g1->row("Korak jačine", spin("audio.volume_step", 5, 1, 25, 1, "%"), "Koliko % menja strelica gore/dole");
    g1->row("Pojačanje zvuka", check("audio.volume_boost", false, "Omogući (do 150%)"), "Dozvoli pojačanje iznad 100%");
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup("Audio izlaz");
    g2->row("Audio uređaj", combo("audio.device", {"Sistemski default", "PulseAudio", "ALSA", "JACK"},
                                   {"default", "pulse", "alsa", "jack"}, "default"));
    g2->row("Normalizacija", check("audio.normalize", false), "Ujednači jačinu zvuka između fajlova");
    layout->addWidget(g2);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::videoPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Video / Engine", "Podešavanja video renderovanja");

    auto *g1 = new SettingsGroup("Renderovanje");
    g1->row("Hardversko dekodiranje",
            combo("engine.hardware_decoding", {"Auto", "vaapi", "vdpau", "nvdec", "Isključeno"},
                  {"auto", "vaapi", "vdpau", "nvdec", "no"}, "auto"),
            "Koristite GPU za dekodiranje videa");
    const QStringList vo = {"gpu", "gpu-next", "x11"};   // wayland bi otvorio poseban prozor
    auto *output = combo("engine.vo", vo, vo, "gpu");
    output->setEnabled(!Frameless::wayland());
    g1->row("Video output", output, Frameless::wayland() ? "Wayland koristi ugrađeni libmpv OpenGL prikaz" : "MPV video output backend (važi posle restarta)");
    g1->row("Deinterlacing", check("engine.deinterlace", false), "Automatski deinterlace za stari sadržaj");
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup("Kvalitet");
    const QStringList scale = {"bilinear", "spline36", "ewa_lanczos", "ewa_lanczossharp"};
    g2->row("Scaling algoritam", combo("engine.scale", scale, scale, "spline36"), "Metod za skaliranje videa");
    g2->row("Dithering", check("engine.dither", true));
    g2->row("ICC profil", check("engine.icc_profile", false), "Koristi ICC kolor profil monitora");
    layout->addWidget(g2);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::subtitlesPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Titlovi",
                          "Kompletna podešavanja titlova — učitavanje, izgled, pozicija i sinhronizacija");

    auto *style = new SettingsGroup("Izgled titlova");
    auto *tvStyle = check("subtitles.tv_style", false);
    style->row("TV stil", tvStyle, "Bela slova i poluprovidna crna traka za svaki red. Isključi za povratak na svoj stil.");
    layout->addWidget(style);

    auto *load = new SettingsGroup("Učitavanje titlova");
    load->row("Automatsko učitavanje",
              combo("subtitles.auto_load", {"Tačan naziv fajla", "Sadrži naziv videa", "Svi iz istog foldera", "Isključeno"},
                    {"exact", "contains", "all", "no"}, "exact"),
              "Kako tražiti titlove pored video fajla");
    load->row("Preferiran jezik",
              textCombo("subtitles.preferred_lang", {"sr", "srp", "serbian", "hr", "bs", "en", "eng", "english", "de",
                                                     "fr", "es", "it", "pt", "ru", "ja", "ko", "zh"}, "sr"),
              "ISO 639 kod ili naziv jezika (mpv --slang)");
    load->row("Rezervni jezik",
              textCombo("subtitles.fallback_lang", {"en", "eng", "english", "sr", "srp", "hr"}, "en"),
              "Koristi ako preferiran jezik nije dostupan");
    load->row("Auto-selekcija", check("subtitles.auto_select", true), "Automatski odaberi prvi titl koji odgovara jeziku");
    load->row("Enkodiranje",
              textCombo("subtitles.encoding",
                        {"Auto-detect", "UTF-8", "UTF-8-BOM", "Windows-1250 (Central European)", "Windows-1251 (Cyrillic)",
                         "Windows-1252 (Western)", "ISO-8859-1 (Latin-1)", "ISO-8859-2 (Latin-2 / Central)",
                         "ISO-8859-5 (Cyrillic)", "ISO-8859-9 (Turkish)", "ISO-8859-15 (Latin-9)",
                         "ISO-8859-16 (Romanian)", "EUC-JP", "Shift_JIS", "EUC-KR", "Big5", "GB2312", "GBK",
                         "GB18030", "KOI8-R", "KOI8-U"},
                        "Auto-detect", false),
              "Kodna strana za SRT/ASS tekstualne titlove");
    load->row("Popravi tajming", check("subtitles.fix_timing", false),
              "Pokušaj ispraviti neusklađen tajming titla (--sub-fix-timing)");
    layout->addWidget(load);

    auto *font = new SettingsGroup("Font i tekst");
    font->row("Font",
              textCombo("subtitles.font_family",
                        {"Sans-Serif", "Arial", "Helvetica", "Noto Sans", "Roboto", "Open Sans", "Liberation Sans",
                         "DejaVu Sans", "Segoe UI", "SF Pro Display", "Verdana", "Tahoma", "Trebuchet MS", "Ubuntu",
                         "Cantarell"},
                        "Arial"),
              "Može biti bilo koji instalirani sistemski font");
    font->row("Veličina fonta", spin("subtitles.font_size", 46, 12, 120, 1, " px"));
    font->row("Podebljano (Bold)", check("subtitles.bold", true));
    font->row("Kurziv (Italic)", check("subtitles.italic", false));
    layout->addWidget(font);

    auto *colors = new SettingsGroup("Boje");
    colors->row("Boja teksta",
                combo("subtitles.color",
                      {"Bela (#FFFFFF)", "Žuta (#FFFF00)", "Svetložuta (#FFFACD)", "Zelena (#00FF00)",
                       "Svetloplava (#00FFFF)", "Svetlonarandžasta (#FFD700)", "Svetloružičasta (#FFB6C1)", "Prilagođena..."},
                      {"#FFFFFF", "#FFFF00", "#FFFACD", "#00FF00", "#00FFFF", "#FFD700", "#FFB6C1", "custom"}, "#FFFFFF"),
                "Primarna boja titla");
    colors->row("Boja ivice",
                combo("subtitles.border_color",
                      {"Crna (#000000)", "Tamnosiva (#333333)", "Siva (#808080)", "Providna", "Prilagođena..."},
                      {"#000000", "#333333", "#808080", "transparent", "custom"}, "#000000"),
                "Boja obruba oko teksta");
    colors->row("Debljina ivice", dspin("subtitles.border_size", 3.0, 0.0, 10.0, 0.5, 1, " px"),
                "Debljina obruba oko slova (0 = bez)");
    colors->row("Boja senke",
                combo("subtitles.shadow_color",
                      {"Crna (#000000)", "Tamnosiva (#222222)", "Providna (bez senke)", "Prilagođena..."},
                      {"#000000", "#222222", "transparent", "custom"}, "#000000"));
    colors->row("Pomeraj senke", dspin("subtitles.shadow_offset", 1.0, 0.0, 10.0, 0.5, 1, " px"),
                "Rastojanje senke od teksta");
    colors->row("Pozadina iza teksta", check("subtitles.bg_enabled", false), "Poluprovidni pravougaonik iza titla");
    colors->row("Boja pozadine",
                combo("subtitles.bg_opacity",
                      {"Crna (80% providna)", "Crna (50% providna)", "Crna (potpuna)", "Tamnosiva", "Prilagođena..."},
                      {"80", "50", "100", "darkgray", "custom"}, "80"));
    colors->row("Padding pozadine", spin("subtitles.bg_padding", 8, 0, 50, 1, " px"), "Prostor oko teksta unutar pozadine");
    layout->addWidget(colors);

    auto *pos = new SettingsGroup("Pozicija i raspored");
    pos->row("Vertikalna pozicija", slider("subtitles.position", 98, 0, 100, 200), "0 = vrh ekrana, 100 = dno ekrana");
    pos->row("Donja margina", spin("subtitles.margin_v", 20, 0, 200, 1, " px"), "Razmak od dna videa do titla");
    pos->row("Bočna margina", spin("subtitles.margin_h", 25, 0, 300, 1, " px"), "Horizontalno ograničenje teksta");
    pos->row("Poravnanje",
             combo("subtitles.alignment", {"Centar (dole)", "Centar (gore)", "Centar (sredina)", "Levo (dole)", "Desno (dole)"},
                   {"bottom_center", "top_center", "center", "bottom_left", "bottom_right"}, "bottom_center"),
             "Pozicija titla na ekranu");
    pos->row("Skaliraj sa prozorom", check("subtitles.scale_with_window", true), "Veličina titla prati veličinu prozora");
    pos->row("Poravnanje teksta",
             combo("subtitles.justify", {"Auto", "Levo", "Centar", "Desno"}, {"auto", "left", "center", "right"}, "center"),
             "Horizontalno poravnanje višelinijskih titlova");
    layout->addWidget(pos);
    for (auto *group : {font, colors, pos}) {
        group->setDisabled(tvStyle->isChecked());
        connect(tvStyle, &QCheckBox::toggled, group, &QWidget::setDisabled);
    }

    auto *sync = new SettingsGroup("Sinhronizacija");
    sync->row("Kašnjenje titla", dspin("subtitles.delay", 0.0, -30.0, 30.0, 0.1, 1, " sec"),
              "Pomeri titl napred (+) ili nazad (-) u vremenu");
    sync->row("Brzina titla", dspin("subtitles.speed", 1.0, 0.1, 10.0, 0.01, 2, "x"),
              "Ubrzaj/uspori tajming (za film vs. TV verzije)");
    sync->row("FPS titla",
              textCombo("subtitles.fps_override", {"Auto", "23.976", "24.000", "25.000", "29.970", "30.000"}, "Auto"),
              "Zameni frame rate za tajming MicroDVD titlova");
    layout->addWidget(sync);

    auto *ass = new SettingsGroup("ASS / SSA stilovi");
    ass->row("ASS override",
             combo("subtitles.ass_override",
                   {"Poštuj originalni stil", "Zameni samo font", "Zameni sve stilove", "Forsiraj moja podešavanja"},
                   {"no", "font", "style", "force"}, "no"),
             "Koliko tvojih podešavanja primeni na ASS titlove");
    ass->row("Font hinting",
             combo("subtitles.ass_hinting", {"Bez (none)", "Lagan (light)", "Normalan (normal)", "Nativni (native)"},
                   {"none", "light", "normal", "native"}, "none"),
             "Način renderovanja ivica slova");
    ass->row("Text shaping",
             combo("subtitles.ass_shaping", {"Jednostavan (simple)", "Složen (complex / HarfBuzz)"},
                   {"simple", "complex"}, "complex"),
             "Complex je bolji za ne-latinska pisma");
    ass->row("VSFilter kompatibilnost", check("subtitles.vsfilter_compat", true),
             "Skaliraj ASS stilove kao VSFilter (za stare titlove)");
    ass->row("Forsiraj margine", check("subtitles.ass_force_margins", false), "Primeni tvoje margine i na ASS titlove");
    ass->row("Razvuci za prikaz", check("subtitles.stretch_ass", false),
             "Razvuci ASS titlove ako se aspect ratio razlikuje");
    layout->addWidget(ass);

    auto *adv = new SettingsGroup("Napredne opcije");
    adv->row("Dvojni titlovi", check("subtitles.secondary_enabled", false),
             "Prikaži dva titla istovremeno (npr. original + prevod)");
    adv->row("Jezik drugog titla",
             textCombo("subtitles.secondary_lang", {"en", "eng", "english", "sr", "srp", "hr", "de", "fr", "es", "ja"}, "en"),
             "Jezik za sekundarni titl (--secondary-sid)");
    adv->row("Blendovanje u video",
             combo("subtitles.blend", {"Isključeno", "Da (video frame)", "Da (video + OSD)"}, {"no", "video", "video_osd"}, "no"),
             "Renderiši titl direktno u video frame");
    adv->row("Obriši pri seek-u", check("subtitles.clear_on_seek", true), "Ukloni trenutni titl pri preskakanju");
    adv->row("Crno-beli titlovi", check("subtitles.gray", false), "Konvertuj obojene titlove u sive tonove");
    adv->row("Filtriraj SDH", check("subtitles.filter_sdh", false), "Ukloni opise zvukova [music], (laughter) itd.");
    adv->row("Regex filter",
             textCombo("subtitles.filter_regex", {"", R"(\[.*?\])", R"(\(.*?\))", "<[^>]+>", "♪.*?♪"}, ""),
             "Custom regex za filtriranje teksta iz titlova");
    layout->addWidget(adv);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::streamingPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Streaming", "YouTube, torrent i mrežni streamovi");

    auto *yt = new SettingsGroup("YouTube (yt-dlp)");
    yt->row("Podrazumevani kvalitet",
            indexCombo("plugins.youtube.default_quality", {"Audio Only", "360p", "480p", "720p", "1080p", "Best"}, 0),
            "Default kvalitet za YouTube — može se promeniti i u YouTube dialogu");
    yt->row("Max stavki u playlisti", spin("plugins.youtube.max_playlist_items", 100, 10, 500, 10, ""),
            "Koliko stavki maksimalno izvući iz YouTube playliste");
    layout->addWidget(yt);

    auto *dl = new SettingsGroup("Preuzimanje");
    dl->row("Download folder",
            textCombo("torrent.download_dir",
                      {"", QDir::homePath() + "/Downloads/WavePlayer", QDir::homePath() + "/Downloads", "/tmp/waveplayer"}, ""),
            "Gde se čuvaju preuzeti fajlovi (prazno = ~/Downloads/WavePlayer)");
    dl->row("Buffer pre reprodukcije", spin("torrent.buffer_mb", 70, 50, 5000, 50, " MB"),
            "Najviše MB pre puštanja — stvarno se čeka ~3% filma (min 16 MB), uzastopno od početka");
    dl->row("Pre-alokacija diska", check("torrent.preallocate", false),
            "Zauzmi prostor na disku unapred (sporije ali manje fragmentacije)");
    dl->row("Obriši pri zatvaranju", check("torrent.delete_on_close", false), "Obriši preuzete fajlove kad se player zatvori");
    layout->addWidget(dl);

    auto *speed = new SettingsGroup("Ograničenja brzine");
    speed->row("Max download", spin("torrent.max_download_kbps", 0, 0, 100000, 100, " KB/s", "Neograničeno"), "0 = neograničeno");
    speed->row("Max upload", spin("torrent.max_upload_kbps", 0, 0, 100000, 100, " KB/s", "Neograničeno"), "0 = neograničeno");
    speed->row("Max konekcija", spin("torrent.connections_limit", 200, 10, 1000, 10, ""),
               "Maksimalan broj istovremenih konekcija");
    layout->addWidget(speed);

    auto *net = new SettingsGroup("Mreža");
    net->row("Port (od)", spin("torrent.port_min", 6881, 1024, 65535, 1, ""), "Početni port za slušanje");
    net->row("Port (do)", spin("torrent.port_max", 6891, 1024, 65535, 1, ""), "Ako je početni port zauzet, probaju se sledeći do ovog");
    net->row("DHT", check("torrent.dht_enabled", true), "Distributed Hash Table za pronalaženje peer-ova");
    net->row("Enkripcija", indexCombo("torrent.encryption", {"Isključeno", "Omogućeno", "Forsirano"}, 1),
             "Enkriptovana komunikacija sa peer-ovima");
    layout->addWidget(net);

    auto *seed = new SettingsGroup("Seeding");
    seed->row("Seed nakon preuzimanja", check("torrent.seed_after_download", false),
              "Nastavi da deliš fajl drugima kad se preuzme. Uključi samo za sadržaj koji smeš da deliš. "
              "(Tokom preuzimanja BitTorrent uvek razmenjuje delove sa drugima.)");
    seed->row("Seed ratio", dspin("torrent.seed_ratio", 1.0, 0.0, 100.0, 0.1, 1, "x"),
              "Zaustavi seed kad dostigne ovaj ratio (0 = seed zauvek)");
    layout->addWidget(seed);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::addonsPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Dodaci", "Pretraga titlova i metapodaci filmova (ključevi se čuvaju u config.json)");
    const QString sub = "plugins.subtitle_search.";

    auto *os = new SettingsGroup("🔑 OpenSubtitles.com (REST API)");
    os->row("Omogući", check(sub + "providers.opensubtitles", true),
            "API ključ se dobija na opensubtitles.com/consumers");
    os->row("API ključ", edit(sub + "api_key", "API key...", true));
    os->row("Korisničko ime", edit(sub + "os_username", "Opciono"));
    os->row("Lozinka", edit(sub + "os_password", "Opciono", true));
    layout->addWidget(os);

    auto *free = new SettingsGroup("🌍 Ostali provajderi");
    free->row("OpenSubtitles.org", check(sub + "providers.legacy_os_org", false), "Stari API ima ograničen pristup. Preporuka je OpenSubtitles.com.");
    free->row("Podnapisi.net", check(sub + "providers.podnapisi", true), "Potpuno besplatan, bez registracije");
    layout->addWidget(free);

    auto *subdl = new SettingsGroup("📥 Subdl.com");
    subdl->row("Omogući", check(sub + "providers.subdl", false), "Besplatan nivo sa API ključem (subdl.com)");
    subdl->row("API ključ", edit(sub + "subdl_api_key", "Subdl API key...", true));
    layout->addWidget(subdl);

    auto *titlovi = new SettingsGroup("🇷🇸 Titlovi.com");
    titlovi->row("Omogući", check(sub + "providers.titlovi", false), "Najveća ex-YU baza — besplatan nalog na titlovi.com");
    titlovi->row("Korisničko ime", edit(sub + "titlovi_username", "Titlovi.com username"));
    titlovi->row("Lozinka", edit(sub + "titlovi_password", "Titlovi.com password", true));
    layout->addWidget(titlovi);

    auto *tmdb = new SettingsGroup("🎬 TMDb metapodaci");
    tmdb->row("API ključ (v3)", edit("plugins.tmdb.api_key", "Ključ sa themoviedb.org/settings/api", true));
    tmdb->row("Jezik metapodataka",
              combo("plugins.tmdb.language",
                    {"Engleski", "Srpski", "Hrvatski", "Nemački", "Francuski", "Španski", "Italijanski", "Portugalski",
                     "Ruski", "Japanski", "Korejski", "Kineski"},
                    {"en-US", "sr-RS", "hr-HR", "de-DE", "fr-FR", "es-ES", "it-IT", "pt-PT", "ru-RU", "ja-JP", "ko-KR", "zh-CN"},
                    "en-US"));
    layout->addWidget(tmdb);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::interfacePage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Interfejs", "Podešavanja korisničkog interfejsa");

    auto *g1 = new SettingsGroup("Prozor");
    g1->row("Pamti veličinu prozora", check("ui.remember_size", true), "Sačuvaj veličinu pri zatvaranju");
    auto *position = check("ui.remember_position", true);
    position->setEnabled(!Frameless::wayland());
    g1->row("Pamti poziciju", position, Frameless::wayland() ? "Položaj određuje Wayland. Uvek iznad: WaveWM → Pravila prozora → waveplayer" : "");
    g1->row("Pokreni maksimizovano", check("ui.start_maximized", false));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup("Auto-hide kontrola");
    g2->row("Auto-hide kontrole", check("ui.auto_hide", true), "Automatski sakrij kontrole tokom reprodukcije");
    g2->row("Kašnjenje sakrivanja", spin("ui.auto_hide_delay_ms", 3000, 500, 10000, 500, " ms"),
            "Vreme pre nego što se kontrole sakriju");
    g2->row("Sakrij kursor", check("ui.auto_hide_cursor", true), "Sakrij kursor miša zajedno sa kontrolama");
    layout->addWidget(g2);

    auto *g3 = new SettingsGroup("Playlist panel");
    g3->row("Širina panela", spin("ui.playlist_width", 320, 200, 600, 10, " px"));
    g3->row("Prikaži trajanje", check("ui.playlist_show_duration", true), "Prikaži trajanje pored naziva stavke");
    layout->addWidget(g3);
    layout->addStretch();
    return page;
}

QWidget *SettingsDialog::shortcutsPage()
{
    QVBoxLayout *layout;
    auto *page = makePage(layout, "Prečice", "Tastaturne prečice");
    auto *group = new SettingsGroup("Tastaturne prečice");
    const QList<QPair<QString, QString>> shortcuts = {
        {"Play / Pause", "Space"},          {"Stop (welcome screen)", "Home"},
        {"Fullscreen", "F / F11"},          {"Izlaz iz fullscreen-a", "Escape"},
        {"Jačina zvuka +", "↑ (Up)"},       {"Jačina zvuka -", "↓ (Down)"},
        {"Preskoči napred", "→ (Right)"},   {"Preskoči nazad", "← (Left)"},
        {"Mute / Unmute", "M"},             {"Sledeći titl", "S"},
        {"Sledeći audio track", "A"},       {"Od početka", "R"},
        {"OSD info", "O"},                  {"Otvori fajl", "Ctrl+O"},
        {"Mrežni stream", "Ctrl+U"},        {"Torrent stream", "Ctrl+T"},
        {"Pretraga titlova", "Ctrl+Shift+S"},
        {"YouTube", "Ctrl+Y"},
        {"Show / hide playlist", "L"},      {"Sledeći u playlisti", "N"},
        {"Prethodni u playlisti", "P"},     {"Podešavanja", "Ctrl+,"},
        {"Zatvori", "Ctrl+Q"},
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
    auto *page = makePage(layout, "Napredno", "Napredna podešavanja za iskusne korisnike");

    auto *g1 = new SettingsGroup("MPV opcije");
    const QStringList levels = {"no", "fatal", "error", "warn", "info", "v", "debug"};
    g1->row("Log nivo", combo("engine.log_level", levels, levels, "warn"), "Nivo mpv poruka u terminalu");
    g1->row("Veličina keša", spin("engine.cache_size_mb", 128, 0, 2048, 64, " MB"), "Keš za mrežne streamove (0 = default)");
    g1->row("Demuxer readahead", dspin("engine.demuxer_readahead", 5.0, 0.0, 60.0, 1.0, 2, " sec"));
    layout->addWidget(g1);

    auto *g2 = new SettingsGroup("Podaci");
    auto *clearRecent = new QPushButton("Obriši");
    clearRecent->setObjectName("settingsSecondaryBtn");
    clearRecent->setFixedWidth(100);
    connect(clearRecent, &QPushButton::clicked, this, [this] {
        m_config.clearRecentFiles();
        m_config.save();
    });
    g2->row("Nedavni fajlovi", clearRecent, "Obriši listu nedavno otvorenih fajlova");
    auto *resetAll = new QPushButton("Reset");
    resetAll->setObjectName("settingsSecondaryBtn");
    resetAll->setFixedWidth(100);
    connect(resetAll, &QPushButton::clicked, this, [this] { loadValues(Config::defaultsOnly()); });
    g2->row("Sva podešavanja", resetAll, "Vrati sva podešavanja na podrazumevane vrednosti");
    layout->addWidget(g2);

    auto *g3 = new SettingsGroup("Informacije");
    for (const auto &[label, value] : QList<QPair<QString, QString>>{
             {"Config putanja", m_config.path()}, {"Engine", "MPV (libmpv)"}, {"Qt verzija", qVersion()}}) {
        auto *v = new QLabel(value);
        v->setObjectName("settingsValue");
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        g3->row(label, v);
    }
    layout->addWidget(g3);
    layout->addStretch();
    return page;
}
