#pragma once
#include <QDialog>

class QCheckBox;

class AboutDialog : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(QWidget *parent = nullptr);
};

// Jednokratno obaveštenje pre prvog torrenta. Accepted → korisnik nastavlja.
class TorrentNoticeDialog : public QDialog {
    Q_OBJECT
public:
    explicit TorrentNoticeDialog(QWidget *parent = nullptr);
    bool dontShowAgain() const;

private:
    QCheckBox *m_dontShow;
};
