#include "overlay.h"
#include "i18n.h"
#include "mpvengine.h"
#include "resumestore.h"   // formatTime
#include "themes.h"

#include <QColor>
#include <cmath>

static const double FADE_SECONDS = 0.25;

static QString assColor(const QString &color)
{
    const QColor c = parseColor(color);
    return QString::asprintf("&H%02X%02X%02X&", c.blue(), c.green(), c.red());
}

static QString mpvOsdColor(const QString &color)
{
    return parseColor(color).name(QColor::HexArgb).toUpper();   // #AARRGGBB
}

static QString escapeAss(QString s)
{
    return s.replace("\\", "\\\\").replace("{", "\\{").replace("}", "\\}");
}

OsdOverlay::OsdOverlay(MpvEngine *engine, QObject *parent) : QObject(parent), m_engine(engine)
{
    for (int id : {INFO_ID, VOLUME_ID}) {
        auto *t = new QTimer(this);
        t->setSingleShot(true);
        connect(t, &QTimer::timeout, this, [this, id] { startFade(id, false); });
        m_hideTimers.insert(id, t);
    }
    connect(&m_anim, &QTimer::timeout, this, &OsdOverlay::tick);
    m_anim.setInterval(16);
    setThemeColors("midnight_red");
}

void OsdOverlay::setThemeColors(const QString &themeName)
{
    const Theme t = getTheme(themeName);
    m_accent = assColor(t.value("accent"));
    m_text = assColor(t.value("osd_text"));
    m_subtext = assColor(t.value("osd_subtext"));
    m_bg = assColor(t.value("osd_bg"));
    m_border = assColor(t.value("bg_primary"));
    m_fill = assColor(t.value("osd_progress_fill"));
    m_muted = assColor(t.value("text_muted"));

    // Stil za show-text poruke
    m_engine->setProp("osd-font-size", "38");
    m_engine->setProp("osd-color", mpvOsdColor(t.value("osd_text")));
    m_engine->setProp("osd-border-color", mpvOsdColor(t.value("bg_primary")));
    m_engine->setProp("osd-border-size", "2");
    m_engine->setProp("osd-shadow-offset", "1.5");
    m_engine->setProp("osd-shadow-color", mpvOsdColor(t.value("osd_bg")));
    m_engine->setProp("osd-back-color", mpvOsdColor(t.value("osd_bg")));
    m_engine->setProp("osd-align-x", "center");
    m_engine->setProp("osd-align-y", "center");
    m_engine->setProp("osd-margin-y", "20");
}

void OsdOverlay::setEnabled(bool enabled)
{
    m_enabled = enabled;
    if (!enabled)
        startFade(VOLUME_ID, false);
}

// ═══════════════════════════════════════════
//  ANIMACIJE
// ═══════════════════════════════════════════

void OsdOverlay::startFade(int id, bool in)
{
    Fade f{m_opacity.value(id, in ? 0.0 : 1.0), in ? 1.0 : 0.0, !in, {}};
    f.clock.start();
    m_fades.insert(id, f);
    if (!m_anim.isActive()) m_anim.start();
}

void OsdOverlay::tick()
{
    for (auto it = m_fades.begin(); it != m_fades.end();) {
        const double t = std::min(1.0, it->clock.elapsed() / 1000.0 / FADE_SECONDS);
        const double eased = it->expo ? (t < 1 ? 1 - std::pow(2, -10 * t) : 1) : 1 - std::pow(1 - t, 3);
        m_opacity[it.key()] = it->from + (it->to - it->from) * eased;
        if (t >= 1.0) {
            if (it->to == 0.0)
                clear(it.key());
            it = m_fades.erase(it);
        } else {
            ++it;
        }
    }
    if (m_fades.isEmpty()) m_anim.stop();
    // Re-render vidljivih overlay-a sa novom providnošću
    if (m_opacity.value(VOLUME_ID) > 0.01 && m_lastVolume >= 0)
        renderVolume();
    if (m_opacity.value(INFO_ID) > 0.01 && !m_lastInfo.isEmpty())
        renderTopNotification(m_lastInfo);
}

QString OsdOverlay::alpha(int id) const
{
    return QString::asprintf("&H%02X&", int((1.0 - m_opacity.value(id, 1.0)) * 255));
}

void OsdOverlay::clear(int id) { m_engine->osdOverlay(id, ""); }

