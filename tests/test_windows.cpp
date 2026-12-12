#include "frameless.h"
#include "titlebar.h"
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
};
QTEST_MAIN(WindowTest)
#include "test_windows.moc"
