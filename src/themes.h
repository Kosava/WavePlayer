#pragma once
// Teme — boje žive u resources/themes.json, stylesheet šablon u resources/style.qss.

#include <QColor>
#include <QHash>
#include <QString>
#include <QStringList>

using Theme = QHash<QString, QString>;   // ime boje → "#rrggbb" ili "rgba(...)"

struct ThemeInfo {
    QString key, name, icon;
};

Theme getTheme(const QString &name);
QList<ThemeInfo> themeList();             // redosled kao u settings-u
QString getStylesheet(const QString &themeName);
QColor parseColor(const QString &s);      // "#rgb", "#rrggbb", "#aarrggbb", "rgba(r, g, b, a)"
