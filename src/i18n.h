#pragma once
#include <QString>

// Tekst interfejsa: srpski original je ključ u resources/i18n.json.
// Ukrasi oko teksta (emoji, razmaci, dvotačka, tri tačke) nisu deo ključa i ostaju kakvi jesu.
// Tekst bez prevoda se vraća nepromenjen.
QString tx(const QString &serbian);
inline QString tx(const char *serbian) { return tx(QString::fromUtf8(serbian)); }

// "auto" prati jezik sistema; inače sr, en, de, ru, it ili es. Poziva se pre pravljenja prozora.
void setUiLanguage(const QString &setting);
QString uiLanguage();
QString resolveUiLanguage(const QString &setting, const QString &systemLanguage);
