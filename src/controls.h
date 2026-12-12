#pragma once
// Donja kontrolna traka. Progress slider crta groove → buffer → played → handle
// (buffer zona je za torrent streaming).

#include <QColor>
#include <QFrame>
#include <QSlider>

class QLabel;
class QPushButton;
using Theme = QHash<QString, QString>;

class BufferedProgressSlider : public QSlider {
    Q_OBJECT
public:
    explicit BufferedProgressSlider(QWidget *parent = nullptr);
    void setBufferRatio(double ratio);
    void setColors(const Theme &t);

protected:
    void mousePressEvent(QMouseEvent *e) override;   // klik-to-seek
    void paintEvent(QPaintEvent *e) override;

private:
    double m_buffer = 0.0;
    QColor m_groove{"#2a2a2a"}, m_bufferColor{255, 255, 255, 38}, m_gradStart{"#e50914"},
        m_gradEnd{"#ff4444"}, m_handle{"#ffffff"}, m_handleBorder{"#e50914"};
};

class ControlBar : public QFrame {
    Q_OBJECT
public:
    explicit ControlBar(QWidget *parent = nullptr);

    void setPlaying(bool playing);
    void setDuration(double duration);
    void setPosition(double position);
    void setVolume(int volume);
    void setMuted(bool muted);
    void setSpeed(double speed);   // dugme prati brzinu promenjenu tastaturom/menijem
    void setFullscreenIcon(bool fullscreen);
    void setPlaylistChecked(bool checked);
    void setBufferRatio(double ratio);
    void setProgressColors(const Theme &t);
    void reset();

signals:
    void playPauseClicked();
    void stopClicked();
    void nextClicked();
    void prevClicked();
    void seekRequested(double position);
    void volumeChanged(int volume);
    void muteToggled(bool muted);
    void speedChanged(double speed);
    void fullscreenClicked();
    void playlistClicked();
    void settingsClicked();

private:
    QPushButton *button(const QString &text, const char *name, int size, const QString &tip);

    double m_duration = 0.0;
    bool m_seeking = false;
    int m_speedIndex = 2;
    QLabel *m_time, *m_durationLabel;
    BufferedProgressSlider *m_progress;
    QPushButton *m_playPause, *m_mute, *m_speed, *m_playlist, *m_fullscreen;
    QSlider *m_volume;
};
