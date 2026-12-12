#include "videowidget.h"
#include "mpvsurface.h"
#include "welcomewidget.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QVBoxLayout>

MouseOverlay::MouseOverlay(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
}

void MouseOverlay::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::RightButton)
        emit rightClicked(e->pos());
    e->accept();   // levi klik — ne radi ništa
}

void MouseOverlay::mouseMoveEvent(QMouseEvent *e)
{
    emit moved();
    e->accept();
}

void MouseOverlay::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        emit doubleClicked();
    e->accept();
}

VideoWidget::VideoWidget(QWidget *parent) : QFrame(parent)
{
    setObjectName("videoWidget");
    setAcceptDrops(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(320, 240);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_welcome = new WelcomeWidget(this);
    layout->addWidget(m_welcome);

    m_mouse = new MouseOverlay(this);
    connect(m_mouse, &MouseOverlay::doubleClicked, this, &VideoWidget::doubleClicked);
    connect(m_mouse, &MouseOverlay::rightClicked, this, &VideoWidget::rightClicked);
    connect(m_mouse, &MouseOverlay::moved, this, &VideoWidget::mouseMoved);
    showDropZone();
}

void VideoWidget::attachRenderer(mpv_handle *handle)
{
    m_surface = new MpvSurface(handle, this);
}

void VideoWidget::detachRenderer()
{
    delete m_surface;
    m_surface = nullptr;
}

void VideoWidget::showDropZone()
{
    m_welcome->setVisible(true);
    m_mouse->setVisible(false);   // ne blokiraj welcome klikove
}

void VideoWidget::hideDropZone()
{
    m_welcome->setVisible(false);
    m_mouse->setVisible(true);
    m_mouse->raise();
}

void VideoWidget::resizeEvent(QResizeEvent *e)
{
    QFrame::resizeEvent(e);
    if (m_surface) m_surface->setGeometry(rect());
    m_mouse->setGeometry(rect());
}

void VideoWidget::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
    else
        e->ignore();
}

void VideoWidget::dropEvent(QDropEvent *e)
{
    const auto urls = e->mimeData()->urls();
    if (urls.isEmpty() || urls.first().toLocalFile().isEmpty())
        return;
    emit fileDropped(urls.first().toLocalFile());
    e->acceptProposedAction();
}
