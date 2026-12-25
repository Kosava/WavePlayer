#include <QInputDialog>
#include "subtitledialog.h"
#include "i18n.h"
#include "config.h"
#include "mediautil.h"
#include "themes.h"
#include <QTimer>
#include <cmath>

#include <QCheckBox>
#include <QFileInfo>
#include <QUrl>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidgetAction>

static const QHash<QString, QPair<QString, QString>> PROVIDER_STYLE = {   // ikona, boja
    {"OpenSubtitles", {"🟢", "#4CAF50"}}, {"OpenSubtitles.org", {"🌍", "#66BB6A"}},
    {"Podnapisi", {"🔵", "#2196F3"}},     {"Subdl", {"🟠", "#FF9800"}},
    {"Lokalno", {"", "#46cfa0"}},
    {"Titlovi.com", {"🇷🇸", "#E91E63"}},
};

// Stavka koja sortira kolone ⬇ i ⭐ po broju, a ne po tekstu ("2k" < "900")
class ResultItem : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem &other) const override
    {
        const int col = treeWidget()->sortColumn();
        if (col == 3 || col == 4)
            return data(col, Qt::UserRole).toDouble() < other.data(col, Qt::UserRole).toDouble();
        return QTreeWidgetItem::operator<(other);
    }
};

SubtitleSearchDialog::SubtitleSearchDialog(Config &config, const QString &filePath, QWidget *parent)
    : QDialog(parent), m_config(config), m_filePath(filePath), m_search(config)
{
    setWindowTitle(tx("🔤 Pretraga titlova"));
    setMinimumSize(780, 520);
    resize(850, 580);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(8);
    layout->setContentsMargins(12, 12, 12, 12);

    auto *top = new QHBoxLayout;
    const QString file = filePath.contains("://") ? QUrl(filePath).fileName() : filePath;
    const QString original = QFileInfo(file).completeBaseName();
    const QString cleaned = cleanSubtitleQuery(original);
    m_query = new QLineEdit(cleaned.isEmpty() ? original : cleaned);
    m_query->setPlaceholderText(tx("Naziv filma ili serije..."));
    top->addWidget(m_query, 3);
    // Jezici: meni sa checkbox-ovima (QCheckBox u meniju ga ne zatvara pri kliku)
    m_langs = m_config.get("plugins.subtitle_search.languages", QStringList{"sr"}).toStringList();
    m_lang = new QToolButton;
    m_lang->setMinimumWidth(130);
    m_lang->setPopupMode(QToolButton::InstantPopup);
    auto *langMenu = new QMenu(m_lang);
    langMenu->setObjectName("subtitleLanguages");
    connect(langMenu, &QMenu::aboutToShow, this, &SubtitleSearchDialog::applyColors);
    connect(langMenu, &QMenu::aboutToHide, this, [this] {
        if (!m_languagesChanged) return;
        m_languagesChanged = false;
        QTimer::singleShot(0, this, &SubtitleSearchDialog::startSearch);
    });
    for (const auto &[name, code] : SubtitleSearch::languages()) {
        auto *box = new QCheckBox(name);
        box->setObjectName("subtitleLanguage");
        box->setChecked(m_langs.contains(code));
        connect(box, &QCheckBox::toggled, this, [this, code = code](bool on) {
            on ? m_langs.append(code) : (void)m_langs.removeAll(code);
            m_config.set("plugins.subtitle_search.languages", m_langs);
            m_config.save();
            m_languagesChanged = true;
            updateLangButton();
        });
        auto *action = new QWidgetAction(langMenu);
        action->setDefaultWidget(box);
        langMenu->addAction(action);
    }
    m_lang->setMenu(langMenu);
    top->addWidget(m_lang);
    m_searchBtn = new QPushButton(tx("🔍 Traži"));
    m_searchBtn->setMinimumWidth(80);
    top->addWidget(m_searchBtn);
    updateLangButton();
    auto *settingsBtn = new QPushButton("⚙");
    settingsBtn->setToolTip(tx("Podešavanja provajdera (API ključevi)"));
    settingsBtn->setFixedWidth(36);
    top->addWidget(settingsBtn);
    layout->addLayout(top);

    m_providers = new QLabel(m_search.providerSummary());
    m_providers->setWordWrap(true);
    m_providers->setTextFormat(Qt::PlainText);
    layout->addWidget(m_providers);

    m_tree = new QTreeWidget;
    m_tree->setHeaderLabels({tx("Naziv"), tx("Jezik"), tx("Provajder"), "⬇", "⭐", tx("Format")});
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSortingEnabled(true);
    m_tree->sortByColumn(-1, Qt::AscendingOrder);   // redosled iz pretrage dok korisnik ne klikne zaglavlje
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(m_tree);

    m_progress = new QProgressBar;
    m_progress->setVisible(false);
    m_progress->setMaximumHeight(4);
    m_progress->setTextVisible(false);
    m_progress->setRange(0, 0);
    layout->addWidget(m_progress);

    m_status = new QLabel;
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    m_hash = new QLabel;
    applyColors();
    bottom->addWidget(m_hash);
    bottom->addStretch();
    m_downloadBtn = new QPushButton(tx("⬇ Preuzmi i učitaj"));
    m_downloadBtn->setMinimumWidth(140);
    m_downloadBtn->setEnabled(false);
    bottom->addWidget(m_downloadBtn);
    auto *close = new QPushButton(tx("Zatvori"));
    bottom->addWidget(close);
    layout->addLayout(bottom);

    connect(m_query, &QLineEdit::returnPressed, this, &SubtitleSearchDialog::startSearch);
    connect(m_searchBtn, &QPushButton::clicked, this, &SubtitleSearchDialog::startSearch);
    connect(settingsBtn, &QPushButton::clicked, this, [this] {
        if (m_downloading) return;
        emit settingsRequested();
        applyColors();
        m_search.resetSession();
        startSearch();
        m_providers->setText(m_search.providerSummary());
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_downloadBtn, &QPushButton::clicked, this, &SubtitleSearchDialog::downloadSelected);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, &SubtitleSearchDialog::downloadSelected);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
        const int i = selectedIndex();
        m_downloadBtn->setEnabled(!m_downloading && i >= 0);
        m_downloadBtn->setText(i >= 0 && !m_results.value(i).localPath.isEmpty() ? tx("Učitaj lokalni titl") : tx("Preuzmi i učitaj"));
        if (i >= 0)
            m_status->setText(m_results[i].filename + (m_results[i].hashMatch ? tx("  ✅ Hash match!") : ""));
    });
    connect(&m_search, &SubtitleSearch::partialResults, this, [this](const SubtitleResults &r) {
        if (m_downloading) return;
        onResults(r);
        m_progress->show();
        m_status->setText(tx("Pronađeno %1 • pretraga se nastavlja").arg(r.size()));
    });
    connect(&m_search, &SubtitleSearch::searchFinished, this, &SubtitleSearchDialog::onResults);
    m_search.chooseSubtitle = [this](const QStringList &names) {
        bool ok = false;
        const auto name = QInputDialog::getItem(this,tx("Titlovi"),tx("Izaberi titl iz arhive"),names,0,false,&ok);
        return ok ? int(names.indexOf(name)) : -1;
    };
    connect(&m_search, &SubtitleSearch::downloadFinished, this, [this](bool ok, const QString &msg) {
        m_downloading = false;
        m_tree->setEnabled(true);
        m_lang->setEnabled(true);
        setBusy(false, ok ? tx("✅ Titl preuzet: ") + QFileInfo(msg).fileName() : tx("❌ Greška: ") + msg);
        if (ok) {
            m_downloaded = msg;
            accept();
        } else {
            QMessageBox::warning(this, tx("Greška pri preuzimanju"), msg);
        }
    });

    startSearch();
}

