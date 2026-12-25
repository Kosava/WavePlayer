#include "cinema.h"
#include "config.h"
#include "mpvengine.h"
#include "playlistpanel.h"
#include "resumestore.h"
#include <QPushButton>
#include <QtTest>
#include <clocale>
#include <memory>
#include <mpv/render.h>

class CinemaTest : public QObject
{
    Q_OBJECT
  private slots:
    void initTestCase()
    {
        // Qt adopts the system locale before the test starts, just as in main.cpp.
        QVERIFY(std::setlocale(LC_NUMERIC, "C") != nullptr);
    }

    void closePlaylist()
    {
        PlaylistPanel panel;
        panel.setStyleSheet(getStylesheet("ocean_foam"));
        panel.setFixedWidth(200);
        panel.addPath("test.mkv");
        panel.setCurrent(0);
        connect(&panel, &PlaylistPanel::closeRequested, &panel, &QWidget::hide);
        panel.show();
        auto *button = panel.findChild<QPushButton *>("playlistClose");
        QVERIFY(button && button->isVisible());
        QVERIFY(panel.rect().contains(button->geometry()));
        QTest::mouseClick(button, Qt::LeftButton);
        QVERIFY(panel.isHidden());
        panel.show();
        QCOMPARE(panel.count(), 1);
        QCOMPARE(panel.currentIndex(), 0);
    }

