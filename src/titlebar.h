#pragma once
// Custom title bar za frameless prozor: drag, minimize, maximize/restore, close.

#include <QFrame>

class QLabel;
class QPushButton;

class TitleBar : public QFrame {
    Q_OBJECT
public:
    static constexpr int TITLE_HEIGHT = 40;
    explicit TitleBar(QWidget *window);
    void setTitle(const QString &title);

protected:
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    void toggleMaximize();
    bool eventFilter(QObject *, QEvent *) override;
    void setMaximizedIcon(bool maximized);

    QWidget *m_window;
    QLabel *m_title;
    QPushButton *m_maxBtn;
};
