#pragma once
// Upravljanje gamepad-om direktno preko Linux evdev-a (/dev/input/event*).
// Bez SDL-a i bez niti: QSocketNotifier javlja kad stignu događaji, a dok
// kontroler nije povezan, tajmer na 2 s ponovo traži (hotplug).
// Podešavanja: plugins.gamepad.* (isto kao Python verzija).

#include "gamepaddecoder.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <functional>

class Config;
class QSocketNotifier;
class QWidget;

class GamepadDevice : public QObject {
    Q_OBJECT
public:
    explicit GamepadDevice(QObject *parent = nullptr);
    ~GamepadDevice() override;
    void start(const QString &preferredName, double threshold);
    void stop();
    QString name() const { return m_name; }

signals:
    void button(const QString &name, bool pressed);
    void deviceChanged(const QString &name);   // "" kad se isključi

private:
    void rescan();
    void readEvents();
    void closeDevice(bool notify);

    int m_fd = -1;
    QString m_name, m_preferred;
    QSocketNotifier *m_notifier = nullptr;
    QTimer m_rescan;
    GamepadDecoder m_decoder;
    bool m_hintShown = false;
};

class GamepadControl : public QObject {
    Q_OBJECT
public:
    using RunAction = std::function<void(const QString &)>;
    using Actions = QList<QPair<QString, QString>>;   // (ime, opis)
    GamepadControl(Config &config, RunAction run, std::function<void(const QString &)> osd, QObject *parent = nullptr);

    void configure(const Actions &actions, QWidget *parent);   // dijalog za mapiranje
    QString deviceName() const { return m_device.name(); }

private:
    void load();
    void apply();
    void onButton(const QString &name, bool pressed);
    void stopRepeat(const QString &name);

    Config &m_config;
    RunAction m_run;
    std::function<void(const QString &)> m_osd;
    GamepadDevice m_device;
    QHash<QString, QString> m_mapping;
    QHash<QString, QTimer *> m_repeat;
    bool m_active = true, m_onlyFocused = false;
};
