#include "config.h"
#include "subtitledialog.h"
#include "subtitlesearch.h"
#include "themes.h"
#include <QCheckBox>
#include <QMenu>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTreeWidget>
#include <QUrlQuery>
#include <QtTest>
#include <cmath>

class FixtureSearch : public SubtitleSearch
{
  public:
    using SubtitleSearch::SubtitleSearch;
    QList<QUrl> requests;
    QList<Done> callbacks;
    void send(const QUrl &url, const Headers &, const QByteArray &, const QByteArray &, Done done, int) override
    {
        requests << url;
        callbacks << done;
    }
    void respond(int i, QByteArray body, int status = 200)
    {
        auto f = callbacks[i];
        f(status, body);
    }
};

class SubtitleTest : public QObject
{
    Q_OBJECT
  private slots:
    void titlovi()
    {
        auto c = Config::defaultsOnly();
        c.set("plugins.subtitle_search.providers.podnapisi", false);
        c.set("plugins.subtitle_search.providers.titlovi", true);
        c.set("plugins.subtitle_search.titlovi_username", "test+mail");
        c.set("plugins.subtitle_search.titlovi_password", "a+b&c%23 ");
        FixtureSearch search(c);
        QSignalSpy result(&search, &SubtitleSearch::searchFinished);
        search.search("Test.Movie.2022.1080p.WEBRip.x264.AAC5.1-[YTS.BZ]", {"sr", "hr"}, {});
        QCOMPARE(search.requests.size(), 1);
        QVERIFY(search.requests.first().toEncoded().contains("a%2Bb%26c%2523%20"));
        search.respond(0, R"({"UserId":"32","Token":"abc+123"})");
        QCOMPARE(search.requests.size(), 2);
        const auto url = search.requests.last();
        const QUrlQuery q(url);
        QCOMPARE(q.queryItemValue("query"), "Test Movie");
        QCOMPARE(q.queryItemValue("lang", QUrl::FullyDecoded), "Srpski|Hrvatski");
        QCOMPARE(q.queryItemValue("userid"), "32");
        QVERIFY(url.toEncoded().contains("abc%2B123"));
        search.respond(1, R"({"PagesAvailable":2,"SubtitleResults":[]})");
        QCOMPARE(QUrlQuery(search.requests.last()).queryItemValue("pg"), "2");
        search.respond(
            2,
            R"({"SubtitleResults":[{"Id":42,"Title":"Test Movie","Lang":"Srpski","Link":"/test.zip"}]})");
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.last().first().value<SubtitleResults>().size(), 1);
        search.search("Test.Show.S02E04", {"sr"}, {});
        const QUrlQuery series(search.requests.last());
        QCOMPARE(series.queryItemValue("query"), "Test Show");
        QCOMPARE(series.queryItemValue("season"), "2");
        search.respond(
            3,
            R"({"SubtitleResults":[{"Id":1,"Title":"Test Show","Season":2,"Episode":3,"Lang":"Srpski"},{"Id":2,"Title":"Test Show","Season":2,"Episode":4,"Lang":"Srpski"}]})");
        QCOMPARE(result.last().first().value<SubtitleResults>().size(), 1);
        search.resetSession();
        search.search("Test", {"sr"}, {});
        search.respond(4, R"({"Message":"Invalid"})");
        QVERIFY(search.errors().join(' ').contains("prijava"));
    }
    void changingLanguageRefreshesResults()
    {
        QTemporaryDir folder;
        for (const QString name : {"Movie.mkv","Movie.hr.srt","Movie.sr.srt"}) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        auto config = Config::defaultsOnly();
        config.set("plugins.subtitle_search.providers.podnapisi",false);
        SubtitleSearchDialog dialog(config,folder.filePath("Movie.mkv"));
        auto *tree = dialog.findChild<QTreeWidget *>();
        auto *menu = dialog.findChild<QMenu *>("subtitleLanguages");
        QVERIFY(tree && menu);
        QCOMPARE(tree->topLevelItemCount(),1);
        menu->popup(QPoint(5,5));
        for (auto *box : menu->findChildren<QCheckBox *>())
            if (box->text()=="Hrvatski") box->click();
        menu->hide();
        QTRY_COMPARE(tree->topLevelItemCount(),2);
    }
    void interruptedDownloads()
    {
        // Prevelik i prekinut odgovor imaju HTTP 200, ali titl ne sme da se sačuva.
        const QByteArray titl = "1\n00:00:01,000 --> 00:00:02,000\nZdravo\n";
        const QByteArray ok = "HTTP/1.1 200 OK\r\nConnection: close\r\n";
        const QList<QPair<QByteArray, bool>> replies{
            {ok + "\r\n" + titl, true},
            {ok + "Content-Length: 99999999999\r\n\r\n" + titl, false},
            {ok + "\r\n" + QByteArray(21 * 1024 * 1024, 'x'), false},
            {ok + "Content-Length: 5000\r\n\r\n" + titl, false},
        };
        for (const auto &[reply, good] : replies) {
            QTcpServer server;
            QVERIFY(server.listen(QHostAddress::LocalHost));
            connect(&server, &QTcpServer::newConnection, &server, [&server, reply = reply] {
                auto *socket = server.nextPendingConnection();
                connect(socket, &QTcpSocket::readyRead, socket, [socket, reply] {
                    socket->readAll();
                    socket->write(reply);
                    socket->disconnectFromHost();
                });
            });
            QTemporaryDir dir;
            auto config = Config::defaultsOnly();
            SubtitleSearch search(config);
            QSignalSpy finished(&search, &SubtitleSearch::downloadFinished);
            SubtitleResult r;
            r.provider = "Podnapisi";
            r.filename = "Film.srt";
            r.downloadUrl = QString("http://127.0.0.1:%1/x").arg(server.serverPort());
            search.download(r, dir.path());
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
            QCOMPARE(finished.first().first().toBool(), good);
            QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), good ? 1 : 0);
        }
    }
    void menuThemes()
    {
        auto c = Config::defaultsOnly();
        c.set("plugins.subtitle_search.providers.podnapisi", false);
        QVERIFY(!themeList().isEmpty());
        for (const auto &theme : themeList()) {
            c.set("ui.theme", theme.key);
            QWidget parent;
            parent.setStyleSheet(getStylesheet(theme.key));
            SubtitleSearchDialog dialog(c, "Movie.mkv", &parent);
            auto *menu = dialog.findChild<QMenu *>("subtitleLanguages");
            QVERIFY(menu);
            menu->popup(QPoint(5, 5));
            QApplication::processEvents();
            auto boxes = menu->findChildren<QCheckBox *>("subtitleLanguage");
            QCOMPARE(boxes.size(), SubtitleSearch::languages().size());
            for (int i : {0, 1}) {
                auto *box = boxes.at(i);
                const auto pixels = box->grab().toImage().convertToFormat(QImage::Format_RGB32);
                QVERIFY(!pixels.isNull());
                const auto bg = pixels.pixelColor(pixels.width() - 4, pixels.height() / 2);
                auto lum = [](QColor c) {
                    auto f = [](double x) { return x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4); };
                    return .05 + .2126 * f(c.redF()) + .7152 * f(c.greenF()) + .0722 * f(c.blueF());
                };
                double best = 1;
                for (int y = 0; y < pixels.height(); ++y)
                    for (int x = 40; x < pixels.width() - 4; ++x) {
                        double ratio = lum(pixels.pixelColor(x, y)) / lum(bg);
                        best = qMax(best, qMax(ratio, 1. / ratio));
                    }
                QVERIFY2(best >= 4.5, qPrintable(theme.key + " contrast=" + QString::number(best)));
            }
            if (qEnvironmentVariableIsSet("WAVE_MENU") && (theme.key == "ocean_foam" || theme.key == "rose_gold"))
                menu->grab().save(qEnvironmentVariable("WAVE_MENU") + "/" + theme.key + ".png");
            menu->hide();
        }
    }
    void episode()
    {
        auto c = Config::defaultsOnly();
        FixtureSearch search(c);
        QSignalSpy finished(&search, &SubtitleSearch::searchFinished);
        QSignalSpy partial(&search, &SubtitleSearch::partialResults);
        search.search("Film.S02E03.1080p", {"sr"}, {});
        QCOMPARE(search.requests.size(), 2);
        auto q = QUrlQuery(search.requests.first());
        QCOMPARE(q.queryItemValue("language"), "sr-Latn");
        QCOMPARE(q.queryItemValue("seasons"), "2");
        QCOMPARE(q.queryItemValue("episodes"), "3");
        QCOMPARE(q.queryItemValue("keywords"), "Film");
        QByteArray json = R"({"data":[{"id":"abc","language":"sr-Latn","releases":["Film.S02E03"]}]})";
        search.respond(0, json);
        QCOMPARE(partial.size(), 1);
        search.respond(1, json);
        QCOMPARE(finished.size(), 1);
        const auto results = finished.first().first().value<SubtitleResults>();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().language, "sr");
        QTemporaryDir dir;
        QSignalSpy download(&search, &SubtitleSearch::downloadFinished);
        search.download(results.first(), dir.path());
        search.respond(2, "1\n00:00:00,000 --> 00:00:02,000\nTest\n");
        QVERIFY(download.first().first().toBool());
        QVERIFY(QFile::exists(download.first().at(1).toString()));
        search.download(results.first(), dir.path());
        search.respond(3, "<html>login</html>");
        QCOMPARE(download.size(), 2);
        QVERIFY(!download.last().first().toBool());
    }
    void fallback()
    {
        auto c = Config::defaultsOnly();
        FixtureSearch search(c);
        search.search("Film.2010.1080p", {"hr"}, {});
        search.respond(0, R"({"data":[]})");
        QCOMPARE(search.requests.size(), 2);
        QVERIFY(!QUrlQuery(search.requests.last()).hasQueryItem("year"));
        search.respond(1, "<html>oops</html>");
        QVERIFY(!search.errors().isEmpty());
    }
    void local()
    {
        auto c = Config::defaultsOnly();
        c.set("plugins.subtitle_search.providers.podnapisi", false);
        FixtureSearch search(c);
        QTemporaryDir dir;
        for (QString name : {"Film.mkv", "Film.sr.srt", "Film.en.srt", "Film2.srt"}) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        QSignalSpy finished(&search, &SubtitleSearch::searchFinished);
        search.search("Film", {"sr"}, dir.filePath("Film.mkv"));
        QCOMPARE(finished.size(), 1);
        auto results = finished.first().first().value<SubtitleResults>();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().localPath, dir.filePath("Film.sr.srt"));
    }
};
QTEST_MAIN(SubtitleTest)
#include "test_subtitles.moc"
