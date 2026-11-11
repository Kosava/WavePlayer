#include "subtitledialog.h"
#include "config.h"
#include "mediautil.h"

#include <QCheckBox>
#include <QFileInfo>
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
#include <QWidgetAction>
#include <QVBoxLayout>

static const QHash<QString, QPair<QString, QString>> PROVIDER_STYLE = {   // ikona, boja
    {"OpenSubtitles", {"🟢", "#4CAF50"}}, {"OpenSubtitles.org", {"🌍", "#66BB6A"}},
    {"Podnapisi", {"🔵", "#2196F3"}},     {"Subdl", {"🟠", "#FF9800"}},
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
    setWindowTitle("🔤 Pretraga titlova");
    setMinimumSize(780, 520);
    resize(850, 580);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(8);
    layout->setContentsMargins(12, 12, 12, 12);

    auto *top = new QHBoxLayout;
    m_query = new QLineEdit(QFileInfo(filePath).completeBaseName());
    m_query->setPlaceholderText("Naziv filma ili serije...");
    top->addWidget(m_query, 3);
    // Jezici: meni sa checkbox-ovima (QCheckBox u meniju ga ne zatvara pri kliku)
    m_langs = m_config.get("plugins.subtitle_search.languages", QStringList{"sr"}).toStringList();
    m_lang = new QToolButton;
    m_lang->setMinimumWidth(130);
    m_lang->setPopupMode(QToolButton::InstantPopup);
    auto *langMenu = new QMenu(m_lang);
    langMenu->setStyleSheet("QMenu { background-color: #1e1e1e; border: 1px solid #333; padding: 4px 0; }");   // checkbox tekst iz teme je svetao
    for (const auto &[name, code] : SubtitleSearch::languages()) {
        auto *box = new QCheckBox(name);
        box->setStyleSheet("padding: 3px 10px;");
        box->setChecked(m_langs.contains(code));
        connect(box, &QCheckBox::toggled, this, [this, code = code](bool on) {
            on ? m_langs.append(code) : (void)m_langs.removeAll(code);
            m_config.set("plugins.subtitle_search.languages", m_langs);
            m_config.save();
            updateLangButton();
        });
        auto *action = new QWidgetAction(langMenu);
        action->setDefaultWidget(box);
        langMenu->addAction(action);
    }
    m_lang->setMenu(langMenu);
    top->addWidget(m_lang);
    m_searchBtn = new QPushButton("🔍 Traži");
    m_searchBtn->setMinimumWidth(80);
    top->addWidget(m_searchBtn);
    updateLangButton();
    auto *settingsBtn = new QPushButton("⚙");
    settingsBtn->setToolTip("Podešavanja provajdera (API ključevi)");
    settingsBtn->setFixedWidth(36);
    top->addWidget(settingsBtn);
    layout->addLayout(top);

    m_providers = new QLabel(m_search.providerSummary());
    m_providers->setStyleSheet("font-size: 11px; color: #888; padding: 2px 0;");
    layout->addWidget(m_providers);

    m_tree = new QTreeWidget;
    m_tree->setHeaderLabels({"Naziv", "Jezik", "Provajder", "⬇", "⭐", "Format"});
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
    m_status->setStyleSheet("font-size: 11px; color: #888; padding: 2px 0;");
    layout->addWidget(m_status);

    auto *bottom = new QHBoxLayout;
    m_hash = new QLabel;
    m_hash->setStyleSheet("font-size: 11px; color: #666;");
    bottom->addWidget(m_hash);
    bottom->addStretch();
    m_downloadBtn = new QPushButton("⬇ Preuzmi i učitaj");
    m_downloadBtn->setMinimumWidth(140);
    m_downloadBtn->setEnabled(false);
    bottom->addWidget(m_downloadBtn);
    auto *close = new QPushButton("Zatvori");
    bottom->addWidget(close);
    layout->addLayout(bottom);

    connect(m_query, &QLineEdit::returnPressed, this, &SubtitleSearchDialog::startSearch);
    connect(m_searchBtn, &QPushButton::clicked, this, &SubtitleSearchDialog::startSearch);
    connect(settingsBtn, &QPushButton::clicked, this, [this] {
        emit settingsRequested();
        m_providers->setText(m_search.providerSummary());
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_downloadBtn, &QPushButton::clicked, this, &SubtitleSearchDialog::downloadSelected);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, &SubtitleSearchDialog::downloadSelected);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
        const int i = selectedIndex();
        m_downloadBtn->setEnabled(i >= 0);
        if (i >= 0)
            m_status->setText(m_results[i].filename + (m_results[i].hashMatch ? "  ✅ Hash match!" : ""));
    });
    connect(&m_search, &SubtitleSearch::searchFinished, this, &SubtitleSearchDialog::onResults);
    connect(&m_search, &SubtitleSearch::downloadFinished, this, [this](bool ok, const QString &msg) {
        setBusy(false, ok ? "✅ Titl preuzet: " + QFileInfo(msg).fileName() : "❌ Greška: " + msg);
        if (ok) {
            m_downloaded = msg;
            accept();
        } else {
            QMessageBox::warning(this, "Greška pri preuzimanju", msg);
        }
    });

    startSearch();
}

void SubtitleSearchDialog::updateLangButton()
{
    m_lang->setText(m_langs.isEmpty() ? "Jezici: ništa" : "Jezici: " + m_langs.join(", "));
    m_searchBtn->setEnabled(!m_langs.isEmpty());
}

void SubtitleSearchDialog::setBusy(bool busy, const QString &status)
{
    m_progress->setVisible(busy);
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
    if (query.isEmpty() || m_langs.isEmpty())
        return;
    m_tree->clear();
    m_results.clear();
    const QString hash = openSubtitlesHash(m_filePath);
    m_hash->setText(hash.isEmpty() ? QString() : "Hash: " + hash.left(12) + "...");
    setBusy(true, "Pretraga u toku...");
    m_search.search(query, m_langs, m_filePath);
}

void SubtitleSearchDialog::onResults(const SubtitleResults &results)
{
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
            item->setText(2, style.first + " " + r.provider);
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
        }
        if (m_tree->topLevelItemCount() > 0)
            m_tree->setCurrentItem(m_tree->topLevelItem(0));
    }
    m_tree->setSortingEnabled(true);
    QStringList errors = m_search.errors();
    errors.removeDuplicates();
    setBusy(false, results.isEmpty() ? (errors.isEmpty() ? QString("Nema pronađenih titlova za ovaj upit.")
                                                         : "⚠ Greška u vezi: " + errors.join("  |  "))
                                     : QString("Pronađeno %1 titlova").arg(results.size())
                                           + (hashCount ? QString("  (%1 hash match)").arg(hashCount) : ""));
}

void SubtitleSearchDialog::downloadSelected()
{
    const int i = selectedIndex();
    if (i < 0)
        return;
    const SubtitleResult &r = m_results[i];
    // Pored videa; za stream/URL (ili folder bez prava upisa) u config/subtitles
    const QFileInfo fi(m_filePath);
    const QString dest = fi.isFile() && QFileInfo(fi.absolutePath()).isWritable() ? fi.absolutePath()
                                                                                : Config::configDir() + "/subtitles";
    setBusy(true, QString("Preuzimanje: %1 (%2)...").arg(r.title, r.provider));
    m_downloadBtn->setEnabled(false);
    m_search.download(r, dest);
}
