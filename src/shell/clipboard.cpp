// SPDX-License-Identifier: GPL-2.0-or-later
#include "clipboard.h"
#include "common/pipes.h"
#include "common/toplevels.h"

#include <QGuiApplication>
#include <QSet>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <qguiapplication_platform.h>

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <unistd.h>
#include <utility>

extern "C" {
#include "ext-data-control-v1.h"
}

static const QByteArray ours = "application/x-labw10"; // so that we know our own data
static const char *const texts[] = {Copy::text, "text/plain", "UTF8_STRING", "TEXT", "STRING"}; // The same text goes by all these names.

static QThreadPool &pool()
{
    static QThreadPool p;
    return p;
}

static wl_display *display() { return qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display(); }

// Something that is there from us. Two threads use it.
struct Clipboard::Own {
    std::mutex lock;
    Copy copy;
    bool read = false;

    const Copy::Kind *find(const char *type)
    {
        const Copy::Kind *k = copy.find(type);
        const bool text = std::any_of(std::begin(texts), std::end(texts), [type](const char *t) { return !std::strcmp(t, type); });
        return k || !text ? k : copy.find(Copy::text);
    }
};

struct ClipboardEvents {
    static inline const ext_data_control_source_v1_listener source = { // These two run in the thread that gives the data.
        .send = [](void *data, auto *, const char *type, int32_t fd) {
            Clipboard::Own &own = **static_cast<std::shared_ptr<Clipboard::Own> *>(data);
            const std::lock_guard locked(own.lock);
            own.read = true;
            if (const Copy::Kind *k = own.find(type))
                pool().start([fd, data = k->data] { Pipes::write(fd, data.get()); });
            else
                close(fd);
        },
        .cancelled = [](void *data, auto *source) { // Something else is there now.
            ext_data_control_source_v1_destroy(source);
            delete static_cast<std::shared_ptr<Clipboard::Own> *>(data);
        },
    };
    static inline const ext_data_control_offer_v1_listener offer = {.offer = [](void *data, auto *, const char *mime) { static_cast<Clipboard *>(data)->m_kinds << mime; }};
    static inline const ext_data_control_offer_v1_listener ignored = {.offer = [](void *, auto *, const char *) {}};
    static inline const ext_data_control_device_v1_listener device = {
        .data_offer = [](void *data, auto *, ext_data_control_offer_v1 *o) {
            static_cast<Clipboard *>(data)->m_kinds.clear();
            ext_data_control_offer_v1_add_listener(o, &offer, data);
        },
        .selection = [](void *data, auto *, ext_data_control_offer_v1 *o) { static_cast<Clipboard *>(data)->selected(o); },
        .finished = [](void *, auto *) {},
        .primary_selection = [](void *, auto *, ext_data_control_offer_v1 *o) { if (o) ext_data_control_offer_v1_destroy(o); },
    };
    static inline const wl_registry_listener registry = {
        .global = [](void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t) {
            auto *c = static_cast<Clipboard *>(data);
            wl_seat *seat = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->seat();
            if (std::strcmp(interface, ext_data_control_manager_v1_interface.name) || !seat)
                return;
            c->m_manager = static_cast<ext_data_control_manager_v1 *>(wl_registry_bind(r, name, &ext_data_control_manager_v1_interface, 1));
            c->m_device = ext_data_control_manager_v1_get_data_device(c->m_manager, seat);
            ext_data_control_device_v1_add_listener(c->m_device, &device, c);
        },
        .global_remove = [](void *, wl_registry *, uint32_t) {},
    };
    static ext_data_control_source_v1 *make(Clipboard *c, const std::shared_ptr<Clipboard::Own> &own)
    {
        auto *manager = static_cast<ext_data_control_manager_v1 *>(wl_proxy_create_wrapper(c->m_manager));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(manager), c->m_queue);
        ext_data_control_source_v1 *s = ext_data_control_manager_v1_create_data_source(manager);
        wl_proxy_wrapper_destroy(manager);
        ext_data_control_source_v1_add_listener(s, &source, new std::shared_ptr(own));
        for (const Copy::Kind &k : std::as_const(own->copy.kinds)) {
            if (k.type != Copy::text)
                ext_data_control_source_v1_offer(s, k.type.constData());
            else
                for (const char *t : texts)
                    ext_data_control_source_v1_offer(s, t);
        }
        ext_data_control_source_v1_offer(s, ours.constData());
        return s;
    }
};

Clipboard *Clipboard::instance()
{
    static auto *c = new Clipboard;
    return c;
}

