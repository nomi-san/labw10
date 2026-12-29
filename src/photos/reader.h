// SPDX-License-Identifier: GPL-2.0-or-later
// Reads picture files in the background, and the next one before it is needed
#pragma once
#include <QFile>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QObject>
#include <QThreadPool>
#include <atomic>
#include <future>
#include <memory>

// The pictures of a file that moves, one after another. Only one thread at a time may use it.
class Film
{
public:
    struct Frame {
        QImage picture; // nothing after the last one
        int time = 0;   // how long it can be seen, in ms
    };
    explicit Film(const QByteArray &file);
    Frame next();
    bool moves(); // It has more than one.
    std::atomic<int> turns = 0; // by 90 degrees each

private:
    const QByteArray m_name;
    std::unique_ptr<QFile> m_file;
    std::unique_ptr<QImageReader> m_reader;
    int m_again = -1; // how often it still starts again, or -1 for always
};

struct Picture {
    QByteArray file; // Names are bytes, because they need not be valid text.
    QImage image;    // upright, and with the colours that screens have (sRGB)
    QImage copy;     // the same in the size that it has in the window, if that is smaller
    QString trouble; // why there is no image
    QByteArray format; // "jpeg", "png" and so on
    qint64 bytes = 0, changed = 0; // of the file: how large it is, and when it was written, in ns
    std::shared_ptr<Film> film;    // if it moves

    static std::pair<qint64, qint64> stateOf(const QByteArray &file); // these two numbers
};

class Reader : public QObject
{
    Q_OBJECT
public:
    explicit Reader(QObject *parent);
    ~Reader() override;

    // room: how large the picture can be in the window, in pixels of the screen
    void setRoom(const QSize &room) { m_room = room; }
    void want(const QByteArray &file); // "ready" follows, at once if it was read ahead
    void prepare(const QByteArray &file); // will be needed next. All others but this one and the last wanted ones are forgotten.
    void forget(const QByteArray &file);  // The file has changed.
    void keep(const Picture &picture);    // It has changed in the window.
    // While this work goes on, nobody reads the file.
    void wait(const QByteArray &file, const std::shared_future<void> &work) { m_work.insert(file, work); }

    static Picture read(const QByteArray &file, const QSize &room); // Can take a while.
    static QImage forScreen(QImage picture); // with 8 bits for each colour, in those that screens have

Q_SIGNALS:
    void ready(const Picture &picture);

private:
    struct Entry {
        std::shared_ptr<std::atomic<bool>> wanted;
        Picture picture; // without a name until it is there
    };
    void start(const QByteArray &file, int priority);
    void tidy();
    QHash<QByteArray, Entry> m_all;
    QHash<QByteArray, std::shared_future<void>> m_work;
    QByteArray m_wanted, m_before, m_next;
    QSize m_room;
    QThreadPool m_pool;
};
