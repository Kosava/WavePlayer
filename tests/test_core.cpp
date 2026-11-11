// Mali self-check za Config i ResumeStore (ctest).
#undef NDEBUG
#include "config.h"
#include "gamepaddecoder.h"
#include "medialibrary.h"
#include "mediautil.h"
#include "youtube.h"
#include "resumestore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cassert>
#include <cstdio>
#include <linux/input.h>

int main(int argc, char **argv)
{
    QTemporaryDir tmp;
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    QCoreApplication app(argc, argv);

    // Config: default-i, dot-ključevi, recent lista, čuvanje
    {
        Config c;
        assert(c.get("subtitles.font_size").toInt() == 46);
        assert(c.get("nema.ovog", 7).toInt() == 7);
        c.set("audio.volume", 55);
        c.set("novo.duboko.polje", "x");
        for (int i = 0; i < 25; ++i)
            c.addRecentFile(QString("/f%1").arg(i));
        c.addRecentFile("/f3");
        assert(c.recentFiles().size() == 20 && c.recentFiles().first() == "/f3");
        assert(c.get("torrent.seed_after_download").toBool() == false);
        c.save();
        Config d;
        assert(d.get("audio.volume").toInt() == 55);
        assert(d.get("novo.duboko.polje").toString() == "x");
        assert(d.get("subtitles.bold").toBool());   // default ostaje posle merge-a
    }

    // ResumeStore: pravila pamćenja
    {
        const QString path = tmp.path() + "/resume.json";
        ResumeStore r(path);
        r.update("/film.mkv", 10, 3600);           // tek počelo
        assert(!r.get("/film.mkv"));
        r.update("/film.mkv", 600, 3600);
        assert(r.get("/film.mkv")->first == 600);
        r.update("/kratko.mp3", 60, 100);          // prekratko
        assert(!r.get("/kratko.mp3"));
        r.update("/film.mkv", 3500, 3600);         // odgledano → briše
        assert(!r.get("/film.mkv"));
        r.update("/b.mkv", 300, 3600);
        r.flush(true);
        ResumeStore r2(path);
        assert(r2.get("/b.mkv")->second == 3600);
        assert(formatTime(3725) == "1:02:05" && formatTime(65) == "1:05");
    }

    // Upiti za titlove (primeri iz Python verzije)
    {
        assert(cleanSubtitleQuery("Cold.Storage.2026.1080p.WEBRip.x264.AAC5.1-[YTS.BZ]") == "Cold Storage 2026");
        assert(cleanSubtitleQuery("The.Last.of.Us.S01E05.720p.WEB") == "The Last of Us S01E05");
        assert(cleanSubtitleQuery("Andor - S02E03 - Harvest") == "Andor S02E03");
        assert(seriesQuery("The.Last.of.Us.S01E05.720p") == "The Last of Us");
    }

    // TMDb parsiranje imena fajla
    {
        const ParsedName a = parseMediaFilename("Andor - S02E03 - Harvest.mkv");
        assert(a.title == "Andor" && a.season == 2 && a.episode == 3);
        const ParsedName m = parseMediaFilename("The.Matrix.1999.1080p.mkv");
        assert(m.title == "The Matrix" && m.year == 1999 && m.season == 0);
        const ParsedName s = parseMediaFilename("andor.s02e01.1080p.web.mkv");
        assert(s.title == "andor" && s.season == 2 && s.episode == 1);
    }

    // OpenSubtitles hash: veličina + zbir 64-bitnih reči (nule → hash = veličina)
    {
        QFile f(tmp.path() + "/zeros.bin");
        f.open(QIODevice::WriteOnly);
        f.write(QByteArray(200000, '\0'));
        f.close();
        assert(openSubtitlesHash(f.fileName()) == "0000000000030d40");
        assert(openSubtitlesHash(tmp.path() + "/nema.mkv").isEmpty());
    }

    // gzip i zip (deflate) — titl iz arhive, ne readme
    {
        const QByteArray zip = QByteArray::fromHex(
            "504b0304140000000800e9be565d8316dc8c03000000010000000a000000726561646d652e747874ab0000504b0304140000000800e9be565dc131020e23000000350000000c0000006469722f46696c6d2e73727433e43230b00221431d030303055d5d3b05a8801148802b2aa528b12c5fa10a99e20200504b01021403140000000800e9be565d8316dc8c03000000010000000a0000000000000000000000800100000000726561646d652e747874504b01021403140000000800e9be565dc131020e23000000350000000c000000000000000000000080012b0000006469722f46696c6d2e737274504b0506000000000200020072000000780000000000");
        QString name;
        const QByteArray srt = firstSubtitleFromZip(zip, &name);
        assert(name == "Film.srt" && srt.contains("Zdravo zdravo"));
        assert(gunzip(QByteArray::fromHex("1f8b08004686da6a02ff4baf5228c92cc9010053fa091407000000")) == "gz titl");
        assert(gunzip("nije gzip").isEmpty() && firstSubtitleFromZip("nije zip", nullptr).isEmpty());
        assert(safeFileName("a/b:c?.srt") == "a_b_c_.srt");
    }

    // Gamepad: dugmad, autorepeat, D-pad hat, stik sa histerezom, triger
    {
        using L = QList<ButtonEvent>;
        GamepadDecoder g(0.5);
        g.setAxisRange(ABS_X, -32768, 32767);
        assert(g.handle(EV_KEY, BTN_SOUTH, 1) == L({{"SOUTH", true}}));
        assert(g.handle(EV_KEY, BTN_SOUTH, 2).isEmpty());            // autorepeat se ignoriše
        assert(g.handle(EV_KEY, BTN_SOUTH, 0) == L({{"SOUTH", false}}));
        assert(g.handle(EV_ABS, ABS_HAT0X, -1) == L({{"DPAD_LEFT", true}}));
        assert(g.handle(EV_ABS, ABS_HAT0X, 1) == L({{"DPAD_LEFT", false}, {"DPAD_RIGHT", true}}));
        assert(g.handle(EV_ABS, ABS_X, 30000) == L({{"LS_RIGHT", true}}));
        assert(g.handle(EV_ABS, ABS_X, 15000).isEmpty());              // 0.46 > 0.375 → još drži (histereza)
        assert(g.handle(EV_ABS, ABS_X, 5000) == L({{"LS_RIGHT", false}}));
        assert(g.handle(EV_ABS, ABS_Z, 200) == L({{"LT", true}}));       // triger 0..255 podrazumevano
        assert(g.releaseAll().size() == 2);                             // DPAD_RIGHT + LT
        assert(GamepadDecoder::defaultMapping()["SOUTH"] == "play_pause");
    }

    // YouTube: yt-dlp JSON linije, URL prepoznavanje, formatiranje
    {
        const QList<YtResult> r = parseYtDlpLines(
            "{\"id\":\"abc\",\"title\":\"Pesma\",\"channel\":\"Kanal\",\"duration\":225,\"view_count\":1234567}\n"
            "nije json\n"
            "{\"id\":\"xyz\",\"url\":\"xyz\",\"title\":\"Uzivo\",\"live_status\":\"is_live\"}\n");
        assert(r.size() == 2 && r[0].url == "https://www.youtube.com/watch?v=abc" && r[0].channel == "Kanal");
        assert(r[1].url == "https://www.youtube.com/watch?v=xyz" && r[1].isLive);
        assert(formatYtDuration(225) == "3:45" && formatYtDuration(3723) == "1:02:03" && formatYtDuration(0) == "LIVE");
        assert(formatViews(1234567) == "1.2M" && formatViews(45600) == "46K" && formatViews(12) == "12");
        assert(isYouTubeUrl("https://youtu.be/abc") && isYouTubeUrl("https://www.youtube.com/playlist?list=PL1"));
        assert(!isYouTubeUrl("https://example.com/video.mp4"));
    }

    // Medijska biblioteka: skeniranje, serije, istorija, odgledano, čuvanje
    {
        QDir(tmp.path()).mkpath("lib/Serija");
        for (const char *f : {"lib/Film.2008.1080p.BluRay.x264.mkv", "lib/Serija/Andor.S02E03.720p.mkv", "lib/pesma.mp3", "lib/beleska.txt"}) {
            QFile x(tmp.path() + "/" + f);
            x.open(QIODevice::WriteOnly);
        }
        const QString db = tmp.path() + "/plugins/media_library.json";
        MediaLibrary lib(db);
        assert(lib.scan({tmp.path() + "/lib"}) == 3 && lib.scan({}) == 0);
        const QString film = tmp.path() + "/lib/Film.2008.1080p.BluRay.x264.mkv";
        assert(lib.item(film)["title"].toString() == "Film 2008");
        const auto series = lib.items(MediaLibrary::Series);
        assert(series.size() == 1 && series[0]["series_name"].toString() == "Andor" && series[0]["episode"].toInt() == 3);
        assert(lib.items(MediaLibrary::Music).size() == 1 && lib.items(MediaLibrary::Movies).size() == 1);
        lib.recordPlay(film);
        lib.updatePosition(film, 95, 100);
        assert(lib.toggleFavorite(film));
        lib.recordPlay("https://example.com/x.mp4");   // URL ne ulazi u biblioteku
        lib.saveIfDirty();
        MediaLibrary again(db);
        assert(again.count() == 3 && again.item(film)["watched"].toBool() && again.item(film)["play_count"].toInt() == 1);
        assert(again.items(MediaLibrary::Recent).size() == 1 && again.items(MediaLibrary::Favorites).size() == 1);
        assert(again.items(MediaLibrary::All, "andor").size() == 1);
    }

    std::puts("test_core OK");
    return 0;
}
