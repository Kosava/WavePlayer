#include "controls.h"
#include "i18n.h"
#include "resumestore.h"   // formatTime
#include "themes.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QVBoxLayout>
#include <cmath>

static const double SPEEDS[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};

// ═══════════════════════════════════════════
//  BufferedProgressSlider
// ═══════════════════════════════════════════

BufferedProgressSlider::BufferedProgressSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent) {}

void BufferedProgressSlider::setBufferRatio(double ratio)
{
    m_buffer = std::clamp(ratio, 0.0, 1.0);
    update();
}

void BufferedProgressSlider::setColors(const Theme &t)
{
    m_groove = parseColor(t.value("slider_groove"));
    m_bufferColor = parseColor(t.value("buffer_color"));
    m_gradStart = parseColor(t.value("progress_gradient_start"));
    m_gradEnd = parseColor(t.value("progress_gradient_end"));
    m_handle = parseColor(t.value("slider_handle"));
    m_handleBorder = parseColor(t.value("handle_border"));
    update();
}

void BufferedProgressSlider::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        const QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
        const int val = QStyle::sliderValueFromPosition(minimum(), maximum(),
                                                        int(e->position().x() - groove.x()), groove.width());
        setValue(val);
        emit sliderMoved(val);
        e->accept();
    }
    QSlider::mousePressEvent(e);
}

void BufferedProgressSlider::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const int grooveH = 5, grooveY = (height() - grooveH) / 2, grooveR = grooveH / 2;
    const int handleW = 14, handleR = handleW / 2;
    const int margin = handleW / 2, usable = width() - handleW;
    const int range = maximum() - minimum();
    const double played = range > 0 ? double(value() - minimum()) / range : 0.0;
    const int playedX = margin + int(usable * played);
    const int bufferX = margin + int(usable * m_buffer);

    // 1) Groove
    p.setPen(Qt::NoPen);
    p.setBrush(m_groove);
    p.drawRoundedRect(margin, grooveY, usable, grooveH, grooveR, grooveR);

    // 2) Buffer zona
    if (m_buffer > 0.0 && bufferX > margin) {
        p.setBrush(m_bufferColor);
        p.drawRoundedRect(margin, grooveY, std::min(bufferX - margin, usable), grooveH, grooveR, grooveR);
    }

    // 3) Odgledano (gradient)
    if (played > 0.0) {
        QLinearGradient grad(margin, 0, playedX, 0);
        grad.setColorAt(0.0, m_gradStart);
        grad.setColorAt(1.0, m_gradEnd);
        p.setBrush(grad);
        p.drawRoundedRect(margin, grooveY, std::max(0, playedX - margin), grooveH, grooveR, grooveR);
    }

    // 4) Handle
    p.setPen(QPen(m_handleBorder, 2));
    p.setBrush(m_handle);
    p.drawEllipse(QRect(playedX - handleR, height() / 2 - handleR, handleW, handleW));
}

// ═══════════════════════════════════════════
//  ControlBar
// ═══════════════════════════════════════════

QPushButton *ControlBar::button(const QString &text, const char *name, int size, const QString &tip)
{
    auto *b = new QPushButton(text, this);
    b->setObjectName(name);
    b->setFixedSize(size, size);
    b->setToolTip(tip);
    return b;
}

