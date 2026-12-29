// SPDX-License-Identifier: GPL-2.0-or-later
#include "outputs.h"

#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include <wayland-client.h>
#include "wlr-output-management-unstable-v1.h"

QSize ScreenState::room() const
{
    const QSize s = turn == Portrait || turn == PortraitFlipped ? size.transposed() : size;
    return {qRound(s.width() / scale), qRound(s.height() / scale)};
}

const ScreenMode *ScreenInfo::preferred() const
{
    for (const ScreenMode &m : modes)
        if (m.preferred)
            return &m;
    return modes.isEmpty() ? nullptr : &modes.first();
}

const ScreenMode *ScreenInfo::mode(const QSize &size, int refresh) const
{
    const ScreenMode *best = nullptr;
    for (const ScreenMode &m : modes)
        if (m.size == size && (!best || (refresh ? qAbs(m.refresh - refresh) < qAbs(best->refresh - refresh) : m.refresh > best->refresh)))
            best = &m;
    return best;
}

namespace {
struct Mode {
    zwlr_output_mode_v1 *handle;
    ScreenMode info;
    bool gone = false;
};
struct Head {
    zwlr_output_head_v1 *handle;
    ScreenInfo info; // as labwc says
    QList<Mode *> modes;
    Mode *current = nullptr;
    bool varying = false, gone = false;
    bool placed = false; // it got a place by name, see OutputsPrivate::apply()
    bool asleep = false; // labwc says that it is off, but it is only dark because nobody is there

    ScreenState now() const
    {
        ScreenState s = info.now;
        s.on |= asleep;
        if (current)
            s.size = current->info.size, s.refresh = current->info.refresh;
        return s;
    }
};
} // namespace

struct OutputsPrivate {
    Outputs *q;
    zwlr_output_manager_v1 *manager = nullptr;
    uint32_t serial = 0;
    QList<Head *> heads;
    int open = 0; // requests without an answer

    struct Request {
        QHash<QString, ScreenState> wanted;
        std::function<void(bool)> done;
        int tries = 5;
        bool open = false;
        QString varying; // only asks whether this screen could vary its refresh rate
        bool steady = false; // no screen varies it any more
    };

    void publish()
    {
        q->m_screens.clear();
        for (qsizetype i = heads.size() - 1; i >= 0; --i)
            if (heads[i]->gone) {
                qDeleteAll(heads[i]->modes);
                delete heads.takeAt(i);
            }
        for (Head *h : std::as_const(heads)) {
            for (qsizetype i = h->modes.size() - 1; i >= 0; --i)
                if (h->modes[i]->gone)
                    delete h->modes.takeAt(i);
            // Programs do not see a screen any more that is really off.
            const auto seen = QGuiApplication::screens();
            h->asleep = !h->info.now.on && h->current && std::any_of(seen.cbegin(), seen.cend(), [h](const QScreen *s) { return s->name() == h->info.name; });
            h->placed &= h->info.now.on || h->asleep;
            ScreenInfo s = h->info;
            for (const Mode *m : std::as_const(h->modes))
                s.modes << m->info;
            s.now = h->now();
            q->m_screens << s;
        }
        // The numbers of the displays follow this order, so it is the same in every program. labwc begins with the newest one, but only
        // for programs that start later.
        std::sort(q->m_screens.begin(), q->m_screens.end(), [](const ScreenInfo &a, const ScreenInfo &b) {
            const auto rank = [](const ScreenInfo &s) { return s.isVirtual() ? 2 : s.isBuiltIn() ? 0 : 1; };
            return rank(a) != rank(b) ? rank(a) < rank(b) : a.name < b.name;
        });
        Q_EMIT q->changed();
    }

    void apply(Request *r);
    static OutputsPrivate *of(Outputs *o) { return o->d; }
};

template<class T> static T *as(void *data) { return static_cast<T *>(data); }

static const zwlr_output_mode_v1_listener modeListener = {
    .size = [](void *d, zwlr_output_mode_v1 *, int32_t w, int32_t h) { as<Mode>(d)->info.size = {w, h}; },
    .refresh = [](void *d, zwlr_output_mode_v1 *, int32_t mhz) { as<Mode>(d)->info.refresh = mhz; },
    .preferred = [](void *d, zwlr_output_mode_v1 *) { as<Mode>(d)->info.preferred = true; },
    .finished = [](void *d, zwlr_output_mode_v1 *m) { zwlr_output_mode_v1_destroy(m); as<Mode>(d)->gone = true; },
};

