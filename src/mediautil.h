#pragma once
// Čista logika bez UI-a i mreže (pokrivena testom): čišćenje upita za titlove,
// OpenSubtitles hash, parsiranje imena fajla za TMDb, raspakivanje gzip/zip.

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>

// 'Cold.Storage.2026.1080p.WEBRip.x264.AAC5.1-[YTS.BZ]' → 'Cold Storage 2026'
QString cleanSubtitleQuery(const QString &raw);
// Samo ime serije, bez S01E01 (Podnapisi bolje radi sa kraćim upitom)
QString seriesQuery(const QString &raw);
// OpenSubtitles hash (veličina + prvih i poslednjih 64 KB); "" ako fajl nije pogodan
QString openSubtitlesHash(const QString &filePath);

struct ParsedName {
    QString title;
    int year = 0;
    int season = 0;
    int episode = 0;
};
// "Andor - S02E03 - Harvest.mkv" → Andor, S2E3; "The.Matrix.1999.1080p.mkv" → The Matrix, 1999
ParsedName parseMediaFilename(const QString &fileName);

// Raspakivanje preuzetog titla. Vraćaju prazan QByteArray ako format ne odgovara.
QByteArray gunzip(const QByteArray &data);
QByteArray firstSubtitleFromZip(const QByteArray &zip, QString *fileName, const QString &video = {},
                              const QString &language = {},
                              const std::function<int(const QStringList &)> &choose = {});

// Ime titla sa servera → bezbedno ime fajla (bez putanje i tačke na početku, uvek .srt/.ass/...)
QString safeFileName(QString name);
