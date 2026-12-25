#include "config.h"
#include "i18n.h"
#include "settingsdialog.h"
#include "themes.h"
#include "welcomewidget.h"
#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QtTest>

static QStringList matches(const QString &text, const QRegularExpression &re)
{
    QStringList out;
    for (auto it = re.globalMatch(text); it.hasNext();)
        out << it.next().captured();
    out.sort();
    return out;
}

// Spaja susedne C++ literale i razrešava \n, \" i "\\"
static QString literal(const QString &source)
{
    static const QRegularExpression part("\"((?:[^\"\\\\\\n]|\\\\.)*)\"");
    QString out;
    for (auto it = part.globalMatch(source); it.hasNext();)
        out += it.next().captured(1);
    return out.replace("\\n", "\n").replace("\\\"", "\"").replace("\\\\", "\\");
}

class I18nTest : public QObject {
    Q_OBJECT
    QJsonObject m_texts;
    QStringList m_languages;

    static QStringList sources()
    {
        QStringList out;
        QDirIterator files(SOURCE_DIR "/src", {"*.cpp", "*.h"}, QDir::Files);
        while (files.hasNext()) {
            QFile f(files.next());
            if (!f.fileName().contains("/i18n.") && f.open(QIODevice::ReadOnly))
                out << QString::fromUtf8(f.readAll());
        }
        return out;
    }

private slots:
    void initTestCase()
    {
        QFile f(":/i18n.json");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto root = QJsonDocument::fromJson(f.readAll()).object();
        m_texts = root["texts"].toObject();
        for (const auto &l : root["languages"].toArray())
            m_languages << l.toString();
        QCOMPARE(m_languages, (QStringList{"en", "de", "ru", "it", "es"}));
        QVERIFY(m_texts.size() > 500);
    }
    void cleanup() { setUiLanguage("sr"); }

    void table()
    {
        static const QRegularExpression slots_("%\\d"), tags("</?[a-z][^>]*>");
        for (auto it = m_texts.begin(); it != m_texts.end(); ++it) {
            const auto row = it.value().toArray();
            QVERIFY2(row.size() == m_languages.size(), qPrintable(it.key()));
            for (const auto &v : row) {
                const QString text = v.toString();
                QVERIFY2(!text.trimmed().isEmpty(), qPrintable(it.key()));
                QVERIFY2(matches(it.key(), slots_) == matches(text, slots_), qPrintable(text));
                QVERIFY2(matches(it.key(), tags) == matches(text, tags), qPrintable(text));
                QVERIFY2(it.key().count('\n') == text.count('\n'), qPrintable(text));
            }
        }
    }

    // Svaki tx("...") ima prevod, a tabela nema viška
    void sourceTextsAreTranslated()
    {
        static const QRegularExpression call("\\btx\\(\\s*(\"(?:[^\"\\\\\\n]|\\\\.)*\"(?:\\s*\"(?:[^\"\\\\\\n]|\\\\.)*\")*)\\s*\\)");
        static const QRegularExpression any("\"(?:[^\"\\\\\\n]|\\\\.)*\"(?:\\s*\"(?:[^\"\\\\\\n]|\\\\.)*\")*");
        const auto coreOf = [](QString s) {
            static const QRegularExpression head("^[^\\p{L}\\p{N}%<(+„]+"), tail("[ .:…\\n]+$");
            return s.remove(head).remove(tail);
        };
        QSet<QString> literals;
        int calls = 0;
        for (const QString &source : sources()) {
            for (auto it = call.globalMatch(source); it.hasNext(); ++calls) {
                const QString text = literal(it.next().captured(1));
                QVERIFY2(m_texts.contains(text) || m_texts.contains(coreOf(text)), qPrintable("Nema prevoda: " + text));
            }
            for (auto it = any.globalMatch(source); it.hasNext();) {
                const QString text = literal(it.next().captured());
                literals << text << coreOf(text);
            }
        }
        QVERIFY(calls > 600);
        for (const QString &key : m_texts.keys())
            QVERIFY2(literals.contains(key), qPrintable("Višak u tabeli: " + key));
    }

    // Srpski tekst van tx() korisnik bi video neprevedeno. Dozvoljeni su log i podaci.
    void noUntranslatedText()
    {
        static const QRegularExpression serbian("\"[^\"\\n]*[čćšžđČĆŠŽĐ][^\"\\n]*\"");
        static const QRegularExpression skip("tx\\(|q(Info|Warning|Debug|Critical)\\(|^\\s*//|\\{\"[^\"]+\", \"[a-z]{2}\"\\}");
        static const QRegularExpression noticeText("LEGAL_DISCLAIMER_SR|TORRENT_NOTICE_SR");
        for (const QString &source : sources())
            for (const QString &statement : source.split(';')) {
                if (!serbian.match(statement).hasMatch() || statement.contains(noticeText) || statement.contains("tx("))
                    continue;
                for (const QString &line : statement.split('\n')) {
                    if (!serbian.match(line).hasMatch() || line.contains(skip) || statement.contains(QRegularExpression("q(Info|Warning|Debug)\\(")))
                        continue;
                    QVERIFY2(line.contains("seeding posle preuzimanja") || line.contains("pre URL-a"), qPrintable(line));
                }
            }
    }

