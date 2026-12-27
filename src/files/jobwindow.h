// SPDX-License-Identifier: GPL-2.0-or-later
// The window for copying, moving and deleting: how far it is, and the questions that come up in between. It comes only if the work takes
// more than a moment. The places and colours are those of Windows.
#pragma once
#include "filejob.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QWidget>
#include <memory>

class Chart;
class QAbstractButton;
class QLabel;
class QThread;

class JobWindow : public QWidget
{
    Q_OBJECT
public:
    JobWindow(FileJob::Kind kind, const QList<FileJob::Task> &tasks);
    ~JobWindow() override;
    const FileJob &job() const { return m_job; }

Q_SIGNALS:
    void finished();

protected:
    void closeEvent(QCloseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void paintEvent(QPaintEvent *) override;

private:
    enum Page { Progress, Names, Problem };
    struct Speed { qint64 ms, items, bytes; double work; };

    bool decide(QList<FileJob::Conflict> &all); // about files with the same names
    FileJob::Answer solve(const FileJob::Trouble &trouble);
    int wait(const QString &title); // until the question is answered. Below zero: cancel
    void turnTo(Page page, int high);
    void clear();
    void appear();
    void tick();
    void showProgress();
    void stop();
    QLabel *line(const QString &text, int x, int baseline, int width, bool large = false);
    void setHeadline(const QString &preparing = {});
    bool byBytes() const { return m_kind == FileJob::Copy || (m_kind == FileJob::Move && m_state.allBytes > 0); }

    const FileJob::Kind m_kind;
    const QByteArray m_from, m_to; // the folders
    FileJob m_job;
    std::unique_ptr<QThread> m_thread;
    FileJob::State m_state{0, 0, 0, 0, true, {}};

    Page m_page = Progress;
    const bool m_together; // all go to the same folder
    bool m_details, m_shown = false;
    QLabel *m_headline = nullptr, *m_percent = nullptr, *m_name = nullptr, *m_time = nullptr, *m_items = nullptr;
    QAbstractButton *m_pause = nullptr, *m_stop = nullptr, *m_more = nullptr;
    Chart *m_chart = nullptr;
    QWidget *m_bar = nullptr;
    QList<QWidget *> m_parts; // of a question
    QEventLoop m_question;

    QTimer m_tick;
    QElapsedTimer m_clock;
    qint64 m_pausedAt = -1, m_lastText = 0;
    QList<Speed> m_speeds; // of the last seconds
    QString m_left;        // how long it still takes
    bool m_paused = false;
    QHash<int, FileJob::Answer> m_always; // by error, for "Do this for all current items"
    QByteArray m_goes; // It cannot go to the bin, so it is being deleted for good.
};
