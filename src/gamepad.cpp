#include "gamepad.h"
#include "i18n.h"
#include "config.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSocketNotifier>
#include <QVBoxLayout>
#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

// Akcije koje se ponavljaju dok se dugme drži: akcija → interval (ms)
static const QHash<QString, int> REPEAT_MS = {
    {"volume_up", 90}, {"volume_down", 90}, {"seek_forward", 220},
    {"seek_backward", 220}, {"speed_up", 350}, {"speed_down", 350},
};
static const int REPEAT_INITIAL_DELAY_MS = 400;

static bool testBit(const unsigned long *bits, int bit)
{
    const int perLong = int(sizeof(unsigned long) * 8);
    return bits[bit / perLong] & (1UL << (bit % perLong));
}

// ═══════════════════════════════════════════
//  UREĐAJ
// ═══════════════════════════════════════════

GamepadDevice::GamepadDevice(QObject *parent) : QObject(parent)
{
    m_rescan.setInterval(2000);
    connect(&m_rescan, &QTimer::timeout, this, &GamepadDevice::rescan);
}

GamepadDevice::~GamepadDevice() { stop(); }

void GamepadDevice::start(const QString &preferredName, double threshold)
{
    stop();
    m_preferred = preferredName.toLower().trimmed();
    m_decoder = GamepadDecoder(threshold);
    rescan();
    if (m_fd < 0)
        m_rescan.start();
}

void GamepadDevice::stop()
{
    m_rescan.stop();
    closeDevice(false);
}

