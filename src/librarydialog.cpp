#include <QtConcurrentRun>
#include <QFutureWatcher>
#include "librarydialog.h"
#include "i18n.h"
#include "medialibrary.h"
#include "resumestore.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

LibraryDialog::LibraryDialog(MediaLibrary &library, QWidget *parent) : QDialog(parent), m_lib(library)
{
    setWindowTitle(tx("📚 Medijska biblioteka"));
    setObjectName("settingsDialog");   // tamna pozadina teme
    setMinimumSize(820, 520);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);

    m_search = new QLineEdit;
    m_search->setObjectName("searchEdit");
    m_search->setPlaceholderText(tx("Pretraži biblioteku..."));
    m_search->setClearButtonEnabled(true);
    layout->addWidget(m_search);

    auto *body = new QHBoxLayout;
    m_categories = new QListWidget;
    m_categories->setObjectName("playlistWidget");
    m_categories->setFixedWidth(170);
    // Redosled = MediaLibrary::Category
    m_categories->addItems({tx("🕘  Nedavno"), tx("🎬  Filmovi"), tx("📺  Serije"), tx("🎵  Muzika"), tx("⭐  Omiljeno"), tx("📁  Sve")});
    m_categories->setCurrentRow(m_lib.items(MediaLibrary::Recent).isEmpty() ? MediaLibrary::All : MediaLibrary::Recent);
    body->addWidget(m_categories);
    m_items = new QListWidget;
    m_items->setObjectName("playlistWidget");
    m_items->setAlternatingRowColors(true);
    body->addWidget(m_items, 1);
    layout->addLayout(body, 1);

    auto *bottom = new QHBoxLayout;
    m_info = new QLabel;
    m_info->setObjectName("infoLabel");
    bottom->addWidget(m_info, 1);
    auto *addDir = new QPushButton(tx("📂  Dodaj folder..."));
    auto *rescan = new QPushButton(tx("🔄  Skeniraj ponovo"));
    auto *fav = new QPushButton(tx("⭐  Omiljeno"));
    auto *play = new QPushButton(tx("▶  Pusti"));
    auto *close = new QPushButton(tx("Zatvori"));
    for (QPushButton *b : {addDir, rescan, fav, close})
        b->setObjectName("settingsSecondaryBtn");
    play->setObjectName("settingsPrimaryBtn");
    for (QPushButton *b : {addDir, rescan, fav, play, close})
        bottom->addWidget(b);
    layout->addLayout(bottom);

    connect(m_search, &QLineEdit::textChanged, this, &LibraryDialog::refresh);
    connect(m_categories, &QListWidget::currentRowChanged, this, &LibraryDialog::refresh);
    connect(m_items, &QListWidget::itemDoubleClicked, play, &QPushButton::click);
    connect(play, &QPushButton::clicked, this, [this] {
        const QString p = selectedPath();
        if (p.isEmpty())
            return;
        emit playRequested(p);
        accept();
    });
    connect(fav, &QPushButton::clicked, this, [this] {
        const QString p = selectedPath();
        if (!p.isEmpty()) {
            m_lib.toggleFavorite(p);
            m_lib.saveIfDirty();
            refresh();
        }
    });
    auto *watch = new QFutureWatcher<QJsonObject>(this);
    watch->setPendingResultsLimit(4);
    connect(this,&QDialog::finished,watch,&QFutureWatcher<QJsonObject>::cancel);
    connect(watch,&QFutureWatcher<QJsonObject>::resultReadyAt,this,[this,watch](int i) {
        if (!watch->isCanceled()) m_lib.addDiscovered(watch->resultAt(i));
    });
    connect(watch,&QFutureWatcher<QJsonObject>::finished,this,[=,this] {
        if (!watch->isCanceled()) m_lib.finishScan(watch->property("dirs").toStringList());
        addDir->setEnabled(true);
        rescan->setText(tx("🔄  Skeniraj ponovo"));
        refresh();
    });
    auto scan = [=,this](const QStringList &dirs) {
        addDir->setEnabled(false);
        rescan->setText(tx("Otkaži skeniranje"));
        m_info->setText(tx("Skeniranje…"));
        watch->setProperty("dirs",dirs);
        watch->setFuture(QtConcurrent::run([snapshot=m_lib,dirs](QPromise<QJsonObject> &out) {
            snapshot.discover(dirs,[&]{return out.isCanceled();},
                              [&](const QJsonObject &batch){out.addResult(batch);});
        }));
    };
    connect(addDir,&QPushButton::clicked,this,[this,scan] {
        const auto dir = QFileDialog::getExistingDirectory(this,tx("Dodaj folder u biblioteku"),QDir::homePath());
        if (!dir.isEmpty()) scan({dir});
    });
    connect(rescan,&QPushButton::clicked,this,[watch,scan] {
        if (watch->isRunning()) watch->cancel();
        else scan({});
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    refresh();
}

void LibraryDialog::refresh()
{
    const QString keep = selectedPath();
    m_items->clear();
    const auto list = m_lib.items(MediaLibrary::Category(qMax(0, m_categories->currentRow())), m_search->text().trimmed());
    for (const QJsonObject &i : list) {
        const QString path = i["path"].toString();
        QStringList meta;
        if (i["duration"].toDouble() > 0)
            meta << formatTime(i["duration"].toDouble());
        if (i["resume_position"].toDouble() > 0)
            meta << "▶ " + formatTime(i["resume_position"].toDouble());
        if (i["play_count"].toInt() > 0)
            meta << QString("%1×").arg(i["play_count"].toInt());
        const QString text = (i["favorite"].toBool() ? "⭐ " : "") + (i["watched"].toBool() ? QString("✓ ") : QString())
                             + i["title"].toString() + (meta.isEmpty() ? "" : "    " + meta.join(" • "))
                             + "\n    " + QFileInfo(path).absolutePath();
        auto *item = new QListWidgetItem(text);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
        if (!QFileInfo::exists(path))
            item->setForeground(Qt::gray);
        m_items->addItem(item);
        if (path == keep)
            m_items->setCurrentItem(item);
    }
    if (m_lib.count() == 0)
        m_info->setText(tx("Biblioteka je prazna — dodaj folder sa filmovima ili muzikom"));
    else
        m_info->setText(tx("%1 od %2 stavki").arg(list.size()).arg(m_lib.count()));
}

QString LibraryDialog::selectedPath() const
{
    const QListWidgetItem *it = m_items->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}
