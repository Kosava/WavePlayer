#include "pluginmanager.h"
#include "i18n.h"
#include "config.h"
#include "waveplugin.h"

#include <QCheckBox>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPluginLoader>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

PluginManager::PluginManager(Config &config, WavePlayerHost *host) : m_config(config), m_host(host) {}

void PluginManager::loadAll(const QStringList &dirs)
{
    QStringList seen;   // isto ime u dva foldera — korisnikov (prvi) ima prednost
    for (const QString &dir : dirs) {
        for (const QFileInfo &fi : QDir(dir).entryInfoList({"*.so"}, QDir::Files)) {
            Entry e;
            e.path = fi.absoluteFilePath();
            QPluginLoader loader(e.path);
            const auto meta = loader.metaData();
            e.name = meta["MetaData"].toObject()["name"].toString();
            if (meta["IID"].toString() != WavePlugin_iid || e.name.isEmpty()) {
                e.name.clear();
                e.error = tx("Potreban WavePlayer IID i metadata.json sa poljem name");
                m_entries << e;
                continue;
            }
            if (seen.contains(e.name)) continue;
            e.activeByDefault = meta["MetaData"].toObject()["active"].toBool(true);
            if (!m_config.get("plugins.active." + e.name, e.activeByDefault).toBool()) {
                seen << e.name;
                m_entries << e;
                continue;
            }
            e.plugin = qobject_cast<WavePlugin *>(loader.instance());
            if (!e.plugin) {
                e.error = loader.instance() ? tx("nije WavePlayer plugin (pogrešan IID/verzija API-ja)") : loader.errorString();
                qWarning().noquote() << "Plugin" << fi.fileName() << "nije učitan:" << e.error;
                m_entries << e;
                continue;
            }
            const QString name = e.name;
            if (e.plugin->name() != name) {
                e.error = tx("Ime plugina ne odgovara metapodacima");
                e.plugin = nullptr;
                m_entries << e;
                continue;
            }
            seen << name;
            if (e.plugin->initialize(m_host)) {
                e.enabled = true;
                e.subtitles = qobject_cast<WaveSubtitlePlugin *>(loader.instance());
                qInfo().noquote() << QString("Plugin učitan: %1 v%2 (%3)").arg(name, e.plugin->version(), e.plugin->description());
            } else {
                e.error = tx("initialize() nije uspeo");
                qWarning() << "Plugin inicijalizacija neuspešna:" << name;
            }
            m_entries << e;
        }
    }
}

void PluginManager::shutdownAll()
{
    for (Entry &e : m_entries)
        if (e.enabled) {
            e.plugin->shutdown();
            e.enabled = false;
        }
}

QList<WavePlugin *> PluginManager::active() const
{
    QList<WavePlugin *> out;
    for (const Entry &e : m_entries)
        if (e.enabled)
            out << e.plugin;
    return out;
}

QList<WaveSubtitlePlugin *> PluginManager::subtitlePlugins() const
{
    QList<WaveSubtitlePlugin *> out;
    for (const Entry &e : m_entries)
        if (e.enabled && e.subtitles)
            out << e.subtitles;
    return out;
}

void PluginManager::showDialog(QWidget *parent)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tx("🧩 Plugini"));
    dlg.setObjectName("settingsDialog");
    dlg.setMinimumSize(520, 360);
    auto *layout = new QVBoxLayout(&dlg);

    auto *list = new QWidget;
    auto *ll = new QVBoxLayout(list);
    if (m_entries.isEmpty())
        ll->addWidget(new QLabel(tx("Nema instaliranih plugina.\n\nKopiraj .so fajl u:\n") + Config::configDir() + "/plugins"));
    for (const Entry &e : std::as_const(m_entries)) {
        auto *row = new QHBoxLayout;
        QString text = e.plugin ? QString("<b>%1  %2</b>  v%3<br><small>%4</small>")
                                      .arg(e.plugin->icon(), e.plugin->name(), e.plugin->version(), e.plugin->description())
                                : e.error.isEmpty() ? e.name.toHtmlEscaped() : QString("<b>⚠ %1</b>").arg(QFileInfo(e.path).fileName());
        if (!e.error.isEmpty())
            text += "<br><small style='color:#e50914'>" + e.error.toHtmlEscaped() + "</small>";
        auto *label = new QLabel(text);
        label->setWordWrap(true);
        row->addWidget(label, 1);
        if (!e.name.isEmpty()) {
            auto *active = new QCheckBox(tx("Aktivan"));
            active->setChecked(m_config.get("plugins.active." + e.name, e.activeByDefault).toBool());
            QObject::connect(active, &QCheckBox::toggled, &dlg, [this, name = e.name, &dlg](bool on) {
                m_config.set("plugins.active." + name, on);
                m_config.save();
                QMessageBox::information(&dlg, tx("Plugini"), tx("Promena će biti primenjena nakon restartovanja plejera."));
            });
            row->addWidget(active);
            if (e.enabled && e.plugin->hasConfigure()) {
                auto *cfg = new QPushButton(tx("⚙ Podesi"));
                cfg->setObjectName("settingsSecondaryBtn");
                WavePlugin *p = e.plugin;
                QObject::connect(cfg, &QPushButton::clicked, &dlg, [p, &dlg] { p->configure(&dlg); });
                row->addWidget(cfg);
            }
        }
        ll->addLayout(row);
    }
    ll->addStretch();
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }");
    scroll->setWidget(list);
    layout->addWidget(scroll, 1);
    auto *close = new QPushButton(tx("Zatvori"));
    close->setObjectName("settingsSecondaryBtn");
    QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    layout->addWidget(close, 0, Qt::AlignRight);
    dlg.exec();
}
