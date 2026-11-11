#pragma once
// Metapodaci filma/serije sa TMDb: backdrop sa gradijentom, poster, ocena, opis, glumci.

#include "tmdb.h"

#include <QDialog>
#include <QPixmap>

class Config;
class QLabel;
class QPushButton;
class QFrame;

class TmdbDialog : public QDialog {
    Q_OBJECT
public:
    TmdbDialog(const Config &config, const QString &filePath, QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void showMetadata(const MediaMetadata &m);
    void onImage(const QString &url, const QByteArray &data);
    void updateBackdrop();

    TmdbClient m_tmdb;
    MediaMetadata m_meta;
    QString m_filePath;
    QPixmap m_backdrop;
    QString m_bgColor, m_border;

    QFrame *m_backdropFrame;
    QLabel *m_backdropLabel, *m_poster, *m_title, *m_genres, *m_rating, *m_runtime, *m_overview, *m_director,
        *m_cast, *m_loading;
    QPushButton *m_imdbBtn, *m_tmdbBtn;
};