int OsdOverlay::centerX() const
{
    // osd-overlay koristi res_y=720, širinu mpv računa iz odnosa stranica prozora
    const double w = m_engine->getProp("osd-width").toDouble();
    const double h = m_engine->getProp("osd-height").toDouble();
    return (w > 0 && h > 0) ? int(720 * w / h / 2) : 640;
}

// ═══════════════════════════════════════════
//  VOLUME — fiksna pozicija, jedan ASS red
// ═══════════════════════════════════════════

void OsdOverlay::showVolume(int volume, bool muted)
{
    if (!m_enabled)
        return;
    m_lastVolume = volume;
    m_lastMuted = muted;
    m_hideTimers[VOLUME_ID]->start(m_displayMs);
    startFade(VOLUME_ID, true);
    renderVolume();
}

void OsdOverlay::renderVolume()
{
    const int volume = m_lastVolume;
    const bool muted = m_lastMuted;
    const QString a = alpha(VOLUME_ID);

    QString icon = "🔊", iconColor = m_accent;
    if (muted || volume == 0) {
        icon = "🔇";
        iconColor = m_muted;
    } else if (volume < 30) {
        icon = "🔈";
        iconColor = m_text;
    } else if (volume < 70) {
        icon = "🔉";
        iconColor = m_text;
    }

    const int barChars = 25;
    const int handle = muted ? 0 : std::clamp(int(volume / 100.0 * barChars), 0, barChars);
    const QString volText = muted ? " MUT" : QString("%1%").arg(volume, 3);

    QString s = QString("{\\an5\\fs22\\bord2\\3c%1\\shad0\\1a%2\\pos(%3,60)}").arg(m_border, a).arg(centerX());
    s += QString("{\\1c%1\\fs26}%2  ").arg(iconColor, icon);
    if (handle > 0)
        s += QString("{\\1c%1\\fs18\\bord0}").arg(muted ? m_muted : m_fill) + QString("━").repeated(handle);
    if (!muted)
        s += QString("{\\1c%1\\fs20\\bord1\\3c%2}●").arg(m_accent, m_text);
    if (barChars - handle > 0)
        s += QString("{\\1c%1\\fs18\\bord0}").arg(m_muted) + QString("━").repeated(barChars - handle);
    s += QString("{\\1c%1\\fs20\\b1\\bord1.5\\3c%2}  %3").arg(muted ? m_muted : m_text, m_border, volText);
    m_engine->osdOverlay(VOLUME_ID, s);
}

// ═══════════════════════════════════════════
//  TOAST PORUKE (show-text — mpv ih sam sakriva)
// ═══════════════════════════════════════════

void OsdOverlay::showPlay()
{
    if (m_enabled)
        m_engine->showText(tx("▶ Reprodukcija"), 800);
}

void OsdOverlay::showPause()
{
    if (m_enabled)
        m_engine->showText(tx("⏸ Pauza"), 800);
}

void OsdOverlay::showSpeed(double speed)
{
    if (m_enabled)
        m_engine->showText(QString("⚡ %1x").arg(speed), m_displayMs);
}

// ═══════════════════════════════════════════
//  NASLOV / INFO — gore na sredini
// ═══════════════════════════════════════════

void OsdOverlay::showTitle(const QString &title, int durationMs)
{
    m_lastInfo = "🎬 " + title;
    m_hideTimers[INFO_ID]->start(durationMs);
    startFade(INFO_ID, true);
    renderTopNotification(m_lastInfo);
}

void OsdOverlay::renderTopNotification(const QString &text)
{
    const QString a = alpha(INFO_ID);
    const QString display = "  " + escapeAss(text) + "  ";
    const int x = centerX();
    // "Pill" pozadina od block karaktera, pa tekst preko
    QString s = QString("{\\an8\\fs24\\1c%1\\1a%2\\bord4\\3c%1\\3a&H40&\\shad0\\pos(%3,80)}").arg(m_bg, a).arg(x)
                + QString("█").repeated(display.size());
    // "\n" = novi ASS event; bez njega važi samo prvi \pos pa se sve lepi u jedan red
    s += "\n" + QString("{\\an8\\fs26\\b1\\1c%1\\3c%2\\bord1.5\\shad0\\1a%3\\pos(%4,82)}").arg(m_text, m_border, a).arg(x) + display;
    m_engine->osdOverlay(INFO_ID, s);
}

void OsdOverlay::close()
{
    m_anim.stop();
    for (QTimer *t : m_hideTimers)
        t->stop();
    for (int id : {INFO_ID, VOLUME_ID})
        clear(id);
}
