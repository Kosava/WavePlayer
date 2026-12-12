#pragma once
#include "themes.h"
#include <QImage>
#include <QMap>

struct Cinema {
    enum Action { None, Play, Back, Ahead, Sound, Volume, Timeline, Speed, Captions, Audio, List, Settings, Exit };
    Theme theme;
    QString title, detail, quality;
    double position = 0, duration = 0, speed = 1, buffer = 0;
    int volume = 100, maxVolume = 100;
    bool muted = false, playing = true;
    Action hover = None, pressed = None;
    double fraction = 0;
    QMap<Action, QRectF> zones;
    QImage draw(int pixels, int height, double opacity);
    Action hit(QPointF pos) const;
    double ratio(Action action, double x) const;
};

struct InfoCard {
    QString title, detail, video, decoder, audio, subtitles;
    double position = 0, duration = 0, speed = 1;
    bool playing = true, resume = false;
    QImage draw(const Theme &theme, QSize screen, double opacity) const;
};
