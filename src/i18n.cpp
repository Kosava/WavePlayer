#include "i18n.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

static QString s_language = "sr";
static QHash<QString, QString> s_texts;

QString tx(const QString &serbian)
{
    if (s_texts.isEmpty())
        return serbian;
    if (const auto it = s_texts.constFind(serbian); it != s_texts.constEnd())
        return *it;
    qsizetype from = 0, to = serbian.size();
    while (from < to && !serbian[from].isLetterOrNumber() && !QStringView(u"%<(+„").contains(serbian[from]))
        ++from;
    while (to > from && QStringView(u" .:…\n").contains(serbian[to - 1]))
        --to;
    const auto it = s_texts.constFind(serbian.mid(from, to - from));
    return it == s_texts.constEnd() ? serbian : serbian.left(from) + *it + serbian.mid(to);
}

QString resolveUiLanguage(const QString &setting, const QString &systemLanguage)
{
    static const QStringList SUPPORTED = {"sr", "en", "de", "ru", "it", "es"};
    if (SUPPORTED.contains(setting))
        return setting;
    const QString system = systemLanguage.section(QChar('-'), 0, 0).section(QChar('_'), 0, 0).toLower();
    if (QStringList{"hr", "bs", "sh", "cnr"}.contains(system))
        return "sr";   // bliže od engleskog
    return SUPPORTED.contains(system) ? system : "en";
}

void setUiLanguage(const QString &setting)
{
    s_language = resolveUiLanguage(setting, QLocale::system().uiLanguages().value(0));
    s_texts.clear();

    static QTranslator qtTexts;   // dugmad u Qt-ovim dijalozima (qt6-translations, ako je instaliran)
    QCoreApplication::removeTranslator(&qtTexts);
    if (s_language == "sr")
        return;
    if (s_language != "en" && qtTexts.load("qtbase_" + s_language, QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QCoreApplication::installTranslator(&qtTexts);

    QFile file(":/i18n.json");
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Prevodi interfejsa nisu dostupni";
        return;
    }
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    const auto column = root["languages"].toArray().toVariantList().indexOf(s_language);
    const auto texts = root["texts"].toObject();
    for (auto it = texts.begin(); it != texts.end(); ++it)
        if (const QString text = it.value().toArray().at(column).toString(); !text.isEmpty())
            s_texts.insert(it.key(), text);
}

QString uiLanguage() { return s_language; }