    void nestedPlaylists()
    {
        QTemporaryDir dir;
        auto write = [&](const QString &name, const QByteArray &text) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(text) == text.size());
        };
        write("self.m3u", "self.m3u\n");
        QVERIFY(PlaylistPanel::parseM3u(dir.filePath("self.m3u")).isEmpty());
        write("a.m3u", "#EXTM3U\n1.mkv\nb.M3U8\n3.mkv\nhttp://example.invalid/x.m3u8\n");
        write("b.M3U8", "2.mkv\n./a.m3u\nnema.m3u\n");
        QCOMPARE(PlaylistPanel::parseM3u(dir.filePath("a.m3u")),
                 QStringList({dir.filePath("1.mkv"), dir.filePath("2.mkv"), dir.filePath("3.mkv"),
                              "http://example.invalid/x.m3u8"}));
        for (int i = 0; i < 50; ++i)
            write(QString("d%1.m3u").arg(i), QString("d%1.m3u\n%2.mkv\n").arg(i + 1).arg(i).toUtf8());
        QCOMPARE(PlaylistPanel::parseM3u(dir.filePath("d0.m3u")).size(), 17);
    }

    void mpvFrame()
    {
        MpvEngine engine;
        QVERIFY(engine.initialize(0));
        mpv_render_context *raw = nullptr;
        mpv_render_param options[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_SW)},
                                      {MPV_RENDER_PARAM_INVALID, nullptr}};
        QVERIFY(mpv_render_context_create(&raw, engine.handle(), options) >= 0);
        std::unique_ptr<mpv_render_context, decltype(&mpv_render_context_free)> ctx(raw, mpv_render_context_free);
        QSignalSpy loaded(&engine, &MpvEngine::fileLoaded);
        const char *args[] = {"loadfile", "av://lavfi:color=c=0x283f5b:s=640x360:r=24:d=6", nullptr};
        QVERIFY(mpv_command(engine.handle(), args) >= 0);
        QImage frame(1280, 720, QImage::Format_RGB32);
        int size[] = {1280, 720};
        size_t stride = frame.bytesPerLine();
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SW_SIZE, size},
                                     {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("bgr0")},
                                     {MPV_RENDER_PARAM_SW_STRIDE, &stride},
                                     {MPV_RENDER_PARAM_SW_POINTER, frame.bits()},
                                     {MPV_RENDER_PARAM_INVALID, nullptr}};
        auto render = [&] {
            mpv_render_context_update(raw);
            mpv_render_context_render(raw, params);
        };
        QTRY_VERIFY_WITH_TIMEOUT((render(), engine.videoHeight() == 360), 3000);
        QTemporaryDir folder;
        QFile srt(folder.filePath("test.sr.srt"));
        QVERIFY(srt.open(QIODevice::WriteOnly));
        srt.write("1\n00:00:00,000 --> 00:00:04,000\nI onda samo dobro zatvori\nsva vrata i prozore.\n");
        srt.close();
        auto config = Config::defaultsOnly();
        config.set("subtitles.tv_style", true);
        engine.applySubtitleConfig(&config);
        QVERIFY(engine.loadSubtitle(srt.fileName()));
        QTRY_VERIFY_WITH_TIMEOUT((render(), engine.getProp("sid").toInt() > 0), 2000);
        QCOMPARE(engine.getProp("sub-border-style"), "opaque-box");
        QCOMPARE(engine.getProp("sub-bold"), "no");
        auto hasBox = [&] {
            render();
            for (int y = 620; y < 660; ++y)
                if (frame.pixelColor(640, y).blue() < 65)
                    return true;
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(hasBox(), 2000);
        if (qEnvironmentVariableIsSet("WAVE_TV_FRAME"))
            frame.save(qEnvironmentVariable("WAVE_TV_FRAME"));
        config.set("subtitles.tv_style", false);
        engine.applySubtitleConfig(&config);
        QCOMPARE(engine.getProp("sub-border-style"), "outline-and-shadow");
        QCOMPARE(engine.getProp("sub-bold"), "yes");
        const auto choice = engine.subtitleChoice();
        QCOMPARE(choice.value("path").toString(), srt.fileName());
        const QString json = folder.filePath("resume.json");
        const QString film = folder.filePath("film.mkv");
        const QJsonObject off{{"kind", "off"}};
        {
            ResumeStore store(json);
            store.setSubtitle(film, choice);
            store.setSubtitle("other.mkv", off);
            store.update(film, 5, 7200);
            store.flush(true);
        }
        ResumeStore restored(json);
        QVERIFY(!restored.get(film));
        QCOMPARE(restored.subtitle(film), choice);
        QVERIFY(engine.restoreSubtitle(restored.subtitle("other.mkv")));
        QCOMPARE(engine.currentTrack("sub"), 0);
        QVERIFY(engine.restoreSubtitle(restored.subtitle(film)));
        QCOMPARE(engine.tracks("sub").size(), 1);
        QCOMPARE(engine.subtitleChoice(), choice);
        loaded.clear();
        QVERIFY(mpv_command(engine.handle(), args) >= 0);
        QTRY_VERIFY_WITH_TIMEOUT((render(), loaded.count() == 1), 3000);
        QCOMPARE(engine.tracks("sub").size(), 0);
        QVERIFY(engine.restoreSubtitle(restored.subtitle(film)));
        QTRY_COMPARE(engine.subtitleChoice(), choice);
        QVERIFY(!engine.restoreSubtitle({{"kind", "external"}, {"path", folder.filePath("missing.srt")}}));
        engine.setProp("sid", "no");
        Cinema bar;
        bar.theme = getTheme("rose_gold");
        bar.title = "Noćni voz";
        bar.detail = "S01   E04";
        bar.position = 2028;
        bar.duration = 5610;
        bar.volume = 65;
        bar.quality = "720p";
        auto image = bar.draw(1280, 720, 1.);
        QVERIFY(engine.cinemaOverlay(image, 720 - image.height()));
        const QPoint point = bar.zones[Cinema::Play].center().toPoint() + QPoint(0, 12);
        QTRY_VERIFY_WITH_TIMEOUT((render(), frame.pixelColor(point).red() > 175), 2500);
        if (qEnvironmentVariableIsSet("WAVE_FRAME"))
            frame.save(qEnvironmentVariable("WAVE_FRAME"));
        InfoCard card;
        card.title = bar.title;
        card.detail = bar.detail;
        card.video = "1280×720  ·  HEVC  ·  24 fps";
        card.decoder = "VAAPI";
        card.audio = "ENG  ·  AAC  ·  65%";
        card.subtitles = "Srpski";
        card.position = bar.position;
        card.duration = bar.duration;
        auto info = card.draw(bar.theme, frame.size(), 1.);
        QVERIFY(info.height() < 720 - image.height());
        QVERIFY(engine.cinemaOverlay(info, 0, 43));
        QTRY_VERIFY_WITH_TIMEOUT((render(), frame.pixelColor(120, 210).blue() < 50), 2500);
        QVERIFY(frame.pixelColor(point).red() > 175);
        if (qEnvironmentVariableIsSet("WAVE_INFO_FRAME"))
            frame.save(qEnvironmentVariable("WAVE_INFO_FRAME"));
        QVERIFY(engine.cinemaOverlay({}, 0, 43));
        QTRY_VERIFY_WITH_TIMEOUT((render(), frame.pixelColor(120, 210).blue() > 65), 2500);
        QVERIFY(frame.pixelColor(point).red() > 175);
        card.resume = true;
        auto resume = card.draw(bar.theme, frame.size(), 1.);
        QVERIFY(resume.height() < info.height());
        QVERIFY(engine.cinemaOverlay(resume, 0, 43));
        QTRY_VERIFY_WITH_TIMEOUT((render(), frame.pixelColor(120, 120).blue() < 55), 2500);
        if (qEnvironmentVariableIsSet("WAVE_RESUME_FRAME"))
            frame.save(qEnvironmentVariable("WAVE_RESUME_FRAME"));
        QVERIFY(engine.cinemaOverlay({}, 0, 43));
        QVERIFY(engine.cinemaOverlay({}, 0));
        QTRY_VERIFY_WITH_TIMEOUT((render(), frame.pixelColor(point).red() < 100), 2500);
    }
    void layout()
    {
        Cinema bar;
        bar.title = "Noćni voz";
        bar.detail = "S01   E04";
        bar.duration = 5610;
        bar.position = 2028;
        bar.quality = "4K";
        bar.volume = 65;
        for (auto size : {QSize(720, 480), QSize(1280, 720), QSize(1920, 1080), QSize(2560, 1080)}) {
            bar.theme = getTheme("rose_gold");
            auto image = bar.draw(size.width(), size.height(), 1.);
            QVERIFY(!image.isNull());
            for (auto it = bar.zones.cbegin(); it != bar.zones.cend(); ++it) {
                QVERIFY(QRectF(QPointF(), size).contains(it.value()));
                QCOMPARE(bar.hit(it.value().center()), it.key());
            }
            QCOMPARE(bar.ratio(Cinema::Timeline, -1), 0.);
            QCOMPARE(bar.ratio(Cinema::Timeline, size.width()), 1.);
            if (size.width() == 1280 && qEnvironmentVariableIsSet("WAVE_PREVIEW"))
                image.save(qEnvironmentVariable("WAVE_PREVIEW"));
            bar.theme = getTheme("abyss_blue");
            QVERIFY(bar.draw(size.width(), size.height(), 1.) != image);
        }
    }
};
QTEST_MAIN(CinemaTest)
#include "test_cinema.moc"
