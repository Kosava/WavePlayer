#pragma once
// OSD preko mpv-a: show-text za kratke poruke, osd-overlay (ASS) za
// volume / naslov, sa fade in/out animacijama (~60 fps).
// Qt widgeti ne mogu preko mpv prozora (wid=), zato sve ide kroz mpv OSD.

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

class MpvEngine;

class OsdOverlay : public QObject {
    Q_OBJECT
public:
    explicit OsdOverlay(MpvEngine *engine, QObject *parent = nullptr);

    void setThemeColors(const QString &themeName);
    void setEnabled(bool enabled);       // ui.show_osd — samo indikatori (volume, seek, play/pause, brzina); poruke ostaju
    void setDisplayMs(int ms) { m_displayMs = ms; }   // ui.osd_display_ms

    void showVolume(int volume, bool muted = false);
    void showPlay();
    void showPause();
    void showTitle(const QString &title, int durationMs = 3000);
    void showSpeed(double speed);
    void close();

private:
    enum { INFO_ID = 60, VOLUME_ID = 59 };
    struct Fade {
        double from, to;
        bool expo;          // fade-out: ease-out-expo, fade-in: ease-out-cubic
        QElapsedTimer clock;
    };

    void startFade(int id, bool in);
    void tick();
    QString alpha(int id) const;
    int centerX() const;
    void clear(int id);
    void renderVolume();
    void renderTopNotification(const QString &text);

    MpvEngine *m_engine;
    bool m_enabled = true;
    int m_displayMs = 1500;
    QHash<int, Fade> m_fades;
    QHash<int, double> m_opacity;
    QHash<int, QTimer *> m_hideTimers;
    QTimer m_anim;

    // ASS boje iz teme (&HBBGGRR&)
    QString m_accent, m_text, m_subtext, m_bg, m_border, m_fill, m_muted;

    // Poslednje vrednosti za re-render tokom animacije
    int m_lastVolume = -1;
    bool m_lastMuted = false;
    QString m_lastInfo;
};
