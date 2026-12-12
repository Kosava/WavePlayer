#pragma once
// Početni ekran — prikazuje se dok nema učitanog medija.
// Kartice i stavke su QFrame-ovi; child QLabel-i imaju WA_TransparentForMouseEvents
// da klik stigne do frame-a.

#include <QFrame>
#include <QHash>
#include <QPair>
#include <QWidget>

class QLabel;
class QVBoxLayout;

class ClickableFrame : public QFrame {
    Q_OBJECT
public:
    using QFrame::QFrame;
signals:
    void clicked();
protected:
    void mousePressEvent(QMouseEvent *e) override;
};

class WelcomeWidget : public QWidget {
    Q_OBJECT
public:
    explicit WelcomeWidget(QWidget *parent = nullptr);
    // progress: ključ (apsolutna putanja / URL) → (pozicija, trajanje)
    void setRecentFiles(const QStringList &paths, const QHash<QString, QPair<double, double>> &progress);

signals:
    void settingsRequested();
    void playlistRequested();
    void openFileRequested();
    void openTorrentRequested();
    void openUrlRequested();
    void fileSelected(const QString &path);
    void clearRecentRequested();

private:
    void clearFileList();
    QVBoxLayout *m_fileList;
    QLabel *m_empty;
};
