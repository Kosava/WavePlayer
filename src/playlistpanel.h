#pragma once
// Bočni playlist panel: pretraga, lista, M3U/M3U8 uvoz.
// Putanja svake stavke živi u samoj stavci (UserRole), pa drag-preuređivanje
// ne razdvaja listu od putanja.

#include <QFrame>
#include <QStringList>

class QLabel;
class QListWidget;

class PlaylistPanel : public QFrame {
    Q_OBJECT
public:
    explicit PlaylistPanel(QWidget *parent = nullptr);

    void addPath(const QString &path);
    void clear();
    void setCurrent(int index);
    QString path(int index) const;
    int count() const;

    static QStringList parseM3u(const QString &m3uPath);

signals:
    void itemDoubleClicked(int index);
    void filesAdded(const QStringList &paths);

private:
    void updateInfo();
    void onAddFiles();
    QListWidget *m_list;
    QLabel *m_info;
};