void GamepadDevice::rescan()
{
    // Gamepad = ima BTN_SOUTH. Ovo isključuje tastature, miševe i
    // "Motion Sensors"/"Touchpad" čvorove DualShock/DualSense kontrolera.
    int chosen = -1;
    QString chosenName;
    const QStringList nodes = QDir("/dev/input").entryList({"event*"}, QDir::System);
    for (const QString &node : nodes) {
        const int fd = ::open(QByteArray("/dev/input/" + node.toUtf8()).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        unsigned long keys[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
        char name[256] = {};
        const bool isPad = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0 && testBit(keys, BTN_SOUTH);
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        const bool preferred = !m_preferred.isEmpty() && QString::fromUtf8(name).toLower().contains(m_preferred);
        if (isPad && (chosen < 0 || (preferred && !chosenName.toLower().contains(m_preferred)))) {
            if (chosen >= 0)
                ::close(chosen);
            chosen = fd;
            chosenName = QString::fromUtf8(name);
        } else {
            ::close(fd);
        }
    }

    if (chosen < 0) {
        if (!m_hintShown) {
            m_hintShown = true;
            // Savet o pravima samo ako kontroler postoji, a nije čitljiv
            const QFileInfoList joys = QDir("/dev/input/by-id").entryInfoList({"*-event-joystick"}, QDir::System);
            const bool blocked = std::any_of(joys.begin(), joys.end(), [](const QFileInfo &f) { return !f.isReadable(); });
            if (blocked)
                qWarning() << "Gamepad: kontroler postoji, ali nema prava čitanja. Dodaj korisnika u input grupu:"
                              " sudo usermod -aG input $USER (pa se odjavi i prijavi)";
            else
                qInfo() << "Gamepad: kontroler nije povezan — čekam (hotplug)";
        }
        return;
    }

    m_fd = chosen;
    m_name = chosenName;
    for (int code : {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ}) {
        input_absinfo info{};
        if (ioctl(m_fd, EVIOCGABS(code), &info) >= 0 && info.maximum > info.minimum)
            m_decoder.setAxisRange(code, info.minimum, info.maximum);
    }
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &GamepadDevice::readEvents);
    m_rescan.stop();
    qInfo() << "Gamepad povezan:" << m_name;
    emit deviceChanged(m_name);
}

void GamepadDevice::readEvents()
{
    input_event ev[64];
    for (;;) {
        const ssize_t n = ::read(m_fd, ev, sizeof(ev));
        if (n < 0 && errno == EAGAIN)
            return;
        if (n <= 0) {   // ENODEV — kontroler izvučen / BT diskonekt
            qInfo() << "Gamepad isključen";
            closeDevice(true);
            m_rescan.start();
            return;
        }
        for (int i = 0; i < int(n / sizeof(input_event)); ++i)
            for (const ButtonEvent &b : m_decoder.handle(ev[i].type, ev[i].code, ev[i].value))
                emit button(b.name, b.pressed);
    }
}

void GamepadDevice::closeDevice(bool notify)
{
    if (m_fd < 0)
        return;
    for (const ButtonEvent &b : m_decoder.releaseAll())
        emit button(b.name, false);
    delete m_notifier;
    m_notifier = nullptr;
    ::close(m_fd);
    m_fd = -1;
    m_name.clear();
    if (notify)
        emit deviceChanged(QString());
}

// ═══════════════════════════════════════════
//  KONTROLA (mapiranje → akcije)
// ═══════════════════════════════════════════

GamepadControl::GamepadControl(Config &config, RunAction run, std::function<void(const QString &)> osd, QObject *parent)
    : QObject(parent), m_config(config), m_run(std::move(run)), m_osd(std::move(osd))
{
    connect(&m_device, &GamepadDevice::button, this, &GamepadControl::onButton);
    connect(&m_device, &GamepadDevice::deviceChanged, this, [this](const QString &name) {
        if (name.isEmpty()) {
            for (const QString &b : m_repeat.keys())
                stopRepeat(b);
            m_osd(tx("🎮 Gamepad isključen"));
        } else {
            m_osd(tx("🎮 Povezan: ") + name);
        }
    });
    load();
    apply();
}

void GamepadControl::load()
{
    m_active = m_config.get("plugins.gamepad.active", true).toBool();
    m_onlyFocused = m_config.get("plugins.gamepad.only_when_focused", false).toBool();
    const QVariantMap saved = m_config.get("plugins.gamepad.mapping").toMap();
    m_mapping.clear();
    if (saved.isEmpty())
        m_mapping = GamepadDecoder::defaultMapping();
    for (auto it = saved.begin(); it != saved.end(); ++it)
        m_mapping.insert(it.key(), it.value().toString());
}

void GamepadControl::apply()
{
    if (m_active)
        m_device.start(m_config.get("plugins.gamepad.device", "").toString(),
                       m_config.get("plugins.gamepad.threshold", 0.5).toDouble());
    else
        m_device.stop();
}

void GamepadControl::onButton(const QString &name, bool pressed)
{
    if (!pressed) {
        stopRepeat(name);
        return;
    }
    const QString action = m_mapping.value(name);
    if (action.isEmpty() || (m_onlyFocused && !QApplication::activeWindow()))
        return;
    m_run(action);

    if (!REPEAT_MS.contains(action))
        return;
    stopRepeat(name);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, timer, action] {
        m_run(action);
        timer->start(REPEAT_MS[action]);   // posle početnog kašnjenja — brže ponavljanje
    });
    timer->setSingleShot(true);
    timer->start(REPEAT_INITIAL_DELAY_MS);
    m_repeat.insert(name, timer);
}

void GamepadControl::stopRepeat(const QString &name)
{
    if (QTimer *t = m_repeat.take(name))
        t->deleteLater();
}

