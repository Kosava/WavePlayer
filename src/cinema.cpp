#include "cinema.h"
#include "i18n.h"
#include "resumestore.h"
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <QTime>

Cinema::Action Cinema::hit(QPointF pos) const
{
    for (auto it = zones.cbegin(); it != zones.cend(); ++it)
        if (it.value().contains(pos))
            return it.key();
    return None;
}

double Cinema::ratio(Action action, double x) const
{
    const auto r = zones.value(action);
    return r.width() > 0 ? qBound(0., (x - r.left()) / r.width(), 1.) : 0.;
}

// Coordinates and hit regions use the same design grid, anchored to the video bottom.
QImage Cinema::draw(int pixels, int height, double opacity)
{
    zones.clear();
    if (pixels < 1 || height < 1)
        return {};
    const double scale = qMin(height / 480., qBound(pixels / 1600., height / 820., pixels / 760.));
    const double w = pixels / scale, pad = qBound(26., w * .042, 78.);
    QImage image(pixels, qCeil(258 * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(scale, scale);
    p.setOpacity(opacity);
    QColor base(theme.value("bg_primary")), accent(theme.value("accent")), end(theme.value("accent_hover"));
    if (base.lightness() > 100)
        base = base.darker(450);
    QColor ink = parseColor(theme.value("osd_text"));
    if (ink.lightness() < 155)
        ink = Qt::white;
    const QColor soft(242, 244, 250, 195);
    QLinearGradient shadow(0, 0, 0, 258);
    for (const auto &[at, alpha] : QList<QPair<double, int>>{{0, 0}, {.28, 98}, {.66, 222}, {1, 252}}) {
        base.setAlpha(alpha);
        shadow.setColorAt(at, base);
    }
    p.fillRect(QRectF(0, 0, w, 258), shadow);
    auto pill = [&](QRectF rect, QColor color, double radius) {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(rect, radius, radius);
    };
    auto label = [&](QRectF rect, const QString &text, int size, QColor color, int alignment = Qt::AlignCenter,
                     bool bold = false) {
        QFont font("Noto Sans");
        font.setPixelSize(size);
        font.setWeight(bold ? QFont::DemiBold : QFont::Medium);
        p.setFont(font);
        p.setPen(color);
        p.drawText(rect, alignment, QFontMetrics(font).elidedText(text, Qt::ElideRight, int(rect.width())));
    };
    auto svg = [&](QRectF rect, const QString &path, QColor color, bool filled = false) {
        QByteArray xml = QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path d='%1' stroke='%2' "
                                 "stroke-width='1.8' stroke-linejoin='round' stroke-linecap='round' fill='%3'/></svg>")
                             .arg(path, color.name(), filled ? color.name() : "none")
                             .toUtf8();
        QSvgRenderer icon(xml);
        icon.render(&p, rect);
    };
    const int left = Qt::AlignLeft | Qt::AlignVCenter;
    const double right = w - pad;
    const bool preview = duration > 0 && (hover == Timeline || pressed == Timeline);
    const double pos = preview ? fraction * duration : position;
    const QString status = playing ? tx("REPRODUKCIJA") : tx("PAUZA");
    pill({pad, 79, 4, 14}, accent, 2);
    label({pad + 13, 73, w - 2 * pad - 215, 25}, status + (detail.isEmpty() ? "" : "   /   " + detail), 13, soft, left,
          true);
    label({pad, 95, w - 2 * pad - 212, 48}, title, 31, ink, left, true);
    if (!quality.isEmpty()) {
        pill({right - 170, 104, 72, 27}, QColor(255, 255, 255, 38), 6);
        label({right - 170, 104, 72, 27}, quality, 14, ink, Qt::AlignCenter, true);
    }
    label({right - 90, 101, 90, 33}, QTime::currentTime().toString("HH:mm"), 21, ink, Qt::AlignRight | Qt::AlignVCenter);
    const double len = right - pad;
    const double y = 158, h = preview ? 8 : 5;
    if (duration > 0)
        zones[Timeline] = {pad, y - 15, len, 30};
    pill({pad, y - h / 2, len, h}, QColor(255, 255, 255, 62), h / 2);
    if (buffer > 0)
        pill({pad, y - h / 2, len * qBound(0., buffer, 1.), h}, QColor(255, 255, 255, 76), h / 2);
    const double done = duration > 0 ? qBound(0., position / duration, 1.) * len : 0;
    QLinearGradient gradient(pad, 0, pad + done, 0);
    gradient.setColorAt(0, QColor(theme.value("progress_gradient_start")));
    gradient.setColorAt(1, QColor(theme.value("progress_gradient_end")));
    p.setBrush(gradient);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(pad, y - h / 2, done, h), h / 2, h / 2);
    if (duration > 0) {
        p.setBrush(end);
        p.drawEllipse(QPointF(pad + done, y), 6, 6);
    }
    if (preview) {
        const double x = pad + len * fraction, bx = qBound(pad + 50, x, right - 50);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(x, y), 8, 8);
        pill({bx - 48, 28, 96, 36}, QColor(15, 15, 18, 250), 10);
        label({bx - 48, 28, 96, 36}, formatTime(pos), 16, Qt::white, Qt::AlignCenter, true);
    }
    auto button = [&](Action id, double x, const QString &path, const QString &tip, int width = 46) {
        const bool active = hover == id || pressed == id;
        const QRectF box(x - width / 2., 184, width, 46);
        zones[id] = box;
        if (id == Play || active)
            pill(box, id == Play ? (active ? end : accent) : QColor(255, 255, 255, 44), 23);
        const QColor color = id == Play ? (accent.lightness() > 165 ? QColor(Qt::black) : QColor(Qt::white)) : ink;
        if (!path.isEmpty())
            svg({x - 12, 195, 24, 24}, path, color, id == Play);
        if (active && !preview) {
            QFont tipFont("Noto Sans");
            tipFont.setPixelSize(14);
            tipFont.setWeight(QFont::Medium);
            const double half = qMax(136, QFontMetrics(tipFont).horizontalAdvance(tip) + 24) / 2.;
            const double cx = qBound(pad + half - 2, x, right - half + 2);
            pill({cx - half, 133, 2 * half, 35}, QColor(19, 19, 22, 247), 9);
            label({cx - half, 133, 2 * half, 35}, tip, 14, Qt::white);
        }
    };
    button(Play, pad + 23, playing ? "M6 5H9V19H6Z M15 5H18V19H15Z" : "M7 4L19 12L7 20Z", playing ? tx("Pauziraj") : tx("Pusti"));
    for (bool forward : {false, true}) {
        const double x = pad + (forward ? 135 : 81);
        button(forward ? Ahead : Back, x,
               forward ? "M16 2L20 6L16 9 M20 6H11A8 8 0 1 0 20 12" : "M8 2L4 6L8 9 M4 6H13A8 8 0 1 1 4 12",
               forward ? tx("Napred 10 s") : tx("Nazad 10 s"));
        label({x - 10, 200, 20, 18}, "10", 9, ink, Qt::AlignCenter, true);
    }
    const double speaker = pad + 188;
    button(Sound, speaker,
           QString("M3 9H7L12 5V19L7 15H3Z ") +
               (muted ? "M16 10L21 15M21 10L16 15" : "M16 8Q20 12 16 16M19 5Q26 12 19 19"),
           muted ? tx("Uključi zvuk") : tx("Isključi zvuk"));
    double volumeX = pad + 222;
    if (w >= 900) {
        zones[Volume] = {volumeX, 192, 90, 30};
        pill({volumeX, 205, 90, 4}, QColor(255, 255, 255, 70), 2);
        const double level = muted ? 0 : 90. * volume / qMax(1, maxVolume);
        pill({volumeX, 205, level, 4}, accent, 2);
        p.setBrush(ink);
        p.drawEllipse(QPointF(volumeX + level, 207), 5, 5);
        if (hover == Volume || pressed == Volume)
            label({volumeX, 171, 90, 22}, QString::number(volume) + "%", 13, ink);
        volumeX += 115;
    }
    label({volumeX, 188, right - 310 - volumeX, 38}, duration > 0 ? formatTime(pos) + "  /  " + formatTime(duration) : "LIVE", 16,
          soft, left);
    button(Speed, right - 287, "", tx("Brzina"), 64);
    label({right - 318, 187, 62, 40}, QString::number(speed, 'g', 3) + "×", 16, ink, Qt::AlignCenter, true);
    button(Audio, right - 224, "M3 10V14M7 6V18M12 3V21M17 7V17M21 10V14", tx("Audio zapis"));
    button(Captions, right - 174, "M3 5H21V19H3Z M6 11H8M11 11H18M6 15H13M16 15H18", tx("Pronađi titlove"));
    button(List, right - 124, "M4 5H20M4 11H20M4 17H13M17 15L21 18L17 21Z", tx("Plejlista"));
    button(Settings, right - 74, "M4 7H8M12 7H20M4 17H13M17 17H20M8 5H12V9H8ZM13 15H17V19H13Z", tx("Podešavanja"));
    button(Exit, right - 23, "M3 9H9V3M15 3V9H21M21 15H15V21M9 21V15H3", tx("Izađi iz ekrana"));
    p.end();
    for (auto &r : zones)
        r = QRectF(r.x() * scale, r.y() * scale + height - image.height(), r.width() * scale, r.height() * scale);
    return image;
}

