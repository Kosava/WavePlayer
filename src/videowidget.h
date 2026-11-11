#pragma once
// Widget u koji mpv renderuje (wid=). mpv ugrađuje svoj X11 prozor; sa
// input-cursor=no X šalje klikove nama, a MouseOverlay ih hvata.

#include <QFrame>

class WelcomeWidget;

class MouseOverlay : public QWidget {
    Q_OBJECT
public:
    explicit MouseOverlay(QWidget *parent);
signals:
    void doubleClicked();
    void rightClicked(const QPoint &pos);
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
};

class VideoWidget : public QFrame {
    Q_OBJECT
public:
    explicit VideoWidget(QWidget *parent = nullptr);
    WelcomeWidget *welcome() const { return m_welcome; }
    qint64 windowId() { return qint64(winId()); }
    void showDropZone();
    void hideDropZone();

signals:
    void fileDropped(const QString &path);   // titl ili medij — MainWindow::loadFile razlikuje
    void doubleClicked();
    void rightClicked(const QPoint &pos);

protected:
    void resizeEvent(QResizeEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    WelcomeWidget *m_welcome;
    MouseOverlay *m_mouse;
};
