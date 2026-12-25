// Jezičar: titl sa hrvatskog prevodi na srpski čim se učita. Original se ne menja i
// ostaje u listi titlova, a prevod je privremen fajl koji nestaje sa plejerom.

#include "ffi/jezicar.h"

#include <waveplugin.h>

#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QObject>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <memory>

class JezicarPlugin : public QObject, public WavePlugin, public WaveSubtitlePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID WavePlugin_iid FILE "metadata.json")
    Q_INTERFACES(WavePlugin WaveSubtitlePlugin)

public:
    QString name() const override { return "Jezičar"; }
    QString version() const override { return QString::fromUtf8(jezicar_version()); }
    QString description() const override { return "Prevodi hrvatske titlove na srpski, bez interneta"; }
    QString icon() const override { return "🔤"; }

    bool initialize(WavePlayerHost *host) override
    {
        m_host = host;
        m_dir = std::make_unique<QTemporaryDir>();
        return m_dir->isValid();
    }
    void shutdown() override { m_dir.reset(); }

    QString subtitleTitle() const override { return cyrillic() ? "Српски (Jezičar)" : "Srpski (Jezičar)"; }

    QString processSubtitle(const QString &path) override
    {
        if (!m_dir || (!m_force && !m_host->config(AUTO, true).toBool())) return {};
        uint8_t *text = nullptr;
        size_t size = 0, replaced = 0;
        const int result = jezicar_translate(QFile::encodeName(path).constData(), m_force, cyrillic(), &text, &size, &replaced);
        if (result != 0) {
            if (m_force) m_host->showOsd("Jezičar: titl nije moguće prevesti", 3000);
            return {};
        }
        const QByteArray data(reinterpret_cast<const char *>(text), qsizetype(size));
        jezicar_free(text, size);

        // Ime zavisi od sadržaja, pa izmenjen titl ili drugo pismo daju novu traku.
        const QByteArray hash = QCryptographicHash::hash(QFile::encodeName(path) + data, QCryptographicHash::Sha256).toHex().left(16);
        const QString target = m_dir->filePath(QString::fromLatin1(hash) + "." + QFileInfo(path).suffix().toLower());
        QFile file(target);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush()) return {};
        m_host->showOsd(QString("Jezičar: titl je preveden, zamena: %1").arg(replaced), 3000);
        return target;
    }

    QString menuLabel() const override { return "🔤  Jezičar: prevedi titl"; }
    void trigger(QWidget *) override
    {
        const QString path = m_host->videoInfo()["subtitle"].toString();
        if (path.isEmpty()) {
            m_host->showOsd("Jezičar: prvo učitaj titl iz fajla", 3000);
            return;
        }
        // Ručno tražen prevod radi i kad titl ne liči na hrvatski.
        m_force = true;
        m_host->loadFile(path);
        m_force = false;
    }

    bool hasConfigure() const override { return true; }
    void configure(QWidget *parent) override
    {
        QDialog dialog(parent);
        dialog.setWindowTitle("Jezičar");
        dialog.setObjectName("settingsDialog");
        auto *layout = new QVBoxLayout(&dialog);
        auto *automatic = new QCheckBox("Automatski prevedi hrvatske titlove");
        automatic->setChecked(m_host->config(AUTO, true).toBool());
        auto *script = new QCheckBox("Prikaži prevod ćirilicom");
        script->setChecked(cyrillic());
        auto *note = new QLabel("Važi od sledećeg učitanog titla. Original je uvek u listi titlova.");
        note->setWordWrap(true);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        for (QWidget *w : {static_cast<QWidget *>(automatic), static_cast<QWidget *>(script), static_cast<QWidget *>(note), static_cast<QWidget *>(buttons)})
            layout->addWidget(w);
        if (dialog.exec() != QDialog::Accepted) return;
        m_host->setConfig(AUTO, automatic->isChecked());
        m_host->setConfig(CYRILLIC, script->isChecked());
    }

private:
    static constexpr const char *AUTO = "plugins.jezicar.auto";
    static constexpr const char *CYRILLIC = "plugins.jezicar.cyrillic";
    bool cyrillic() const { return m_host && m_host->config(CYRILLIC, false).toBool(); }

    WavePlayerHost *m_host = nullptr;
    std::unique_ptr<QTemporaryDir> m_dir;
    bool m_force = false;
};

#include "jezicarplugin.moc"
