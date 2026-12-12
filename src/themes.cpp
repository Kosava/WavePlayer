#include "themes.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

static const QJsonObject &themesJson()
{
    static const QJsonObject data = [] {
        QFile f(":/themes.json");
        if (!f.open(QIODevice::ReadOnly)) return QJsonObject{};
        return QJsonDocument::fromJson(f.readAll()).object();
    }();
    return data;
}

Theme getTheme(const QString &name)
{
    const QString key = name == "dark" ? "midnight_red" : name;   // alias iz starih config-a
    Theme t;
    const QJsonObject defaults = themesJson().value("defaults").toObject();
    for (auto it = defaults.begin(); it != defaults.end(); ++it)
        t.insert(it.key(), it.value().toString());
    for (const QJsonValue &v : themesJson().value("themes").toArray()) {
        if (v["key"].toString() != key)
            continue;
        const QJsonObject colors = v["colors"].toObject();
        for (auto it = colors.begin(); it != colors.end(); ++it)
            t.insert(it.key(), it.value().toString());
    }
    return t;   // nepoznata tema → default boje (midnight_red)
}

QList<ThemeInfo> themeList()
{
    QList<ThemeInfo> out;
    for (const QJsonValue &v : themesJson().value("themes").toArray())
        out.append({v["key"].toString(), v["name"].toString(), v["icon"].toString()});
    return out;
}

QColor parseColor(const QString &s)
{
    static const QRegularExpression re(R"(rgba?\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*(?:,\s*([\d.]+))?\s*\))");
    const auto m = re.match(s.trimmed());
    if (m.hasMatch()) {
        double a = m.captured(4).isEmpty() ? 1.0 : m.captured(4).toDouble();
        if (a > 1.0)
            a /= 255.0;   // rgba(0, 0, 0, 180) — alfa u 0-255
        return QColor(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt(), int(a * 255));
    }
    return QColor(s.trimmed());   // Qt sam čita #rgb / #rrggbb / #aarrggbb
}

QString getStylesheet(const QString &themeName)
{
    static const QString tmpl = [] {
        QFile f(":/style.qss");
        if (!f.open(QIODevice::ReadOnly)) return QString{};
        return QString::fromUtf8(f.readAll());
    }();
    const Theme t = getTheme(themeName);

    // {ime} → boja, {rgba:ime} → rgba() (Qt CSS ne čita pouzdano #AARRGGBB), {rgb:ime} → "r, g, b"
    static const QRegularExpression token(R"(\{(rgba:|rgb:)?([a-z_]+)\})");
    QString out;
    qsizetype last = 0;
    for (auto it = token.globalMatch(tmpl); it.hasNext();) {
        const auto m = it.next();
        out += tmpl.mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        const QString value = t.value(m.captured(2));
        const QColor c = parseColor(value);
        if (m.captured(1) == "rgba:")
            out += QString("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alphaF(), 0, 'f', 3);
        else if (m.captured(1) == "rgb:")
            out += QString("%1, %2, %3").arg(c.red()).arg(c.green()).arg(c.blue());
        else
            out += value;
    }
    return out + tmpl.mid(last);
}
