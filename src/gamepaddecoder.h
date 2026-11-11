#pragma once
// evdev događaji gamepad-a → "virtuelna dugmad" (bez I/O, pokriveno testom).
// Imena SOUTH/EAST/NORTH/WEST su po POZICIJI dugmeta (Xbox/PS/Nintendo se razlikuju).
// Analogne ose (stikovi, trigeri) postaju dugmad sa histerezom.

#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>

struct ButtonEvent {
    QString name;
    bool pressed;
    bool operator==(const ButtonEvent &o) const { return name == o.name && pressed == o.pressed; }
};

class GamepadDecoder {
public:
    explicit GamepadDecoder(double threshold = 0.5);
    void setAxisRange(int absCode, int min, int max);
    QList<ButtonEvent> handle(int type, int code, int value);   // EV_KEY / EV_ABS
    QList<ButtonEvent> releaseAll();

    static QList<QPair<QString, QString>> buttons();         // (ime, opis) za dijalog
    static QHash<QString, QString> defaultMapping();         // dugme → akcija

private:
    void set(QList<ButtonEvent> &out, const QString &name, bool pressed);
    void analog(QList<ButtonEvent> &out, double value, const QString &name);
    double axis(int code, int value, int defMin, int defMax) const;

    double m_threshold, m_release;
    QHash<int, QPair<int, int>> m_ranges;
    QSet<QString> m_pressed;
};
