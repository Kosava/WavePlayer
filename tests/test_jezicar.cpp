// Dodatak Jezičar kroz isti put kojim ga učitava plejer (QPluginLoader + metapodaci).
#include "waveplugin.h"
#include <QJsonObject>
#include <QPluginLoader>
#include <QTemporaryDir>
#include <QtTest>

class FakeHost : public WavePlayerHost {
public:
    QVariantMap settings, info;
    QStringList loaded, messages;
    std::function<void(QString)> onLoad;
    QString currentFile() const override { return {}; }
    void loadFile(const QString &path) override { loaded << path; if (onLoad) onLoad(path); }
    void addToPlaylist(const QStringList &) override {}
    void showOsd(const QString &text, int) override { messages << text; }
    bool runAction(const QString &) override { return false; }
    QList<QPair<QString, QString>> actions() const override { return {}; }
    void seekTo(double) override {}
    void setVolume(int) override {}
    QVariantMap videoInfo() const override { return info; }
    QVariant config(const QString &key, const QVariant &def) const override { return settings.value(key, def); }
    void setConfig(const QString &key, const QVariant &value) override { settings[key] = value; }
    QString dataDir() const override { return {}; }
    QWidget *mainWidget() const override { return nullptr; }
};

class JezicarTest : public QObject {
    Q_OBJECT
    static QString write(const QTemporaryDir &dir, const QString &name, const QByteArray &data)
    {
        QFile f(dir.filePath(name));
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() ? f.fileName() : QString();
    }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
private slots:
    void translates()
    {
        QPluginLoader loader(JEZICAR_PLUGIN);
        const auto meta = loader.metaData();
        QCOMPARE(meta["IID"].toString(), QString(WavePlugin_iid));
        QCOMPARE(meta["MetaData"].toObject()["active"].toBool(true), false);
        auto *plugin = qobject_cast<WavePlugin *>(loader.instance());
        auto *subtitles = qobject_cast<WaveSubtitlePlugin *>(loader.instance());
        QVERIFY2(plugin && subtitles, qPrintable(loader.errorString()));
        QCOMPARE(plugin->name(), meta["MetaData"].toObject()["name"].toString());
        FakeHost host;
        QVERIFY(plugin->initialize(&host));

        QTemporaryDir dir;
        const QByteArray hr = "1\n00:00:01,000 --> 00:00:02,000\nTko je to? Ne znam \xC5\xA1to \xC5\xBE" "eli.\n\n2\n00:00:03,000 --> 00:00:04,000\nUvijek je ovdje.\n";
        const QString original = write(dir, "Film čudan.hr.srt", hr);
        const QString translated = subtitles->processSubtitle(original);
        QVERIFY(!translated.isEmpty() && translated.endsWith(".srt"));
        QVERIFY(read(translated).contains("Uvek je ovde.") && read(translated).contains("Ko je to?"));
        QCOMPARE(read(original), hr);
        QCOMPARE(host.messages.size(), 1);

        const QString english = write(dir, "en.srt", "1\n00:00:01,000 --> 00:00:02,000\nWho is it?\n");
        QVERIFY(subtitles->processSubtitle(english).isEmpty());
        QVERIFY(subtitles->processSubtitle(translated).isEmpty());
        QVERIFY(subtitles->processSubtitle(dir.filePath("nema.srt")).isEmpty());
        QCOMPARE(host.messages.size(), 1);

        host.settings["plugins.jezicar.cyrillic"] = true;
        const QString cyrillic = subtitles->processSubtitle(original);
        QVERIFY(cyrillic != translated && read(cyrillic).contains("Увек је овде."));

        // Bez automatskog prevoda radi samo ručni poziv iz menija.
        host.settings["plugins.jezicar.cyrillic"] = false;
        host.settings["plugins.jezicar.auto"] = false;
        QVERIFY(subtitles->processSubtitle(original).isEmpty());
        plugin->trigger(nullptr);
        QVERIFY(host.loaded.isEmpty());
        host.info["subtitle"] = original;
        QString manual;
        host.onLoad = [&](const QString &path) { manual = subtitles->processSubtitle(path); };
        plugin->trigger(nullptr);
        QCOMPARE(manual, translated);
        plugin->shutdown();
        QVERIFY(!QFile::exists(translated));
    }
};
QTEST_MAIN(JezicarTest)
#include "test_jezicar.moc"