static const zwlr_output_head_v1_listener headListener = {
    .name = [](void *d, zwlr_output_head_v1 *, const char *s) { as<Head>(d)->info.name = QString::fromUtf8(s); },
    .description = [](void *d, zwlr_output_head_v1 *, const char *s) { as<Head>(d)->info.description = QString::fromUtf8(s); },
    .physical_size = [](void *d, zwlr_output_head_v1 *, int32_t w, int32_t h) { as<Head>(d)->info.millimeters = {w, h}; },
    .mode = [](void *d, zwlr_output_head_v1 *, zwlr_output_mode_v1 *m) {
        auto *mode = new Mode{m, {}};
        as<Head>(d)->modes << mode;
        zwlr_output_mode_v1_add_listener(m, &modeListener, mode);
    },
    .enabled = [](void *d, zwlr_output_head_v1 *, int32_t on) { as<Head>(d)->info.now.on = on; },
    .current_mode = [](void *d, zwlr_output_head_v1 *, zwlr_output_mode_v1 *m) {
        auto *h = as<Head>(d);
        h->current = nullptr;
        for (Mode *x : std::as_const(h->modes))
            if (x->handle == m)
                h->current = x;
    },
    .position = [](void *d, zwlr_output_head_v1 *, int32_t x, int32_t y) { as<Head>(d)->info.now.at = {x, y}; },
    .transform = [](void *d, zwlr_output_head_v1 *, int32_t t) { as<Head>(d)->info.now.turn = ScreenState::Turn(t & 3); },
    .scale = [](void *d, zwlr_output_head_v1 *, wl_fixed_t s) { as<Head>(d)->info.now.scale = wl_fixed_to_double(s); },
    .finished = [](void *d, zwlr_output_head_v1 *h) { zwlr_output_head_v1_destroy(h); as<Head>(d)->gone = true; },
    .make = [](void *d, zwlr_output_head_v1 *, const char *s) { as<Head>(d)->info.make = QString::fromUtf8(s); },
    .model = [](void *d, zwlr_output_head_v1 *, const char *s) { as<Head>(d)->info.model = QString::fromUtf8(s); },
    .serial_number = [](void *, zwlr_output_head_v1 *, const char *) {},
    .adaptive_sync = [](void *d, zwlr_output_head_v1 *, uint32_t on) { as<Head>(d)->varying = on; },
};

static const zwlr_output_manager_v1_listener managerListener = {
    .head = [](void *d, zwlr_output_manager_v1 *, zwlr_output_head_v1 *head) {
        auto *h = new Head{head, {}, {}};
        as<OutputsPrivate>(d)->heads << h;
        zwlr_output_head_v1_add_listener(head, &headListener, h);
    },
    .done = [](void *d, zwlr_output_manager_v1 *, uint32_t serial) {
        as<OutputsPrivate>(d)->serial = serial;
        as<OutputsPrivate>(d)->publish();
    },
    .finished = [](void *d, zwlr_output_manager_v1 *) { as<OutputsPrivate>(d)->manager = nullptr; },
};

static const wl_registry_listener registryListener = {
    .global = [](void *data, wl_registry *r, uint32_t name, const char *interface, uint32_t version) {
        auto *d = as<OutputsPrivate>(data);
        if (qstrcmp(interface, zwlr_output_manager_v1_interface.name))
            return;
        d->manager = static_cast<zwlr_output_manager_v1 *>(wl_registry_bind(r, name, &zwlr_output_manager_v1_interface, qMin(version, 4u)));
        zwlr_output_manager_v1_add_listener(d->manager, &managerListener, d);
    },
    .global_remove = [](void *, wl_registry *, uint32_t) {},
};

// labwc moves a screen aside as long as it never got a place of its own. Then the same request again puts it right.
static bool inPlace(const OutputsPrivate::Request *r)
{
    for (auto it = r->wanted.cbegin(); it != r->wanted.cend(); ++it)
        if (const ScreenInfo *s = Outputs::instance()->find(it.key()); s && s->now.on && it->on && s->now.at != it->at)
            return false;
    return true;
}

static void finish(OutputsPrivate::Request *r, zwlr_output_configuration_v1 *c, bool ok)
{
    zwlr_output_configuration_v1_destroy(c);
    r->open = false;
    --OutputsPrivate::of(Outputs::instance())->open;
    if (ok && r->varying.isEmpty() && --r->tries > 0) { // the new places arrive a moment later
        QTimer::singleShot(60, Outputs::instance(), [r] {
            if (!inPlace(r))
                return OutputsPrivate::of(Outputs::instance())->apply(r);
            if (r->done)
                r->done(true);
            delete r;
        });
        return;
    }
    if (r->done)
        r->done(ok);
    delete r;
}

static const zwlr_output_configuration_v1_listener resultListener = {
    .succeeded = [](void *d, zwlr_output_configuration_v1 *c) { finish(as<OutputsPrivate::Request>(d), c, true); },
    .failed = [](void *d, zwlr_output_configuration_v1 *c) { finish(as<OutputsPrivate::Request>(d), c, false); },
    .cancelled = [](void *d, zwlr_output_configuration_v1 *c) { // the screens changed in between
        auto *r = as<OutputsPrivate::Request>(d);
        if (--r->tries <= 0)
            return finish(r, c, false);
        zwlr_output_configuration_v1_destroy(c);
        QTimer::singleShot(100, Outputs::instance(), [r] { OutputsPrivate::of(Outputs::instance())->apply(r); });
    },
};