Clipboard::Clipboard()
{
    if (!qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
        return;
    // While somebody pastes into the shell itself, Qt waits for the data in the main thread. So another one has to give them.
    m_queue = wl_display_create_queue(display());
    QThread::create([d = display(), queue = m_queue] { while (wl_display_dispatch_queue(d, queue) >= 0); })->start(); // until labwc ends
    wl_registry_add_listener(wl_display_get_registry(display()), &ClipboardEvents::registry, this);
}

void Clipboard::copy(const Copy &copy)
{
    const auto isThere = [&] {
        const std::lock_guard locked(m_own->lock);
        if (m_own->copy.snip != copy.snip || m_own->read)
            return false;
        m_own->copy = copy;
        return true;
    };
    if (copy.snip && m_own && isThere())
        m_last = copy;
    else
        offer(copy);
    Q_EMIT copied(copy);
}

void Clipboard::offer(const Copy &copy)
{
    if (!m_device) {
        qWarning("labwc does not let the shell use the clipboard");
        return;
    }
    ++m_run;
    m_last = copy;
    m_own = std::make_shared<Own>();
    m_own->copy = copy;
    ext_data_control_device_v1_set_selection(m_device, ClipboardEvents::make(this, m_own));
}

void Clipboard::offerMarked(const QByteArray &text)
{
    if (!m_device)
        return;
    const auto own = std::make_shared<Own>();
    own->copy.kinds = {{Copy::text, Copy::ready(text)}};
    ext_data_control_device_v1_set_primary_selection(m_device, ClipboardEvents::make(this, own));
}

void Clipboard::clear()
{
    ++m_run;
    m_last = {};
    if (m_device)
        ext_data_control_device_v1_set_selection(m_device, nullptr);
}

void Clipboard::selected(ext_data_control_offer_v1 *offer)
{
    if (offer) {
        if (!m_kinds.contains(ours)) {
            m_own.reset();
            read(offer);
        }
        ext_data_control_offer_v1_destroy(offer);
    } else if (std::exchange(m_own, {})) { // Ours does not vanish by itself. Somebody has emptied the clipboard on purpose.
        m_last = {};
    } else {
        m_gone = true;
        bringBack();
    }
    if (const bool empty = !offer && !m_own; std::exchange(m_empty, empty) != empty)
        Q_EMIT emptyChanged();
}

// The program is closed. But file managers also empty the clipboard when they have pasted cut files, because these are not there any more.
void Clipboard::bringBack()
{
    if (m_last.kinds.isEmpty())
        return;
    if (!m_last.isCut())
        return offer(m_last);
    QTimer::singleShot(100, this, [this, run = m_run] { // labwc may tell of the closed windows a little later.
        if (run != m_run)
            return;
        const QList<Toplevel *> &windows = Toplevels::instance()->windows();
        if (m_from && std::none_of(windows.begin(), windows.end(), [this](const Toplevel *w) { return w->pid == m_from; }))
            offer(m_last);
        else
            m_last = {};
    });
}

// Reads all kinds that are worth keeping, best first.
void Clipboard::read(ext_data_control_offer_v1 *offer)
{
    const int run = ++m_run;
    const Toplevel *from = Toplevels::instance()->active();
    m_from = from ? from->pid : 0; // 0: the desktop, which is a part of the shell
    m_last = {};
    m_gone = false;
    if (m_kinds.contains("x-kde-passwordManagerHint"))
        return;
    // VMware starts to copy files from the other computer as soon as anybody asks for their names, and only the first one gets them
    // in the right format. It offers exactly these kinds. File managers offer more, except for some that use X11.
    if (QSet(m_kinds.begin(), m_kinds.end()) == QSet<QByteArray>{"x-special/gnome-copied-files", "text/uri-list", Copy::text})
        return;

    struct Part { QByteArray type; int fd; };
    QList<Part> parts;
    const auto take = [&](std::initializer_list<const char *> names, const char *as = nullptr) {
        for (const char *name : names) {
            int p[2];
            if (!m_kinds.contains(name) || pipe2(p, O_CLOEXEC))
                continue;
            ext_data_control_offer_v1_receive(offer, name, p[1]);
            close(p[1]);
            parts << Part{as ? as : name, p[0]};
            return true;
        }
        return false;
    };
    // File managers also send the names of the files as text. Browsers may send the address of a link as such a list.
    const bool files = m_kinds.contains("x-special/gnome-copied-files") || (m_kinds.contains("text/uri-list") && !m_kinds.contains(Copy::html));
    if (files) {
        take({"text/uri-list"});
        take({"x-special/gnome-copied-files"});
        take({"application/x-kde-cutselection"});
    }
    const bool text = take({Copy::text, "UTF8_STRING", "text/plain"}, Copy::text);
    if (!files) {
        take({Copy::html});
        if (!text) // A spreadsheet also sends a picture of its cells.
            take({Copy::png, "image/bmp", "image/jpeg", "image/tiff", "image/webp", "image/gif"});
    }
    if (parts.isEmpty())
        return;
    wl_display_flush(display());
    pool().start([this, run, parts, files] {
        Copy copy;
        copy.files = files;
        qsizetype room = most;
        for (const Part &p : parts) {
            const QByteArray data = room < 0 ? QByteArray() : Pipes::read(p.fd, room, 5);
            if (room < 0)
                close(p.fd);
            room = data.isNull() ? -1 : room - data.size();
            copy.kinds << Copy::Kind{p.type, Copy::ready(data)};
        }
        QMetaObject::invokeMethod(this, [this, run, copy = room < 0 ? Copy() : copy] { arrived(run, copy); });
    });
}

void Clipboard::arrived(int run, const Copy &copy)
{
    if (run != m_run || std::all_of(copy.kinds.begin(), copy.kinds.end(), [](const Copy::Kind &k) { return k.data.get().isEmpty(); }))
        return;
    m_last = copy;
    if (m_gone)
        bringBack();
    Q_EMIT copied(copy);
}
