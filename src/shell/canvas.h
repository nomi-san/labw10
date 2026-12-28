// SPDX-License-Identifier: GPL-2.0-or-later
// The picture of one window in a buffer of its own. Qt keeps up to five buffers for every window and does not give them back, and for a
// window as large as the screen each one costs 8 to 30 MB. This is one, and a second one only while the picture changes.
#pragma once
#include <QImage>
#include <QPointer>
#include <QRegion>
#include <QTimer>
#include <QWindow>
#include <functional>
#include <memory>

struct wl_buffer;
struct wl_callback;
struct wl_surface;

class Canvas : public QObject
{
    Q_OBJECT
public:
    using Paint = std::function<void(QPainter &, const QRegion &)>; // gets the parts to paint. All places are in pixels of the screen.
    Canvas(QWindow *window, const Paint &paint, QObject *parent);
    ~Canvas();
    static bool possible();
    static wl_surface *surfaceOf(QWindow *window); // null while labwc does not know the window

    void update(const QRegion &parts);   // paints them soon
    const QImage *shown() const { return m_shown ? &m_shown->image : nullptr; }

Q_SIGNALS:
    void painted(); // labwc has the new picture
    void failed();  // the window has to paint in the usual way

protected:
    bool eventFilter(QObject *, QEvent *) override;

private:
    struct Buffer {
        Buffer(Canvas *owner, const QSize &size);
        ~Buffer();
        Canvas *owner;
        wl_buffer *handle = nullptr;
        void *memory = nullptr;
        qsizetype bytes = 0;
        QImage image;
        QRegion old;       // these parts have changed since it was shown
        bool busy = false; // labwc may still read it
    };
    QSize size() const;
    bool fits() const { return !m_shown || m_shown->image.size() == size(); } // the last picture has the present size of the window
    wl_surface *surface() const { return surfaceOf(m_window); }
    void paint();
    void frameDone();

    QPointer<QWindow> m_window;
    Paint m_paint;
    std::unique_ptr<Buffer> m_shown, m_spare;
    wl_surface *m_surface = nullptr; // that m_shown is on
    wl_callback *m_frame = nullptr;  // comes when labwc has drawn the last picture
    QRegion m_dirty;
    QTimer m_soon, m_covered, m_rest;
};
