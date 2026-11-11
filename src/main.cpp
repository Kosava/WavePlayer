// WavePlayer — ulazna tačka.
//
//   waveplayer
//   waveplayer /putanja/film.mkv [drugi.mkv ...]
//   waveplayer "magnet:?xt=urn:btih:..."
//   waveplayer --new-instance film.mkv     # zaobiđi single-instance

#include "mainwindow.h"
#include "singleinstance.h"

#include <QApplication>
#include <QFileInfo>
#include <QNetworkProxyFactory>
#include <QUrl>
#include <clocale>

static const QStringList STREAM_PREFIXES = {"http://", "https://", "rtsp://", "rtp://", "mms://", "magnet:"};

// Argumenti → apsolutne putanje / URL-ovi (druga instanca ima drugi radni folder)
static QStringList normalizeArgs(const QStringList &raw)
{
    QStringList out;
    for (QString arg : raw) {
        if (arg.isEmpty() || arg.startsWith("--"))
            continue;
        if (arg.startsWith("file://"))
            arg = QUrl(arg).toLocalFile();   // file manager sa %U
        if (std::any_of(STREAM_PREFIXES.begin(), STREAM_PREFIXES.end(), [&](const QString &p) { return arg.startsWith(p); }))
            out << arg;
        else if (QFileInfo::exists(arg))
            out << QFileInfo(arg).absoluteFilePath();
    }
    return out;
}

int main(int argc, char *argv[])
{
    qSetMessagePattern("%{time yyyy-MM-dd hh:mm:ss} [%{type}] %{message}");

    // mpv wid= embedding radi samo pod X11 — na Wayland-u idemo preko XWayland-a
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "xcb");

    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    // libmpv zahteva C numerički locale (inače SEGFAULT); QApplication ga postavlja na sistemski
    std::setlocale(LC_NUMERIC, "C");
    app.setApplicationName("WavePlayer");
    app.setOrganizationName("WavePlayer");
    app.setDesktopFileName("waveplayer");
    QNetworkProxyFactory::setUseSystemConfiguration(true);   // http(s)_proxy kao Python urllib

    const QStringList raw = app.arguments().mid(1);
    const QStringList args = normalizeArgs(raw);

    SingleInstance instance;
    if (!raw.contains("--new-instance")) {
        if (instance.sendToRunning(args))
            return 0;
        instance.listen();
    }

    qInfo() << "WavePlayer pokrenut";
    MainWindow window;
    window.show();

    QObject::connect(&instance, &SingleInstance::messageReceived, &window, [&window](const QStringList &received) {
        window.bringToFront();
        window.openArgs(received);
    });
    QObject::connect(&app, &QApplication::aboutToQuit, &instance, &SingleInstance::close);

    window.openArgs(args);
    return app.exec();
}
