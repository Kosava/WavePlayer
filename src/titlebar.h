#pragma once
// Custom title bar za frameless prozor: drag, minimize, maximize/restore, close.

#include <QFrame>
#include <QPoint>

class QLabel;
class QPushButton;

class TitleBar : public QFrame {
    Q_OBJECT
public:
    static constexpr int TITLE_HEIGHT = 40;
    explicit TitleBar(QWidget *window);
    void setTitle(const QString &title);

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    void toggleMaximize();
    void setMaximizedIcon(bool maximized);

    QWidget *m_window;
    QLabel *m_title;
    QPushButton *m_maxBtn;
    QPoint m_dragPos;
    bool m_dragging = false;
};
