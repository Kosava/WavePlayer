// Primer WavePlayer plugina: stavka u meniju "Dodaci" prikazuje info o videu na OSD-u,
// a "Podesi" menja tekst pozdrava (čuva se u plugins.hello.greeting).
//
// Samostalno prevođenje (van stabla plejera) — CMakeLists.txt:
//   set(CMAKE_AUTOMOC ON)
//   find_package(Qt6 REQUIRED COMPONENTS Widgets)
//   add_library(moj_plugin MODULE moj.cpp)
//   target_include_directories(moj_plugin PRIVATE /usr/include/waveplayer)
//   target_link_libraries(moj_plugin PRIVATE Qt6::Widgets)
// Gotov .so kopiraj u ~/.config/WavePlayer/plugins/

#include <waveplugin.h>

#include <QFileInfo>
#include <QInputDialog>
#include <QObject>

class HelloPlugin : public QObject, public WavePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID WavePlugin_iid FILE "metadata.json")
    Q_INTERFACES(WavePlugin)

public:
    QString name() const override { return "Hello"; }
    QString version() const override { return "1.0"; }
    QString description() const override { return "Primer plugina — info o videu na OSD-u"; }
    QString icon() const override { return "👋"; }

    bool initialize(WavePlayerHost *host) override
    {
        m_host = host;
        return true;
    }

    QString menuLabel() const override { return "👋  Hello plugin"; }
    void trigger(QWidget *) override
    {
        const QVariantMap info = m_host->videoInfo();
        const QString file = m_host->currentFile();
        m_host->showOsd(QString("%1 — %2 · %3x%4 · %5s")
                            .arg(m_host->config("plugins.hello.greeting", "Zdravo iz plugina").toString(),
                                 file.isEmpty() ? QString("nema fajla") : QFileInfo(file).fileName(),
                                 info["width"].toString(), info["height"].toString(),
                                 QString::number(info["position"].toDouble(), 'f', 0)),
                        3000);
    }

    bool hasConfigure() const override { return true; }
    void configure(QWidget *parent) override
    {
        bool ok = false;
        const QString text = QInputDialog::getText(parent, "Hello plugin", "Pozdrav:", QLineEdit::Normal,
                                                   m_host->config("plugins.hello.greeting", "Zdravo iz plugina").toString(), &ok);
        if (ok)
            m_host->setConfig("plugins.hello.greeting", text);
    }

private:
    WavePlayerHost *m_host = nullptr;
};

#include "helloplugin.moc"
