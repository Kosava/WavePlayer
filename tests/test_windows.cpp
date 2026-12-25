#include "frameless.h"
#include "titlebar.h"
#include "themes.h"
#include "welcomewidget.h"
#include <QLabel>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtTest>

class WindowTest : public QObject {
    Q_OBJECT
private slots:
    void gestures()
    {
        QWidget window(nullptr, Qt::FramelessWindowHint);
        window.setMinimumSize(320, 200);
        window.resize(700, 420);
        window.move(100, 100);
        TitleBar title(&window);
        title.resize(700, TitleBar::TITLE_HEIGHT);
        Frameless::install(&window, &title, true);
        window.show();
        QTRY_VERIFY(window.isVisible());

        const QPoint start(240, 20);
        const QPoint origin = window.pos();
        QTest::mousePress(&title, Qt::LeftButton, {}, start);
        QTest::mouseMove(&title, start + QPoint(1, 0));
        QCOMPARE(window.pos(), origin);
        QTest::mouseMove(&title, start + QPoint(40, 0));
        QTest::mouseRelease(&title, Qt::LeftButton, {}, start);
        QCOMPARE(window.pos(), origin + QPoint(40, 0));

        QWidget *border = window.childAt(699, 419);
        QVERIFY(border && border != &title);
        QCOMPARE(window.childAt(1, 1), border);
        QVERIFY(window.childAt(200, 200) != border);
        QTest::mousePress(border, Qt::LeftButton, {}, QPoint(699, 419));
        QTest::mouseMove(border, QPoint(659, 399));
        QTest::mouseRelease(border, Qt::LeftButton, {}, QPoint(659, 399));
        QCOMPARE(window.size(), QSize(660, 400));

        QTest::mouseDClick(&title, Qt::LeftButton, {}, start);
        QTRY_VERIFY(window.isMaximized());
        QVERIFY(!border->isVisible());
        QTest::mouseDClick(&title, Qt::LeftButton, {}, start);
        QTRY_VERIFY(!window.isMaximized());
        QVERIFY(border->isVisible());
    }

    // Glavni prozor je providan, pa početni ekran mora sam da nacrta pozadinu.
    void welcomeIsOpaque()
    {
        QWidget window(nullptr, Qt::FramelessWindowHint);
        window.setAttribute(Qt::WA_TranslucentBackground);
        window.setStyleSheet(getStylesheet("cyber_teal"));
        window.resize(900, 700);
        WelcomeWidget welcome(&window);
        welcome.resize(window.size());
        window.show();
        QTRY_VERIFY(window.isVisible());
        QImage frame(window.size(), QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        window.render(&frame, {}, {}, QWidget::DrawChildren);
        for (const QPoint &p : {QPoint(10, 10), QPoint(450, 20), QPoint(890, 690)})
            QCOMPARE(frame.pixelColor(p), parseColor(getTheme("cyber_teal")["bg_primary"]));
    }

    void recentFiles()
    {
        QTemporaryDir dir;
        const QString name = "Film.sa.veoma.dugackim.imenom.koje.ne.staje.u.red.2025.1080p.WEBRip.x264.AAC5.1-[GRUPA].mkv";
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
        file.close();
        QWidget window;
        window.setStyleSheet(getStylesheet("cyber_teal"));
        auto *layout = new QVBoxLayout(&window);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *welcome = new WelcomeWidget;
        layout->addWidget(welcome);
        window.resize(800, 800);
        // Stara putanja istog filma se izostavlja, a nepoznat nedostupan fajl ostaje.
        welcome->setRecentFiles({"/nema/" + name, file.fileName(), "/disk/Drugi.mkv"}, {});
        window.show();
        QTRY_VERIFY(window.isVisible());
        const auto names = welcome->findChildren<QLabel *>("recentName");
        QCOMPARE(names.size(), 2);
        QCOMPARE(names[0]->text(), name);
        QCOMPARE(names[1]->text(), QString("Drugi.mkv"));
        const auto meta = welcome->findChildren<QLabel *>("recentMeta");
        QVERIFY(!meta[0]->text().contains("nije dostupan") && meta[1]->text().contains("nije dostupan"));
        QTRY_VERIFY(names[0]->width() > 500);
        QVERIFY(names[0]->mapTo(&window, QPoint(names[0]->width(), 0)).x() < window.width());
        // Redovi zadržavaju punu visinu i ne preklapaju se.
        QTRY_VERIFY(names[1]->mapTo(&window, QPoint()).y() - names[0]->mapTo(&window, QPoint()).y() >= 52);
        // Ista imena u drugim folderima nisu isti fajl.
        for (const QString &same : {QString("01.mkv"), QString("S01E01.mkv"), QString("Epizoda.mkv")}) {
            QFile other(dir.filePath(same));
            QVERIFY(other.open(QIODevice::WriteOnly));
            const QString missing = "/disk/" + same;
            welcome->setRecentFiles({missing, other.fileName()}, {{missing, {60, 1200}}, {other.fileName(), {60, 1500}}});
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);   // prethodni redovi
            QCOMPARE(welcome->findChildren<ClickableFrame *>("recentItem").size(), 2);
        }
        if (qEnvironmentVariableIsSet("WAVE_WELCOME_FRAME"))
            window.grab().save(qEnvironmentVariable("WAVE_WELCOME_FRAME"));
    }
};
QTEST_MAIN(WindowTest)
#include "test_windows.moc"
