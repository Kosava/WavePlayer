#include "gamepaddecoder.h"
#include "i18n.h"

#include <algorithm>
#include <linux/input.h>

GamepadDecoder::GamepadDecoder(double threshold)
    : m_threshold(std::clamp(threshold, 0.2, 0.9)), m_release(m_threshold * 0.75)   // histereza
{
}

void GamepadDecoder::setAxisRange(int absCode, int min, int max) { m_ranges.insert(absCode, {min, max}); }

QList<QPair<QString, QString>> GamepadDecoder::buttons()
{
    return {
        {"SOUTH", tx("Dole  (A / ✕)")}, {"EAST", tx("Desno  (B / ○)")}, {"NORTH", tx("Gore  (Y / △)")}, {"WEST", tx("Levo  (X / □)")},
        {"LB", "LB / L1"}, {"RB", "RB / R1"}, {"LT", "LT / L2"}, {"RT", "RT / R2"},
        {"SELECT", "Back / Select / Share"}, {"START", "Start / Options"}, {"GUIDE", "Guide / PS / Home"},
        {"LS", tx("Klik levog stika (L3)")}, {"RS", tx("Klik desnog stika (R3)")},
        {"DPAD_UP", tx("D-pad gore")}, {"DPAD_DOWN", tx("D-pad dole")}, {"DPAD_LEFT", tx("D-pad levo")}, {"DPAD_RIGHT", tx("D-pad desno")},
        {"LS_LEFT", tx("Levi stik levo")}, {"LS_RIGHT", tx("Levi stik desno")}, {"LS_UP", tx("Levi stik gore")}, {"LS_DOWN", tx("Levi stik dole")},
        {"RS_LEFT", tx("Desni stik levo")}, {"RS_RIGHT", tx("Desni stik desno")}, {"RS_UP", tx("Desni stik gore")}, {"RS_DOWN", tx("Desni stik dole")},
    };
}

QHash<QString, QString> GamepadDecoder::defaultMapping()
{
    return {
        {"SOUTH", "play_pause"}, {"EAST", "escape"}, {"NORTH", "fullscreen"}, {"WEST", "osd_info"},
        {"LB", "prev"}, {"RB", "next"}, {"LT", "seek_backward_big"}, {"RT", "seek_forward_big"},
        {"SELECT", "toggle_playlist"}, {"START", "mute"}, {"GUIDE", "stop"},
        {"LS", "subtitle_cycle"}, {"RS", "audio_cycle"},
        {"DPAD_UP", "volume_up"}, {"DPAD_DOWN", "volume_down"}, {"DPAD_LEFT", "seek_backward"}, {"DPAD_RIGHT", "seek_forward"},
        {"LS_LEFT", "seek_backward"}, {"LS_RIGHT", "seek_forward"}, {"RS_UP", "volume_up"}, {"RS_DOWN", "volume_down"},
    };
}

void GamepadDecoder::set(QList<ButtonEvent> &out, const QString &name, bool pressed)
{
    if (pressed == m_pressed.contains(name))
        return;
    if (pressed)
        m_pressed.insert(name);
    else
        m_pressed.remove(name);
    out.append({name, pressed});
}

// Analogna vrednost (0..1 u smeru dugmeta) → pritisak sa histerezom
void GamepadDecoder::analog(QList<ButtonEvent> &out, double value, const QString &name)
{
    if (m_pressed.contains(name) ? value < m_release : value > m_threshold)
        set(out, name, !m_pressed.contains(name));
}

double GamepadDecoder::axis(int code, int value, int defMin, int defMax) const
{
    const auto [lo, hi] = m_ranges.value(code, {defMin, defMax});
    return hi > lo ? double(value - lo) / (hi - lo) : 0.0;   // 0..1
}

QList<ButtonEvent> GamepadDecoder::handle(int type, int code, int value)
{
    static const QHash<int, QString> KEYS = {
        {BTN_SOUTH, "SOUTH"}, {BTN_EAST, "EAST"}, {BTN_NORTH, "NORTH"}, {BTN_WEST, "WEST"},
        {BTN_TL, "LB"}, {BTN_TR, "RB"}, {BTN_TL2, "LT"}, {BTN_TR2, "RT"},
        {BTN_SELECT, "SELECT"}, {BTN_START, "START"}, {BTN_MODE, "GUIDE"}, {BTN_THUMBL, "LS"}, {BTN_THUMBR, "RS"},
        {BTN_DPAD_UP, "DPAD_UP"}, {BTN_DPAD_DOWN, "DPAD_DOWN"}, {BTN_DPAD_LEFT, "DPAD_LEFT"}, {BTN_DPAD_RIGHT, "DPAD_RIGHT"},
    };
    QList<ButtonEvent> out;
    if (type == EV_KEY) {
        if (KEYS.contains(code) && (value == 0 || value == 1))   // 2 = autorepeat
            set(out, KEYS[code], value == 1);
        return out;
    }
    if (type != EV_ABS)
        return out;

    auto stick = [&](const char *neg, const char *pos) {
        const double v = axis(code, value, -32768, 32767) * 2.0 - 1.0;   // -1..1
        analog(out, -v, neg);
        analog(out, v, pos);
    };
    switch (code) {
    case ABS_HAT0X:
        set(out, "DPAD_LEFT", value < 0);
        set(out, "DPAD_RIGHT", value > 0);
        break;
    case ABS_HAT0Y:
        set(out, "DPAD_UP", value < 0);
        set(out, "DPAD_DOWN", value > 0);
        break;
    case ABS_X: stick("LS_LEFT", "LS_RIGHT"); break;
    case ABS_Y: stick("LS_UP", "LS_DOWN"); break;
    case ABS_RX: stick("RS_LEFT", "RS_RIGHT"); break;
    case ABS_RY: stick("RS_UP", "RS_DOWN"); break;
    case ABS_Z: analog(out, axis(code, value, 0, 255), "LT"); break;
    case ABS_RZ: analog(out, axis(code, value, 0, 255), "RT"); break;
    default: break;
    }
    return out;
}

QList<ButtonEvent> GamepadDecoder::releaseAll()
{
    QList<ButtonEvent> out;
    for (const QString &name : QSet<QString>(m_pressed))
        set(out, name, false);
    return out;
}
