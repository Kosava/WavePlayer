#pragma once
// Wayland koristi MpvSurface, X11 koristi mpv wid. MouseOverlay prima klikove.

#include <QFrame>

class WelcomeWidget;
class MpvSurface;
struct mpv_handle;

class MouseOverlay : public QWidget {
    Q_OBJECT
public:
    explicit MouseOverlay(QWidget *parent);
signals:
    void doubleClicked();
    void rightClicked(const QPoint &pos);
    void moved();
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
};

class VideoWidget : public QFrame {
    Q_OBJECT
public:
    explicit VideoWidget(QWidget *parent = nullptr);
    WelcomeWidget *welcome() const { return m_welcome; }
    MouseOverlay *mouseArea() const { return m_mouse; }
    qint64 windowId() { return qint64(winId()); }
    void attachRenderer(mpv_handle *handle);
    void detachRenderer();
    void showDropZone();
    void hideDropZone();

signals:
    void fileDropped(const QString &path);   // titl ili medij — MainWindow::loadFile razlikuje
    void doubleClicked();
    void rightClicked(const QPoint &pos);
    void mouseMoved();   // za auto-hide kontrola i kursora

protected:
    void resizeEvent(QResizeEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    WelcomeWidget *m_welcome;
    MouseOverlay *m_mouse;
    MpvSurface *m_surface = nullptr;
};