ControlBar::ControlBar(QWidget *parent) : QFrame(parent)
{
    setObjectName("controlBar");
    setFixedHeight(100);

    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(20, 8, 20, 8);
    main->setSpacing(6);

    // Red 1: progress
    auto *progressRow = new QHBoxLayout;
    progressRow->setSpacing(10);
    m_time = new QLabel("0:00", this);
    m_time->setObjectName("timeLabel");
    m_time->setFixedWidth(55);
    m_time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_progress = new BufferedProgressSlider(this);
    m_progress->setObjectName("progressSlider");
    m_progress->setRange(0, 1000);
    m_durationLabel = new QLabel("0:00", this);
    m_durationLabel->setObjectName("durationLabel");
    m_durationLabel->setFixedWidth(55);
    progressRow->addWidget(m_time);
    progressRow->addWidget(m_progress, 1);
    progressRow->addWidget(m_durationLabel);

    // Red 2: dugmad
    auto *prev = button("⏮", "controlBtn", 34, tx("Prethodna stavka"));
    m_playPause = button("▶", "playPauseBtn", 44, tx("Pusti"));
    auto *stop = button("⏹", "controlBtn", 34, tx("Stop"));
    auto *next = button("⏭", "controlBtn", 34, tx("Sledeća stavka"));

    m_mute = button("🔊", "controlBtn", 32, tx("Isključi zvuk"));
    m_mute->setCheckable(true);
    m_volume = new QSlider(Qt::Horizontal, this);
    m_volume->setObjectName("volumeSlider");
    m_volume->setRange(0, 100);
    m_volume->setValue(100);
    m_volume->setFixedWidth(100);

    m_speed = new QPushButton("1.0x", this);
    m_speed->setObjectName("textBtn");
    m_speed->setFixedSize(50, 30);
    m_speed->setToolTip(tx("Brzina reprodukcije"));
    m_playlist = button("☰", "controlBtn", 32, tx("Playlist"));
    m_playlist->setCheckable(true);
    auto *settings = button("⚙", "controlBtn", 32, tx("Podešavanja (Ctrl+,)"));
    m_fullscreen = button("⛶", "controlBtn", 32, tx("Fullscreen"));

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    for (QWidget *w : QList<QWidget *>{prev, m_playPause, stop, next})
        buttons->addWidget(w);
    buttons->addStretch();
    buttons->addWidget(m_mute);
    buttons->addWidget(m_volume);
    buttons->addStretch();
    for (QWidget *w : QList<QWidget *>{m_speed, m_playlist, settings, m_fullscreen})
        buttons->addWidget(w);

    main->addLayout(progressRow);
    main->addLayout(buttons);

    connect(m_playPause, &QPushButton::clicked, this, &ControlBar::playPauseClicked);
    connect(stop, &QPushButton::clicked, this, &ControlBar::stopClicked);
    connect(next, &QPushButton::clicked, this, &ControlBar::nextClicked);
    connect(prev, &QPushButton::clicked, this, &ControlBar::prevClicked);
    connect(m_fullscreen, &QPushButton::clicked, this, &ControlBar::fullscreenClicked);
    connect(m_playlist, &QPushButton::clicked, this, &ControlBar::playlistClicked);
    connect(settings, &QPushButton::clicked, this, &ControlBar::settingsClicked);
    connect(m_volume, &QSlider::valueChanged, this, &ControlBar::volumeChanged);
    connect(m_mute, &QPushButton::toggled, this, [this](bool checked) {
        m_mute->setText(checked ? "🔇" : "🔊");
        emit muteToggled(checked);
    });
    connect(m_progress, &QSlider::sliderPressed, this, [this] { m_seeking = true; });
    connect(m_progress, &QSlider::sliderReleased, this, [this] {
        m_seeking = false;
        if (m_duration > 0)
            emit seekRequested(m_progress->value() / 1000.0 * m_duration);
    });
    connect(m_progress, &QSlider::sliderMoved, this, [this](int v) {
        if (m_duration > 0)
            m_time->setText(formatTime(v / 1000.0 * m_duration));
    });
    connect(m_speed, &QPushButton::clicked, this, [this] {
        m_speedIndex = (m_speedIndex + 1) % int(std::size(SPEEDS));
        m_speed->setText(QString("%1x").arg(SPEEDS[m_speedIndex]));
        emit speedChanged(SPEEDS[m_speedIndex]);
    });
}

void ControlBar::setPlaying(bool playing)
{
    m_playPause->setText(playing ? "⏸" : "▶");
    m_playPause->setToolTip(playing ? tx("Pauziraj") : tx("Pusti"));
}

void ControlBar::setDuration(double duration)
{
    m_duration = duration;
    m_durationLabel->setText(formatTime(duration));
}

void ControlBar::setPosition(double position)
{
    if (m_seeking || m_duration <= 0)
        return;
    m_progress->setValue(int(position / m_duration * 1000));
    m_time->setText(formatTime(position));
}

void ControlBar::setVolume(int volume)
{
    QSignalBlocker block(m_volume);
    m_volume->setValue(volume);
}

void ControlBar::setMuted(bool muted)
{
    QSignalBlocker block(m_mute);
    m_mute->setChecked(muted);
    m_mute->setText(muted ? "🔇" : "🔊");
}

void ControlBar::setSpeed(double speed)
{
    for (int i = 0; i < int(std::size(SPEEDS)); ++i)
        if (std::abs(SPEEDS[i] - speed) < std::abs(SPEEDS[m_speedIndex] - speed))
            m_speedIndex = i;
    m_speed->setText(QString("%1x").arg(speed));
}

void ControlBar::setFullscreenIcon(bool fullscreen) { m_fullscreen->setText(fullscreen ? "🗗" : "⛶"); }

void ControlBar::setPlaylistChecked(bool checked)
{
    QSignalBlocker block(m_playlist);
    m_playlist->setChecked(checked);
}

void ControlBar::setBufferRatio(double ratio) { m_progress->setBufferRatio(ratio); }

void ControlBar::setProgressColors(const Theme &t) { m_progress->setColors(t); }

void ControlBar::reset()
{
    m_progress->setValue(0);
    m_progress->setBufferRatio(0.0);
    m_time->setText("0:00");
    m_durationLabel->setText("0:00");
    m_duration = 0.0;
    setPlaying(false);
}
