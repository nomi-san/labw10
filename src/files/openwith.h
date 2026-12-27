// SPDX-License-Identifier: GPL-2.0-or-later
// "How do you want to open this file?", with the measures of Windows
#pragma once
#include <QByteArrayList>
#include <QMimeType>
#include <QSet>
#include <QWidget>

class Button;
class Check;
class QAbstractButton;
class QButtonGroup;
class QVBoxLayout;
class ThinScroll;
struct App;

class OpenWith : public QWidget
{
    Q_OBJECT
public:
    OpenWith(const QByteArrayList &files, const QMimeType &type);

protected:
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void changeEvent(QEvent *) override;
    bool eventFilter(QObject *o, QEvent *e) override; // of the programs in the list

private:
    void section(const QString &title, int before);
    void add(const QList<const App *> &apps);
    void showAll();
    void browse();
    void open();
    void openWith(const App *app);
    void layOut();

    const QByteArrayList m_files;
    const QMimeType m_type;
    QString m_title;
    QWidget *m_list;
    QVBoxLayout *m_rows;
    ThinScroll *m_view;
    QButtonGroup *m_choices;
    QAbstractButton *m_more;
    Check *m_always;
    Button *m_ok;
    QSet<QString> m_shown; // ids of the programs in the list
    bool m_wasActive = false, m_browsing = false;
    int m_most = 0; // how high the window may get
};