namespace {
double luminance(QColor color)
{
    auto channel = [](double c) {
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return .2126 * channel(color.redF()) + .7152 * channel(color.greenF()) + .0722 * channel(color.blueF());
}

QString readable(QColor fg, QColor bg)
{
    const double a = luminance(fg) + .05, b = luminance(bg) + .05;
    if (qMax(a,b) / qMin(a,b) >= 4.5) return fg.name();
    return b > .229 ? "#000000" : "#ffffff";
}
}

void SubtitleSearchDialog::applyColors()
{
    const auto theme = getTheme(m_config.get("ui.theme", "midnight_red").toString());
    const QColor bg(theme.value("bg_secondary")), hover(theme.value("bg_tertiary"));
    const QColor text(theme.value("text_primary")), accent(theme.value("accent"));
    const auto normal = readable(text, bg);
    m_lang->menu()->setStyleSheet(QString(
        "QMenu#subtitleLanguages {background:%1; color:%2; padding:4px; border:1px solid %3;}"
        "QCheckBox#subtitleLanguage {background:%1; color:%2; padding:4px 12px; spacing:9px; font-size:14px;}"
        "QCheckBox#subtitleLanguage:hover, QCheckBox#subtitleLanguage:focus {background:%4; color:%5;}"
        "QCheckBox#subtitleLanguage::indicator {width:14px;height:14px;border:2px solid %2;border-radius:4px;background:%1;}"
        "QCheckBox#subtitleLanguage::indicator:checked {background:%6;border-color:%2;}")
        .arg(bg.name(),normal,theme.value("border"),hover.name(),readable(text,hover),readable(accent,bg)));
    const auto label = QString("font-size:12px; color:%1; padding:2px 0;").arg(normal);
    setStyleSheet(QString("QDialog { background:%1; color:%2; }").arg(bg.name(),normal));
    for (auto *l : {m_status,m_providers,m_hash}) l->setStyleSheet(label);
}

void SubtitleSearchDialog::updateLangButton()
{
    m_lang->setText(m_langs.isEmpty() ? tx("Izaberi jezike") : m_langs.size() <= 4 ? tx("Jezici: ") + m_langs.join(", ")
                                                                         : tx("Jezici (%1)").arg(m_langs.size()));
    m_lang->setToolTip(m_langs.join(", "));
    m_searchBtn->setEnabled(!m_langs.isEmpty());
}

void SubtitleSearchDialog::setBusy(bool busy, const QString &status)
{
    m_progress->setVisible(busy);
    m_status->setToolTip({});
    m_searchBtn->setEnabled(!busy && !m_langs.isEmpty());
    m_downloadBtn->setEnabled(!busy && selectedIndex() >= 0);
    m_status->setText(status);
}

int SubtitleSearchDialog::selectedIndex() const
{
    const auto items = m_tree->selectedItems();
    return items.isEmpty() ? -1 : items.first()->data(0, Qt::UserRole).toInt();
}

void SubtitleSearchDialog::startSearch()
{
    const QString query = m_query->text().trimmed();
    if (m_downloading) return;
    if (query.isEmpty() || m_langs.isEmpty()) {
        m_search.cancel();
        m_tree->clear();
        m_results.clear();
        setBusy(false, query.isEmpty() ? tx("Upiši naziv filma ili serije.") : tx("Izaberi bar jedan jezik."));
        return;
    }
    m_tree->clear();
    m_results.clear();
    const QString hash = openSubtitlesHash(m_filePath);
    m_hash->setText(hash.isEmpty() ? QString() : "Hash: " + hash.left(12) + "...");
    setBusy(true, tx("Pretraga u toku..."));
    m_search.search(query, m_langs, m_filePath);
}

void SubtitleSearchDialog::onResults(const SubtitleResults &results)
{
    if (m_downloading) return;
    const int old = selectedIndex();
    const QString selected = old >= 0 ? m_results.value(old).downloadUrl : QString();
    m_tree->clear();
    m_results = results;
    int hashCount = 0;
    m_tree->setSortingEnabled(false);   // inače se reorder-uje posle svake dodate stavke
    {
        QSignalBlocker block(m_tree);
        for (int i = 0; i < results.size(); ++i) {
            const SubtitleResult &r = results[i];
            hashCount += r.hashMatch;
            auto *item = new ResultItem;
            item->setText(0, (r.hashMatch ? "✅ " : "") + r.title);
            item->setToolTip(0, r.filename.isEmpty() ? r.title : r.filename);
            item->setText(1, r.languageName);
            const auto style = PROVIDER_STYLE.value(r.provider);
            item->setText(2, style.first + " " + tx(r.provider));
            if (!style.second.isEmpty())
                item->setForeground(2, QColor(style.second));
            item->setText(3, r.downloads <= 0 ? "-" : r.downloads >= 1000 ? QString("%1k").arg(r.downloads / 1000)
                                                                           : QString::number(r.downloads));
            item->setData(3, Qt::UserRole, r.downloads);
            item->setText(4, r.rating > 0 ? QString::number(r.rating, 'f', 1) : "-");
            item->setData(4, Qt::UserRole, r.rating);
            item->setText(5, r.format.isEmpty() ? "SRT" : r.format.toUpper());
            for (int c = 3; c <= 5; ++c)
                item->setTextAlignment(c, Qt::AlignCenter);
            if (r.hashMatch)
                for (int c = 0; c < 6; ++c)
                    item->setForeground(c, QColor("#00E676"));
            item->setData(0, Qt::UserRole, i);
            m_tree->addTopLevelItem(item);
            if (r.downloadUrl == selected) m_tree->setCurrentItem(item);
        }
        if (!m_tree->currentItem() && m_tree->topLevelItemCount() > 0)
            m_tree->setCurrentItem(m_tree->topLevelItem(0));
    }
    m_tree->setSortingEnabled(true);
    m_downloadBtn->setText(!m_results.value(selectedIndex()).localPath.isEmpty() ? tx("Učitaj lokalni titl") : tx("Preuzmi i učitaj"));
    QStringList errors = m_search.errors();
    errors.removeDuplicates();
    QString message;
    if (results.isEmpty()) {
        message = tx("Nema rezultata. Proveri naziv i izabrane jezike.");
        const auto summary = m_search.summary();
        if (!summary.isEmpty()) message += "\n" + summary.mid(0, 6).join("  ·  ");
    } else {
        message = tx("Pronađeno %1 titlova").arg(results.size());
        if (hashCount) message += tx("  (%1 hash match)").arg(hashCount);
    }
    if (!errors.isEmpty()) message += "\n" + errors.join("  |  ");
    setBusy(false, message);
    m_status->setToolTip(m_search.summary().join("\n"));
}

void SubtitleSearchDialog::downloadSelected()
{
    const int i = selectedIndex();
    if (m_downloading || i < 0 || i >= m_results.size())
        return;
    m_downloading = true;
    m_tree->setEnabled(false);
    m_lang->setEnabled(false);
    SubtitleResult r = m_results[i];
    // Pored videa; za stream/URL (ili folder bez prava upisa) u config/subtitles
    const QFileInfo fi(m_filePath);
    const QString dest = fi.isFile() && QFileInfo(fi.absolutePath()).isWritable() ? fi.absolutePath()
                                                                                : Config::configDir() + "/subtitles";
    setBusy(true, tx("Preuzimanje: %1 (%2)...").arg(r.title, r.provider));
    m_downloadBtn->setEnabled(false);
    if (fi.isFile() && r.localPath.isEmpty())
        r.filename = fi.completeBaseName() + "." + r.language + "." + r.format;
    m_search.download(r, dest);
}
