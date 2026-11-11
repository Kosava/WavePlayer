#pragma once
// Prozor medijske biblioteke: kategorije, pretraga, dodaj folder, omiljeno, pusti.

#include <QDialog>

class MediaLibrary;
class QLineEdit;
class QListWidget;
class QLabel;

class LibraryDialog : public QDialog {
    Q_OBJECT
public:
    LibraryDialog(MediaLibrary &library, QWidget *parent = nullptr);

signals:
    void playRequested(const QString &path);

private:
    void refresh();
    QString selectedPath() const;

    MediaLibrary &m_lib;
    QListWidget *m_categories, *m_items;
    QLineEdit *m_search;
    QLabel *m_info;
};
