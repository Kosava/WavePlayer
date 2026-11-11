#pragma once
// YouTube pretraga, URL i playliste (port youtube_dialog.py).
// Kvalitet se čuva u plugins.youtube.default_quality; glavni prozor ga postavlja na mpv pre puštanja.

#include <QDialog>

class Config;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTabWidget;
class YouTube;
struct YtResult;

class YouTubeDialog : public QDialog {
    Q_OBJECT
public:
    YouTubeDialog(Config &config, QWidget *parent = nullptr);
    QString qualityFormat() const;
    QString qualityLabel() const;

signals:
    void playRequested(const QString &url);
    void addRequested(const QStringList &urls);

private:
    void startSearch();
    void loadPlaylist();
    void onUrlAction();
    void play(const QString &url);
    void add(const QStringList &urls, QLabel *info);
    void onPlay();
    void onAdd();
    static QStringList selectedUrls(QListWidget *list);

    Config &m_config;
    YouTube *m_search, *m_playlist;
    QTabWidget *m_tabs;
    QComboBox *m_quality;
    QPushButton *m_playBtn, *m_addBtn, *m_searchBtn, *m_loadBtn, *m_addAllBtn;
    QLineEdit *m_searchEdit, *m_urlEdit;
    QListWidget *m_searchList, *m_playlistList;
    QProgressBar *m_searchProgress, *m_urlProgress;
    QLabel *m_searchInfo, *m_urlInfo;
};
