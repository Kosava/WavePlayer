#pragma once
// Podešavanja. Svaki kontrolni widget se pravi preko helpera (check/spin/combo...)
// koji ga odmah veže za config ključ — učitavanje i čuvanje su na jednom mestu.

#include <QDialog>
#include <QHash>
#include <QPoint>
#include <functional>

class Config;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSlider;
class QSpinBox;
class QVBoxLayout;
class QWidget;
class ClickableFrame;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    enum Page { Appearance, Playback, Audio, Video, Subtitles, Streaming, Addons, Interface, Shortcuts, Advanced };
    SettingsDialog(Config &config, QWidget *parent = nullptr, Page startPage = Appearance);

signals:
    void themeChanged(const QString &theme);   // live preview

protected:
    void mousePressEvent(QMouseEvent *e) override;   // frameless — drag
    void mouseMoveEvent(QMouseEvent *e) override;

private:
    // Helperi: widget + vezivanje za config ključ
    QCheckBox *check(const QString &key, bool def, const QString &text = "Omogući");
    QSpinBox *spin(const QString &key, int def, int min, int max, int step, const QString &suffix,
                   const QString &special = {});
    QDoubleSpinBox *dspin(const QString &key, double def, double min, double max, double step,
                          int decimals, const QString &suffix);
    QSlider *slider(const QString &key, int def, int min, int max, int width);
    QComboBox *combo(const QString &key, const QStringList &labels, const QStringList &values, const QString &def);
    QComboBox *indexCombo(const QString &key, const QStringList &labels, int def);
    QLineEdit *edit(const QString &key, const QString &placeholder, bool secret = false);
    QComboBox *textCombo(const QString &key, const QStringList &items, const QString &def, bool editable = true);

    QWidget *appearancePage();
    QWidget *playbackPage();
    QWidget *audioPage();
    QWidget *videoPage();
    QWidget *subtitlesPage();
    QWidget *streamingPage();
    QWidget *addonsPage();
    QWidget *interfacePage();
    QWidget *shortcutsPage();
    QWidget *advancedPage();

    void loadValues(const Config &c);
    void selectTheme(const QString &key);

    Config &m_config;
    QString m_theme;
    QHash<QString, ClickableFrame *> m_themeCards;
    QList<std::function<void(const Config &)>> m_loaders;
    QList<std::function<void(Config &)>> m_savers;
    QPoint m_dragPos;
};