QImage InfoCard::draw(const Theme &theme, QSize screen, double opacity) const
{
    if (screen.isEmpty())
        return {};
    const double scale = qMin(screen.width() / 500., qMin(screen.height() / 515., qMax(.81, screen.height() / 850.)));
    QImage image(qCeil(474 * scale), qCeil((resume ? 228 : 336) * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(scale, scale);
    p.translate(22, 22);
    QColor bg(theme.value("bg_primary")), accent(theme.value("accent")), light(theme.value("accent_hover"));
    if (bg.lightness() > 90)
        bg = bg.darker(500);
    const QColor white(250, 250, 252), dim(192, 194, 206);
    const QRectF rect(0, 0, 440, resume ? 194 : 302);
    p.setPen(Qt::NoPen);
    for (int i = 10; i > 0; --i) {
        p.setBrush(QColor(0, 0, 0, 6));
        p.drawRoundedRect(rect.adjusted(-i, -i + 3, i, i + 3), 21 + i, 21 + i);
    }
    QLinearGradient panel(0, 0, 330, 300);
    panel.setColorAt(0, QColor((bg.red() * 4 + accent.red()) / 5, (bg.green() * 4 + accent.green()) / 5,
                               (bg.blue() * 4 + accent.blue()) / 5, 248));
    bg.setAlpha(243);
    panel.setColorAt(.72, bg);
    p.setPen(QPen(QColor(255, 255, 255, 42), 1));
    p.setBrush(panel);
    p.drawRoundedRect(rect, 21, 21);
    auto text = [&](QRectF box, QString value, int size, QColor color, bool bold = false, bool right = false) {
        QFont f("Noto Sans");
        f.setPixelSize(size);
        f.setWeight(bold ? QFont::DemiBold : QFont::Medium);
        p.setFont(f);
        p.setPen(color);
        p.drawText(box, Qt::AlignVCenter | (right ? Qt::AlignRight : Qt::AlignLeft),
                   QFontMetrics(f).elidedText(value, Qt::ElideRight, int(box.width())));
    };
    auto pill = [&](QRectF box, QBrush brush, double radius) {
        p.setBrush(brush);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(box, radius, radius);
    };
    int i = 0;
    for (int h : {8, 16, 23, 13, 7}) {
        pill({24. + i * 5, 32. - h / 2., 3., double(h)}, light, 1.5);
        ++i;
    }
    text({57, 17, 200, 30}, "WAVEPLAYER", 13, white, true);
    pill({291, 17, 125, 29}, QColor(255, 255, 255, 23), 14);
    pill({304, 28, 7, 7}, light, 3.5);
    text({319, 17, 94, 29}, resume ? tx("Nastavak") : playing ? tx("Reprodukcija") : tx("Pauza"), 12, white, true);
    text({24, 52, 285, 40}, title, 24, white, true);
    text({310, 53, 106, 40}, detail, 15, dim, true, true);
    const bool timed = duration > 0;
    const double fraction = timed ? qBound(0., position / duration, 1.) : 0;
    if (resume) {
        text({24, 93, 285, 26}, tx("Nastavljam od ") + formatTime(position), 16, white, true);
        text({312, 93, 104, 26}, QString::number(qRound(fraction * 100)) + "%", 15, dim, true, true);
    } else {
        text({24, 93, 288, 26},
             timed ? formatTime(position) + "  /  " + formatTime(duration) + "     ·     " +
                         QString::number(qRound(fraction * 100)) + "%"
                   : formatTime(position),
             14, dim);
        text({316, 93, 100, 26}, QString::number(speed, 'g', 3) + "×", 15, white, true, true);
    }
    pill({24, 126, 392, 5}, QColor(255, 255, 255, 38), 2.5);
    QLinearGradient fill(24, 0, 416, 0);
    fill.setColorAt(0, accent);
    fill.setColorAt(1, light);
    if (timed && fraction > 0)
        pill({24, 126, 392 * fraction, 5}, fill, 2.5);
    auto row = [&](int index, const QString &name, const QString &value, const QString &path) {
        const double y = 146 + index * 36;
        const auto xml = QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path d='%1' fill='none' "
                                 "stroke='%2' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'/></svg>")
                             .arg(path, light.name());
        QSvgRenderer icon(xml.toUtf8());
        icon.render(&p, {24, y + 8, 20, 20});
        text({55, y, 100, 36}, name, 14, dim);
        text({158, y, 258, 36}, value.isEmpty() ? "—" : value, 15, white, true, true);
    };
    if (resume) {
        text({24, 144, 240, 32}, tx("Preostalo  ") + formatTime(duration - position), 14, dim);
        pill({279, 148, 25, 24}, QColor(255, 255, 255, 32), 6);
        text({286, 148, 18, 24}, "R", 14, white, true);
        text({312, 144, 104, 32}, tx("Od početka"), 14, dim);
    } else {
        row(0, tx("Slika"), video, "M3 4H21V17H3Z M8 21H16M12 17V21");
        row(1, tx("Dekodiranje"), decoder,
            "M5 5H19V19H5Z M9 9H15V15H9Z M9 2V5M15 2V5M9 19V22M15 19V22M2 9H5M2 15H5M19 9H22M19 15H22");
        row(2, tx("Zvuk"), audio, "M3 10V14M7 6V18M12 3V21M17 7V17M21 10V14");
        row(3, tx("Titlovi"), subtitles, "M3 5H21V19H3Z M6 11H8M11 11H18M6 15H13M16 15H18");
    }
    if (opacity < 1) {
        p.resetTransform();
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.fillRect(image.rect(), QColor(0, 0, 0, qRound(255 * opacity)));
    }
    p.end();
    return image;
}