    void lookup()
    {
        QCOMPARE(tx("Zatvori"), QString("Zatvori"));
        setUiLanguage("de");
        QCOMPARE(uiLanguage(), QString("de"));
        QCOMPARE(tx("Zatvori"), QString("Schließen"));
        QCOMPARE(tx("⚙  Podešavanja..."), QString("⚙  Einstellungen..."));
        QCOMPARE(tx("❌ Greška: "), QString("❌ Fehler: "));
        QCOMPARE(tx("ℹ  O programu..."), QString("ℹ  Über..."));
        QCOMPARE(tx("%1 od %2 stavki").arg(1).arg(2), QString("1 von 2 Einträgen"));
        QCOMPARE(tx("nepoznat tekst"), QString("nepoznat tekst"));
        QCOMPARE(tx(""), QString());
        setUiLanguage("ru");
        QCOMPARE(tx("Zatvori"), QString("Закрыть"));
        setUiLanguage("sr");
        QCOMPARE(tx("Zatvori"), QString("Zatvori"));
    }

    void systemLanguage()
    {
        QCOMPARE(resolveUiLanguage("auto", "sr-Latn-RS"), QString("sr"));
        QCOMPARE(resolveUiLanguage("auto", "hr-HR"), QString("sr"));
        QCOMPARE(resolveUiLanguage("auto", "de-AT"), QString("de"));
        QCOMPARE(resolveUiLanguage("auto", "es_MX"), QString("es"));
        QCOMPARE(resolveUiLanguage("auto", "ja-JP"), QString("en"));
        QCOMPARE(resolveUiLanguage("auto", ""), QString("en"));
        QCOMPARE(resolveUiLanguage("it", "sr-RS"), QString("it"));
        QCOMPARE(resolveUiLanguage("xx", "ru-RU"), QString("ru"));
    }

    void settingsFit_data()
    {
        QTest::addColumn<QString>("language");
        for (const char *l : {"sr", "en", "de", "ru", "it", "es"})
            QTest::newRow(l) << QString(l);
    }
    // Dijalog ima fiksnu širinu: duži prevod ne sme da bude odsečen
    void settingsFit()
    {
        QFETCH(QString, language);
        setUiLanguage(language);
        QTemporaryDir dir;
        Config config(dir.filePath("config.json"));
        config.set("ui.language", language);
        qApp->setStyleSheet(getStylesheet(config.get("ui.theme").toString()));
        SettingsDialog dialog(config);
        dialog.show();
        auto *stack = dialog.findChild<QStackedWidget *>();
        QVERIFY(stack);
        for (int page = 0; page < stack->count(); ++page) {
            stack->setCurrentIndex(page);
            QCoreApplication::processEvents();
            const QByteArray at = language.toUtf8() + " strana " + QByteArray::number(page);
            for (auto *scroll : stack->currentWidget()->findChildren<QScrollArea *>())
                QVERIFY2(scroll->widget()->minimumSizeHint().width() <= scroll->viewport()->width(), at);
            if (auto *scroll = qobject_cast<QScrollArea *>(stack->currentWidget()))
                QVERIFY2(scroll->widget()->minimumSizeHint().width() <= scroll->viewport()->width(), at);
        }
        for (auto *button : dialog.findChildren<QAbstractButton *>())
            QVERIFY2(button->width() >= button->sizeHint().width() || button->text().isEmpty(),
                     qPrintable(language + ": " + button->text() + QString(" %1<%2").arg(button->width()).arg(button->sizeHint().width())));

        for (auto *label : dialog.findChildren<QLabel *>("themeCardName"))
            QVERIFY2(label->width() >= label->sizeHint().width(), qPrintable(label->text()));

        bool found = false;
        for (auto *box : dialog.findChildren<QComboBox *>())
            if (box->findText("Русский") >= 0 && box->findText("Deutsch") >= 0) {
                found = true;
                QCOMPARE(box->count(), 7);
                QCOMPARE(box->currentIndex(), QStringList({"auto", "sr", "en", "de", "ru", "it", "es"}).indexOf(language));
            }
        QVERIFY(found);
    }
};

QTEST_MAIN(I18nTest)
#include "test_i18n.moc"
