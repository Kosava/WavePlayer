// Mali self-check za Config i ResumeStore (ctest).
#undef NDEBUG
#include "config.h"
#include "gamepaddecoder.h"
#include "medialibrary.h"
#include "mediautil.h"
#include "playerlogic.h"
#include "youtube.h"
#include "resumestore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cassert>
#include <cstdio>
#include <QtEndian>
#include <linux/input.h>
#include <zlib.h>

static QByteArray gzipped(const QByteArray &in)
{
    QByteArray out(int(compressBound(in.size())) + 64, '\0');
    z_stream zs{};
    deflateInit2(&zs, 9, Z_DEFLATED, 15 + 16, 9, Z_DEFAULT_STRATEGY);
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    zs.avail_in = uInt(in.size());
    zs.next_out = reinterpret_cast<Bytef *>(out.data());
    zs.avail_out = uInt(out.size());
    deflate(&zs, Z_FINISH);
    out.resize(qsizetype(zs.total_out));
    deflateEnd(&zs);
    return out;
}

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

    // Concurrent snapshots must preserve unrelated changes and explicit removals.
    {
        const auto db = tmp.filePath("concurrent.json");
        ResumeStore a(db), b(db);
        a.update("/a",120,1000);
        a.setSubtitle("/a",{{"kind","off"}});
        a.flush(true);
        b.update("/b",150,1000);
        b.setSubtitle("/b",{{"kind","off"}});
        b.flush(true);
        ResumeStore both(db);
        assert(both.get("/a") && both.get("/b"));
        assert(!both.subtitle("/a").isEmpty() && !both.subtitle("/b").isEmpty());
        a.remove("/a");
        a.flush(true);
        b.update("/b",170,1000);
        b.flush(true);
        assert(!ResumeStore(db).get("/a") && ResumeStore(db).get("/b")->first == 170);
        const QString stream = "https://example.invalid/movie?token=TEST_SECRET";
        a.update(stream,80,1000);
        a.flush(true);
        assert(ResumeStore(db).get(stream));
        Config x,y;
        x.set("audio.volume",21);
        x.addRecentFile("/newA");
        x.save();
        y.set("audio.muted",true);
        y.addRecentFile("/newB");
        y.addRecentFile(stream);
        y.save();
        Config merged;
        assert(merged.get("audio.volume").toInt()==21 && merged.get("audio.muted").toBool());
        assert(merged.recentFiles().contains("/newA") && merged.recentFiles().contains("/newB"));
        for (const auto &file : {db,x.path()}) {
            QFile f(file);
            assert(f.open(QIODevice::ReadOnly) && !f.readAll().contains("TEST_SECRET"));
            assert(!(f.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        }
        const auto library = tmp.filePath("shared-library.json");
        MediaLibrary one(library), two(library);
        one.recordPlay("/a.mkv");
        two.recordPlay("/b.mkv");
        one.save();
        two.save();
        assert(MediaLibrary(library).count()==2);
    }
    {
        assert(cleanSubtitleQuery("Web of Lies")=="Web of Lies");
        assert(cleanSubtitleQuery("Anime.S01E123.1080p")=="Anime S01E123");
        const auto archive = QByteArray::fromBase64("UEsDBBQAAAAAAIK8jF0DSyX0BAAAAAQAAAAPAAAAQS5TMDFFMTIuc3Iuc3J0MTJzclBLAwQUAAAAAACCvIxddd7slAUAAAAFAAAAEAAAAEEuUzAxRTEyMy5lbi5zcnQxMjNlblBLAwQUAAAAAACCvIxd7Td1nAUAAAAFAAAAEAAAAEEuUzAxRTEyMy5zci5zcnQxMjNzclBLAQIUAxQAAAAAAIK8jF0DSyX0BAAAAAQAAAAPAAAAAAAAAAAAAACAAQAAAABBLlMwMUUxMi5zci5zcnRQSwECFAMUAAAAAACCvIxddd7slAUAAAAFAAAAEAAAAAAAAAAAAAAAgAExAAAAQS5TMDFFMTIzLmVuLnNydFBLAQIUAxQAAAAAAIK8jF3tN3WcBQAAAAUAAAAQAAAAAAAAAAAAAACAAWQAAABBLlMwMUUxMjMuc3Iuc3J0UEsFBgAAAAADAAMAuQAAAJcAAAAAAA==");
        assert(firstSubtitleFromZip(archive,nullptr,"A.S01E123.mkv","sr")=="123sr");
        assert(firstSubtitleFromZip(archive,nullptr,"A.S01E125.mkv","sr").isEmpty());
        assert(firstSubtitleFromZip(archive,nullptr,"","",[](const QStringList &){return 1;})=="123en");
    }

    // Oštećen profil: ostaje sačuvan sa strane, a podešavanja se i dalje pamte
    for (const QByteArray &broken : {QByteArray("{\"ui\": {\"theme\": "), QByteArray()}) {
        QTemporaryDir dir;
        const QString path = dir.filePath("config.json");
        QFile f(path);
        assert(f.open(QIODevice::WriteOnly) && f.write(broken) == broken.size());
        f.close();
        Config c(path);
        c.set("audio.volume", 33);
        assert(c.save() && Config(path).get("audio.volume").toInt() == 33);
        const auto backups = QDir(dir.path()).entryList({"config.json.corrupt-*"}, QDir::Files);
        assert(backups.size() == 1);
        QFile saved(dir.filePath(backups.first()));
        assert(saved.open(QIODevice::ReadOnly) && saved.readAll() == broken);
        // Fajl oštećen tokom rada: ne gubi se ono što je već učitano
        assert(f.open(QIODevice::WriteOnly) && f.write("x") == 1);
        f.close();
        c.set("audio.muted", true);
        assert(c.save() && Config(path).get("audio.volume").toInt() == 33);
    }

    // Privezak se čita tek kad zatreba, a posle neuspeha se ne pita ponovo
    {
        QTemporaryDir dir;
        const QString log = dir.filePath("log"), program = dir.filePath("secret-tool"), path = dir.filePath("config.json");
        auto write = [](const QString &file, const QByteArray &text) {
            QFile f(file);
            assert(f.open(QIODevice::WriteOnly) && f.write(text) == text.size());
        };
        auto calls = [&] {
            QFile f(log);
            return f.open(QIODevice::ReadOnly) ? int(f.readAll().count('\n')) : 0;
        };
        auto tool = [&](const QByteArray &body) {
            write(program, "#!/bin/sh\necho \"$1 $5\" >> '" + log.toUtf8() + "'\n" + body);
            QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QFile::remove(log);
        };
        const QString original = Config::secretProgram;
        Config::secretProgram = program;
        const QByteArray profile = R"({"plugins":{"tmdb":{"api_key":{"keyring":"id-1"}},"subtitle_search":{"api_key":{"keyring":"id-2"}}}})";
        const QString tmdb = "plugins.tmdb.api_key", os = "plugins.subtitle_search.api_key";

        write(path, profile);
        tool("echo tajna-$5\n");
        {
            Config c(path);
            c.set("audio.volume", 12);
            assert(c.save() && calls() == 0);
            assert(c.get(tmdb).toString() == "tajna-id-1" && c.get(tmdb).toString() == "tajna-id-1" && calls() == 1);
            assert(c.save() && calls() == 1);
        }
        assert(Config(path).get(os).toString() == "tajna-id-2");   // reference su preživele upis

        tool("echo 'privezak je zaključan' >&2\nexit 1\n");
        {
            Config c(path);
            assert(c.get(tmdb).toString().isEmpty() && c.get(os).toString().isEmpty() && calls() == 1);
            assert(c.save() && calls() == 1);
        }
        tool("exit 1\n");   // jedna obrisana stavka ne sprečava čitanje drugih
        {
            Config c(path);
            assert(c.get(tmdb).toString().isEmpty() && c.get(os).toString().isEmpty() && calls() == 2);
        }
        tool("echo tajna-$5\n");
        assert(Config(path).get(tmdb).toString() == "tajna-id-1");
        QFile f(path);
        assert(f.open(QIODevice::ReadOnly) && !f.readAll().contains("tajna"));
        Config::secretProgram = original;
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
        assert(f.open(QIODevice::WriteOnly));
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
        assert(safeFileName("Film.mkv") == "Film.mkv.srt" && safeFileName(".bashrc") == "bashrc.srt");
        assert(safeFileName("../x.ass") == "_x.ass" && safeFileName("...") == "subtitle.srt");
        for (const QString &part : {QString("Ж"), QString("🎬"), QString("a🎬")}) {
            const QString name = safeFileName(part.repeated(200) + ".ass");
            assert(name.toUtf8().size() <= 230 && name.toUtf8().size() > 220 && name.endsWith(".ass"));
            assert(QString::fromUtf8(name.toUtf8()) == name);   // emodži nije presečen
        }
        // Neispravna arhiva sa servera: ofseti van fajla ne smeju da obore plejer
        {
            QByteArray cd(46, '\0'), eocd(22, '\0');
            qToLittleEndian<quint32>(0x02014b50, cd.data());
            qToLittleEndian<quint16>(5, cd.data() + 28);
            qToLittleEndian<quint32>(0xFFFFFFF0u, cd.data() + 42);   // lokalni ofset ~4 GB
            qToLittleEndian<quint32>(0x06054b50, eocd.data());
            qToLittleEndian<quint16>(1, eocd.data() + 10);
            assert(firstSubtitleFromZip(cd + "a.srt" + eocd, nullptr).isEmpty());
            qToLittleEndian<quint16>(60000, cd.data() + 28);          // ime duže od arhive
            assert(firstSubtitleFromZip(cd + eocd, nullptr).isEmpty());
        }
        // gzip "bomba" (~10 KB → 30 MB) se odbija umesto da pojede memoriju
        {
            QByteArray bomb = gzipped(QByteArray(30 * 1024 * 1024, 'a'));
            assert(bomb.size() < 100000 && gunzip(bomb).isEmpty());
            assert(gunzip(gzipped("mali titl")) == "mali titl");
        }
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
            assert(x.open(QIODevice::WriteOnly));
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

    // ── playerlogic: sledeća stavka (playback.shuffle, loop_mode) ──
    assert(nextPlaylistIndex(0, 3, false, false, 0) == 1);
    assert(nextPlaylistIndex(2, 3, false, false, 0) == -1);   // kraj bez ponavljanja
    assert(nextPlaylistIndex(2, 3, true, false, 0) == 0);     // "Ponovi playlist"
    assert(nextPlaylistIndex(-1, 3, false, false, 0) == 0);   // fajl van playliste → prva
    assert(nextPlaylistIndex(0, 0, true, true, 5) == -1);
    assert(nextPlaylistIndex(0, 1, false, true, 7) == -1);    // shuffle sa jednom stavkom = kraj
    for (quint32 r = 0; r < 50; ++r) {
        const int i = nextPlaylistIndex(2, 5, false, true, r);
        assert(i >= 0 && i < 5 && i != 2);                    // nikad ista, uvek u opsegu
        const int j = nextPlaylistIndex(-1, 5, false, true, r);
        assert(j >= 0 && j < 5);
    }
    // ── playerlogic: engine.vo ──
    assert(mpvVideoOutput("gpu") == "gpu,x11");
    assert(mpvVideoOutput("gpu-next") == "gpu-next,x11");
    assert(mpvVideoOutput("x11") == "x11");
    assert(mpvVideoOutput("wayland") == "gpu,x11");   // wayland ne radi sa wid=
    assert(mpvVideoOutput("") == "gpu,x11");
    // ── playerlogic: sekundarni titl po jeziku ──
    const QList<QPair<int, QString>> tracks = {{1, "eng"}, {2, "srp"}, {3, "sr-Latn"}, {4, ""}};
    assert(pickTrackByLang(tracks, "en", -1) == 1);
    assert(pickTrackByLang(tracks, "sr", -1) == 2);
    assert(pickTrackByLang(tracks, "sr", 2) == 3);    // primarni se preskače
    assert(pickTrackByLang(tracks, "de", -1) == -1);
    assert(pickTrackByLang(tracks, "", -1) == -1);

    std::puts("test_core OK");
    return 0;
}
