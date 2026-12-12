#pragma once
// Dijalog za pretragu i preuzimanje titlova. Accepted → downloadedPath() je titl za učitavanje.

#include "subtitlesearch.h"

#include <QDialog>

class Config;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QToolButton;
class QTreeWidget;

class SubtitleSearchDialog : public QDialog {
    Q_OBJECT
public:
    SubtitleSearchDialog(Config &config, const QString &filePath, QWidget *parent = nullptr);
    QString downloadedPath() const { return m_downloaded; }

signals:
    void settingsRequested();   // ⚙ — MainWindow otvara podešavanja na stranici "Dodaci"

private:
    void startSearch();
    void onResults(const SubtitleResults &results);
    void downloadSelected();
    void setBusy(bool busy, const QString &status);
    int selectedIndex() const;
    void updateLangButton();
    void applyColors();
    bool m_languagesChanged = false;

    Config &m_config;
    QString m_filePath;
    QStringList m_langs;   // izabrani jezici (plugins.subtitle_search.languages)
    SubtitleSearch m_search;
    SubtitleResults m_results;
    QString m_downloaded;
    bool m_downloading = false;

    QLineEdit *m_query;
    QToolButton *m_lang;
    QPushButton *m_searchBtn, *m_downloadBtn;
    QLabel *m_providers, *m_status, *m_hash;
    QTreeWidget *m_tree;
    QProgressBar *m_progress;
};
