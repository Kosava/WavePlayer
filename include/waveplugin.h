#pragma once
// WavePlayer plugin API (verzija 1) — plugin je Qt plugin (.so) koji implementira WavePlugin.
//
// Plugini se učitavaju iz:
//   ~/.config/WavePlayer/plugins/*.so
//   /usr/lib/waveplayer/plugins/*.so
//
// Minimalan plugin:
//   class Moj : public QObject, public WavePlugin {
//       Q_OBJECT
//       // metadata.json mora da sadrži {"name":"Moj"}; "active":false znači isključen dok ga korisnik ne uključi
//       Q_PLUGIN_METADATA(IID WavePlugin_iid FILE "metadata.json")
//       Q_INTERFACES(WavePlugin)
//   public:
//       QString name() const override { return "Moj"; }
//       QString version() const override { return "1.0"; }
//       bool initialize(WavePlayerHost *host) override { m_host = host; return true; }
//   };
// Primer: examples/hello-plugin. Sve metode hosta se zovu iz GUI niti.

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QtPlugin>

class QWidget;

// Šta plugin može da traži od plejera
class WavePlayerHost {
public:
    virtual ~WavePlayerHost() = default;

    virtual QString currentFile() const = 0;
    virtual void loadFile(const QString &pathOrUrl) = 0;            // fajl, URL, magnet, titl
    virtual void addToPlaylist(const QStringList &paths) = 0;
    virtual void showOsd(const QString &text, int durationMs = 2000) = 0;
    virtual bool runAction(const QString &name) = 0;                // play_pause, seek_forward...
    virtual QList<QPair<QString, QString>> actions() const = 0;     // (ime, opis)
    virtual void seekTo(double seconds) = 0;
    virtual void setVolume(int volume) = 0;
    // state ("STOPPED"/"PLAYING"/"PAUSED"), position, duration, volume, muted, speed, width, height,
    // subtitle (putanja aktivnog titla iz fajla, uvek original)
    virtual QVariantMap videoInfo() const = 0;
    virtual QVariant config(const QString &key, const QVariant &def = {}) const = 0;   // "plugins.moj.kljuc"
    virtual void setConfig(const QString &key, const QVariant &value) = 0;            // čuva odmah
    virtual QString dataDir() const = 0;                            // ~/.config/WavePlayer/plugins
    virtual QWidget *mainWidget() const = 0;                        // roditelj za dijaloge
};

class WavePlugin {
public:
    virtual ~WavePlugin() = default;

    virtual QString name() const = 0;   // jedinstveno; ključ za uključi/isključi
    virtual QString version() const = 0;
    virtual QString description() const { return {}; }
    virtual QString icon() const { return "🧩"; }

    virtual bool initialize(WavePlayerHost *host) = 0;   // false → plugin se isključuje
    virtual void shutdown() {}

    // Stavka u meniju "Dodaci" (prazno = bez stavke)
    virtual QString menuLabel() const { return {}; }
    virtual void trigger(QWidget *parent) { Q_UNUSED(parent); }

    virtual bool hasConfigure() const { return false; }
    virtual void configure(QWidget *parent) { Q_UNUSED(parent); }
};

#define WavePlugin_iid "org.waveplayer.WavePlugin/1"
Q_DECLARE_INTERFACE(WavePlugin, WavePlugin_iid)

// Opcioni dodatak uz WavePlugin: Q_INTERFACES(WavePlugin WaveSubtitlePlugin).
// Plejer ga zove kad titl iz fajla postane aktivan. Original ostaje kao zasebna traka.
class WaveSubtitlePlugin {
public:
    virtual ~WaveSubtitlePlugin() = default;

    // Putanja obrađenog titla, ili prazno kad titl treba da ostane kakav jeste.
    // Fajl mora da postoji dok plugin radi. Plejer pamti samo putanju originala.
    virtual QString processSubtitle(const QString &path) = 0;
    virtual QString subtitleTitle() const = 0;   // ime trake u meniju
};

#define WaveSubtitlePlugin_iid "org.waveplayer.WaveSubtitlePlugin/1"
Q_DECLARE_INTERFACE(WaveSubtitlePlugin, WaveSubtitlePlugin_iid)
