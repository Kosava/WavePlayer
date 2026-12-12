#include "frameless.h"
#include <QApplication>
#include <QMouseEvent>
#include <QWidget>
#include <QWindow>

bool Frameless::wayland()
{
    return QGuiApplication::platformName().startsWith("wayland");
}

namespace {
class Drag final : public QObject {
    QWidget *window;
    QPoint press, offset;
    bool pending = false, manual = false;
public:
    Drag(QWidget *w, QWidget *area) : QObject(area), window(w)
    {
        area->installEventFilter(this);
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto *e = static_cast<QMouseEvent *>(event);
            pending = e->button() == Qt::LeftButton;
            manual = false;
            press = e->position().toPoint();
            if (!Frameless::wayland())
                offset = e->globalPosition().toPoint() - window->frameGeometry().topLeft();
            return pending;
        }
        case QEvent::MouseMove: {
            auto *e = static_cast<QMouseEvent *>(event);
            if (!(e->buttons() & Qt::LeftButton)) {
                pending = manual = false;
                break;
            }
            if (pending) {
                if ((e->position().toPoint() - press).manhattanLength() < QApplication::startDragDistance())
                    return true;
                pending = false;
                auto *handle = window->windowHandle();
                if ((handle && handle->startSystemMove()) || Frameless::wayland())
                    return true;
                manual = true;
                if (window->isMaximized()) {
                    window->showNormal();
                    offset = QPoint(window->width() / 2, 20);
                }
            }
            if (manual) {
                window->move(e->globalPosition().toPoint() - offset);
                return true;
            }
            break;
        }
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease:
        case QEvent::UngrabMouse:
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            pending = manual = false;
            break;
        default: break;
        }
        return false;
    }
};

// A narrow input region leaves child controls and their cursors untouched.
class Border final : public QWidget {
    QWidget *target;
    Qt::Edges manual;
    QPoint origin;
    QRect initial;
    static constexpr int margin = 6;

    Qt::Edges edges(QPoint p) const
    {
        Qt::Edges result;
        if (p.x() < margin) result |= Qt::LeftEdge;
        if (p.x() >= width() - margin) result |= Qt::RightEdge;
        if (p.y() < margin) result |= Qt::TopEdge;
        if (p.y() >= height() - margin) result |= Qt::BottomEdge;
        return result;
    }
    void refresh()
    {
        setGeometry(target->rect());
        setMask(QRegion(rect()) - rect().adjusted(margin, margin, -margin, -margin));
        setVisible(!target->isMaximized() && !target->isFullScreen());
        raise();
    }
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::Resize || e->type() == QEvent::WindowStateChange || e->type() == QEvent::Show)
            refresh();
        return false;
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        manual = {};
        if (e->button() != Qt::LeftButton)
            return;
        const auto sides = edges(e->pos());
        if (!sides || target->windowHandle()->startSystemResize(sides) || Frameless::wayland())
            return;
        manual = sides;
        initial = target->geometry();
        origin = e->globalPosition().toPoint();
    }
    void mouseReleaseEvent(QMouseEvent *) override { manual = {}; }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (!(e->buttons() & Qt::LeftButton))
            manual = {};
        if (manual) {
            auto r = initial;
            const auto d = e->globalPosition().toPoint() - origin;
            const int w = target->minimumWidth(), h = target->minimumHeight();
            if (manual & Qt::LeftEdge) r.setLeft(qMin(r.left()+d.x(), r.right()-w+1));
            if (manual & Qt::TopEdge) r.setTop(qMin(r.top()+d.y(), r.bottom()-h+1));
            if (manual & Qt::RightEdge) r.setWidth(qMax(w, r.width()+d.x()));
            if (manual & Qt::BottomEdge) r.setHeight(qMax(h, r.height()+d.y()));
            target->setGeometry(r);
            return;
        }
        const auto s = edges(e->pos());
        if (!(s & (Qt::LeftEdge | Qt::RightEdge))) setCursor(Qt::SizeVerCursor);
        else if (!(s & (Qt::TopEdge | Qt::BottomEdge))) setCursor(Qt::SizeHorCursor);
        else if (s == (Qt::LeftEdge | Qt::TopEdge) || s == (Qt::RightEdge | Qt::BottomEdge))
            setCursor(Qt::SizeFDiagCursor);
        else setCursor(Qt::SizeBDiagCursor);
    }
public:
    explicit Border(QWidget *w) : QWidget(w), target(w)
    {
        setMouseTracking(true);
        w->installEventFilter(this);
        refresh();
    }
};
}

void Frameless::install(QWidget *window, QWidget *area, bool resizable)
{
    new Drag(window, area);
    if (resizable)
        new Border(window);
}