void GamepadControl::configure(const Actions &actions, QWidget *parent)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(tx("🎮 Gamepad — podešavanja"));
    dlg.setMinimumSize(560, 620);
    auto *layout = new QVBoxLayout(&dlg);
    layout->setSpacing(10);
    layout->setContentsMargins(14, 14, 14, 14);

    auto *status = new QLabel;
    status->setStyleSheet("font-size: 13px; font-weight: bold;");
    auto updateStatus = [this, status] {
        status->setText(!deviceName().isEmpty() ? tx("✅ Povezan: ") + deviceName()
                        : m_active             ? tx("🔍 Tražim kontroler... (poveži ga USB-om ili Bluetooth-om)")
                                               : tx("○ Gamepad upravljanje je isključeno"));
    };
    updateStatus();
    layout->addWidget(status);
    auto *last = new QLabel(tx("Pritisni dugme na kontroleru da vidiš koje je..."));
    last->setStyleSheet("font-size: 12px; color: #888;");
    layout->addWidget(last);

    auto *active = new QCheckBox(tx("Uključi upravljanje gamepad-om"));
    active->setChecked(m_active);
    auto *focused = new QCheckBox(tx("Reaguj samo kad je WavePlayer aktivan prozor"));
    focused->setChecked(m_onlyFocused);
    layout->addWidget(active);
    layout->addWidget(focused);
    auto *hdr = new QLabel(tx("Mapiranje dugmadi"));
    hdr->setStyleSheet("font-size: 13px; font-weight: bold; padding-top: 6px;");
    layout->addWidget(hdr);

    auto *host = new QWidget;
    auto *grid = new QGridLayout(host);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(4);
    QHash<QString, QComboBox *> combos;
    QHash<QString, QLabel *> labels;
    int row = 0;
    for (const auto &[button, desc] : GamepadDecoder::buttons()) {
        auto *combo = new QComboBox;
        combo->addItem(tx("— ništa —"), QString());
        for (const auto &[name, label] : actions)
            combo->addItem(label, name);
        combo->setCurrentIndex(std::max(0, combo->findData(m_mapping.value(button))));
        labels[button] = new QLabel(desc);
        combos[button] = combo;
        grid->addWidget(labels[button], row, 0);
        grid->addWidget(combo, row++, 1);
    }
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(host);
    layout->addWidget(scroll, 1);

    auto *buttons = new QHBoxLayout;
    auto *reset = new QPushButton(tx("Vrati podrazumevano"));
    auto *cancel = new QPushButton(tx("Odustani"));
    auto *save = new QPushButton(tx("Sačuvaj"));
    save->setDefault(true);
    buttons->addWidget(reset);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    // Test: pritisnuto dugme se istakne u listi
    const auto conn = connect(&m_device, &GamepadDevice::button, &dlg, [&, updateStatus](const QString &b, bool pressed) {
        updateStatus();
        if (QLabel *l = labels.value(b))
            l->setStyleSheet(pressed ? "font-weight: bold; color: #10b981;" : "");
        if (pressed && combos.contains(b)) {
            last->setText(tx("Poslednje dugme: ") + labels[b]->text());
            combos[b]->setFocus();
        }
    });
    connect(&m_device, &GamepadDevice::deviceChanged, &dlg, updateStatus);
    connect(reset, &QPushButton::clicked, &dlg, [&] {
        const auto defaults = GamepadDecoder::defaultMapping();
        for (auto it = combos.begin(); it != combos.end(); ++it)
            it.value()->setCurrentIndex(std::max(0, it.value()->findData(defaults.value(it.key()))));
    });
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dlg, &QDialog::accept);

    const bool accepted = dlg.exec() == QDialog::Accepted;
    disconnect(conn);
    if (!accepted)
        return;

    QVariantMap mapping;
    for (auto it = combos.begin(); it != combos.end(); ++it)
        if (!it.value()->currentData().toString().isEmpty())
            mapping.insert(it.key(), it.value()->currentData());
    const bool wasActive = m_active;
    m_config.set("plugins.gamepad.mapping", mapping);
    m_config.set("plugins.gamepad.active", active->isChecked());
    m_config.set("plugins.gamepad.only_when_focused", focused->isChecked());
    m_config.save();
    load();
    if (m_active != wasActive)
        apply();
    qInfo() << "Gamepad podešavanja sačuvana (aktivan =" << m_active << ")";
}