void OutputsPrivate::apply(Request *r)
{
    if (!manager) {
        if (r->done)
            r->done(false);
        delete r;
        return;
    }
    if (!std::exchange(r->open, true)) // it can be the second try
        ++open;
    zwlr_output_configuration_v1 *c = zwlr_output_manager_v1_create_configuration(manager, serial);
    zwlr_output_configuration_v1_add_listener(c, &resultListener, r);

    // labwc changes one screen after the other, and the mouse pointer goes to the closest one whenever its own is gone. It has to end up
    // where somebody sees it. So those that stay come first and virtual displays last, and labwc begins at the end of a request. As soon
    // as a screen gets a place by name, labwc also pushes those aside that never got one, and for labwc only a new place counts. So the
    // first request moves them by a point, and the next one puts them back.
    const auto moves = [r](const Head *h) {
        const auto it = r->wanted.constFind(h->info.name);
        return it != r->wanted.cend() && it->on && (!h->now().on || it->at != h->info.now.at);
    };
    const auto rank = [&moves](const Head *h) { return h->info.isVirtual() ? 0 : moves(h) ? 1 : 2; };
    const bool any = std::any_of(heads.cbegin(), heads.cend(), moves);
    int aside = 0;
    QList<Head *> all = heads;
    std::stable_sort(all.begin(), all.end(), [&rank](const Head *a, const Head *b) { return rank(a) < rank(b); });
    for (Head *h : std::as_const(all)) {
        if (h->gone)
            continue;
        const auto it = r->wanted.constFind(h->info.name);
        ScreenState s = h->now();
        if (it != r->wanted.cend())
            s = *it;
        if (any && s.on && rank(h) == 2 && !h->placed) {
            r->wanted.insert(h->info.name, s);
            s.at.rx() += ++aside;
        }
        h->placed |= s.on && s.at != h->info.now.at;
        if (!s.on) {
            zwlr_output_configuration_v1_disable_head(c, h->handle);
            continue;
        }
        zwlr_output_configuration_head_v1 *e = zwlr_output_configuration_v1_enable_head(c, h->handle);
        const Mode *mode = nullptr;
        for (const Mode *m : h->modes) // the only one of a virtual display is the one that it has now
            if (!m->gone && m->info.size == s.size && (m->info.refresh == s.refresh || !h->info.isVirtual()) && (!mode || qAbs(m->info.refresh - s.refresh) < qAbs(mode->info.refresh - s.refresh)))
                mode = m;
        if (mode)
            zwlr_output_configuration_head_v1_set_mode(e, mode->handle);
        else if (s.size.isValid())
            zwlr_output_configuration_head_v1_set_custom_mode(e, s.size.width(), s.size.height(), s.refresh);
        zwlr_output_configuration_head_v1_set_position(e, s.at.x(), s.at.y());
        zwlr_output_configuration_head_v1_set_transform(e, s.turn);
        zwlr_output_configuration_head_v1_set_scale(e, wl_fixed_from_double(s.scale));
        if (r->steady || r->varying == h->info.name)
            zwlr_output_configuration_head_v1_set_adaptive_sync(e, r->steady ? ZWLR_OUTPUT_HEAD_V1_ADAPTIVE_SYNC_STATE_DISABLED : ZWLR_OUTPUT_HEAD_V1_ADAPTIVE_SYNC_STATE_ENABLED);
        zwlr_output_configuration_head_v1_destroy(e);
    }
    if (r->varying.isEmpty())
        zwlr_output_configuration_v1_apply(c);
    else
        zwlr_output_configuration_v1_test(c); // changes nothing
}

Outputs *Outputs::instance()
{
    static auto *o = new Outputs;
    return o;
}

Outputs::Outputs() : d(new OutputsPrivate{this})
{
    if (auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
        wl_registry_add_listener(wl_display_get_registry(app->display()), &registryListener, d);
}

bool Outputs::isSettled() const { return !m_screens.isEmpty() && !d->open; }

const ScreenInfo *Outputs::find(const QString &name) const
{
    for (const ScreenInfo &s : m_screens)
        if (s.name == name)
            return &s;
    return nullptr;
}

void Outputs::apply(const QHash<QString, ScreenState> &wanted, std::function<void(bool)> done)
{
    d->apply(new OutputsPrivate::Request{wanted, std::move(done)});
}

void Outputs::awake()
{
    if (std::any_of(d->heads.cbegin(), d->heads.cend(), [](const Head *h) { return h->asleep; }))
        apply({});
}

// labwc has one answer for all screens in a request, so it is asked for one after the other.
void Outputs::askVary(qsizetype from, std::function<void(bool)> answer)
{
    while (from < m_screens.size() && !m_screens[from].now.on)
        ++from;
    if (from >= m_screens.size())
        return answer(false);
    auto *r = new OutputsPrivate::Request{{}, [this, from, answer](bool can) { can ? answer(true) : askVary(from + 1, answer); }};
    r->varying = m_screens[from].name;
    d->apply(r);
}

void Outputs::stopVarying()
{
    if (std::none_of(d->heads.cbegin(), d->heads.cend(), [](const Head *h) { return h->varying; }))
        return;
    auto *r = new OutputsPrivate::Request;
    r->steady = true;
    d->apply(r);
}
