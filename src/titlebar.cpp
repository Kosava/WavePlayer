#include "titlebar.h"
#include "i18n.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>

static QPushButton *windowButton(const QString &text, const char *name, const QString &tip, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(name);
    b->setFixedSize(40, 30);
    b->setToolTip(tip);
    return b;
}

TitleBar::TitleBar(QWidget *window) : QFrame(window), m_window(window)
{
    window->installEventFilter(this);
    setObjectName("titleBar");
    setFixedHeight(TITLE_HEIGHT);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(15, 0, 15, 0);
    layout->setSpacing(0);

    auto *icon = new QLabel("🎬", this);
    icon->setObjectName("titleIcon");
    icon->setFixedWidth(24);
    m_title = new QLabel("WavePlayer", this);
    m_title->setObjectName("titleLabel");

    auto *minBtn = windowButton("─", "windowBtn", tx("Umanji"), this);
    m_maxBtn = windowButton("□", "windowBtn", tx("Uvećaj"), this);
    auto *closeBtn = windowButton("✕", "closeBtn", tx("Zatvori"), this);

    layout->addWidget(icon);
    layout->addSpacing(8);
    layout->addWidget(m_title);
    layout->addStretch();
    layout->addSpacing(2);
    layout->addWidget(minBtn);
    layout->addWidget(m_maxBtn);
    layout->addWidget(closeBtn);

    connect(minBtn, &QPushButton::clicked, m_window, &QWidget::showMinimized);
    connect(m_maxBtn, &QPushButton::clicked, this, &TitleBar::toggleMaximize);
    connect(closeBtn, &QPushButton::clicked, m_window, &QWidget::close);
}

bool TitleBar::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_window && event->type() == QEvent::WindowStateChange)
        setMaximizedIcon(m_window->isMaximized());
    return QFrame::eventFilter(object, event);
}

void TitleBar::setTitle(const QString &title) { m_title->setText(title); }

void TitleBar::setMaximizedIcon(bool maximized)
{
    m_maxBtn->setText(maximized ? "❐" : "□");
    m_maxBtn->setToolTip(maximized ? tx("Vrati veličinu") : tx("Uvećaj"));
}

void TitleBar::toggleMaximize()
{
    const bool maximize = !m_window->isMaximized();
    if (maximize)
        m_window->showMaximized();
    else
        m_window->showNormal();
    setMaximizedIcon(maximize);
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton)
        toggleMaximize();
    QFrame::mouseDoubleClickEvent(e);
}
