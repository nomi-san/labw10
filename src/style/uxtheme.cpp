// SPDX-License-Identifier: GPL-2.0-or-later
#include "uxtheme.h"
#include "common/data.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>

namespace Ux {

static QMargins toMargins(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    return {a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt()};
}

static QSize toSize(const QJsonValue &v) { return {v[0].toInt(), v[1].toInt()}; }

static State parse(const QJsonObject &o)
{
    State s;
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QString k = it.key();
        const QJsonValue v = it.value();
        if (k == u"bg") s.background = v.toInt();
        else if (k == u"st") s.sizing = v.toInt();
        else if (k == u"m") { s.sizingMargins = toMargins(v); s.hasSizingMargins = true; }
        else if (k == u"cm") { s.contentMargins = toMargins(v); s.hasContentMargins = true; }
        else if (k == u"ts") s.trueSize = toSize(v);
        else if (k == u"ms") s.minSize = toSize(v);
        else if (k == u"img") s.image = v.toString();
        else if (k == u"glyph") s.glyph = v.toString();
        else if (k.startsWith(u'c')) s.colors.insert(k.mid(1).toInt(), QColor(v.toString()).rgb());
        else if (k.startsWith(u'i') || k.startsWith(u'e')) s.numbers.insert(k.mid(1).toInt(), v.toInt());
    }
    if (const int b = o.value(u"bs").toInt()) // a border-and-fill part stretches inside its border
        s.sizingMargins = {b, b, b, b};
    return s;
}

const Class *open(const QString &name, int dpi)
{
    static QHash<std::pair<QString, int>, const Class *> cache;
    if (auto it = cache.constFind({name, dpi}); it != cache.constEnd())
        return *it;

    Class *c = nullptr;
    const QString folder = Labw10::dataPath(dpi == 96 ? QStringLiteral("theme/") : QStringLiteral("theme/%1/").arg(dpi));
    QFile f(folder + name + QStringLiteral(".json"));
    if (f.open(QIODevice::ReadOnly)) {
        c = new Class; // lives as long as the program
        c->name = name;
        c->folder = folder;
        const QJsonObject parts = QJsonDocument::fromJson(f.readAll()).object();
        for (auto p = parts.begin(); p != parts.end(); ++p) {
            const int part = p.key().toInt();
            const QJsonObject states = p.value().toObject();
            for (auto s = states.begin(); s != states.end(); ++s) {
                if (s.key() == u"t") {
                    for (const QJsonValue &t : s.value().toArray())
                        c->transitions.insert(part << 16 | t[0].toInt() << 8 | t[1].toInt(), t[2].toInt());
                } else {
                    State state = parse(s.value().toObject());
                    state.owner = c;
                    state.key = part << 8 | s.key().toInt();
                    c->states.insert(state.key, state);
                }
            }
        }
    }
    cache.insert({name, dpi}, c);
    return c;
}

bool available()
{
    static const bool ok = open(QStringLiteral("Button")) != nullptr;
    return ok;
}

const State *state(const Class *c, int part, int state)
{
    if (!c)
        return nullptr;
    // States that look like the first one are not stored.
    for (int key : {part << 8 | state, part << 8 | 1, part << 8, 0}) {
        if (auto it = c->states.constFind(key); it != c->states.constEnd())
            return &*it;
    }
    return nullptr;
}

static const QPixmap &load(const State &s, const QString &file, QPixmap &slot)
{
    if (slot.isNull() && !file.isEmpty())
        slot.load(s.owner->folder + file);
    return slot;
}

// Draws into r. factor is how much the pictures have to be resized for the scale of the screen.
static void drawPieces(QPainter *painter, const State &s, const QRect &r, qreal factor, bool border, bool content)
{
    const QPixmap &pm = load(s, s.image, s.imagePixmap);
    if (pm.isNull() || r.isEmpty())
        return;
    const auto sized = [factor](const QSize &z) { return QSize(qRound(z.width() * factor), qRound(z.height() * factor)); };
    const auto centred = [&r](const QSize &z) { return QRect(r.topLeft() + QPoint((r.width() - z.width()) / 2, (r.height() - z.height()) / 2), z); };

    if (s.sizing == 0) { // true size: centred, and only ever made smaller
        QSize size = sized(pm.size());
        // At 150% a 13 px box gets 19 or 20 pixels for a 20 px picture. That is rounding, not a lack of room.
        const int slack = painter->device()->devicePixelRatioF() > 1 ? 1 : 0;
        if (size.width() > r.width() + slack || size.height() > r.height() + slack)
            size.scale(r.size(), Qt::KeepAspectRatio);
        painter->drawPixmap(centred(size), pm);
        return;
    }

    // Nine pieces: the corners keep their size, the rest stretches.
    const QMargins m = s.sizingMargins;
    int l = qRound(m.left() * factor), t = qRound(m.top() * factor), rt = qRound(m.right() * factor), b = qRound(m.bottom() * factor);
    if (l + rt > r.width()) { const int sum = l + rt; l = r.width() * l / sum; rt = r.width() - l; }
    if (t + b > r.height()) { const int sum = t + b; t = r.height() * t / sum; b = r.height() - t; }
    const int dx[] = {r.x(), r.x() + l, r.x() + r.width() - rt, r.x() + r.width()};
    const int dy[] = {r.y(), r.y() + t, r.y() + r.height() - b, r.y() + r.height()};
    const int sx[] = {0, m.left(), pm.width() - m.right(), pm.width()};
    const int sy[] = {0, m.top(), pm.height() - m.bottom(), pm.height()};
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            const bool middle = x == 1 && y == 1;
            if (middle ? !content : !border)
                continue;
            const QRect to(dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y]);
            // Margins that meet in the middle leave nothing to stretch, so repeat the last pixel.
            QRect from(sx[x], sy[y], sx[x + 1] - sx[x], sy[y + 1] - sy[y]);
            if (from.width() <= 0) { from.setLeft(qMax(sx[x] - 1, 0)); from.setWidth(1); }
            if (from.height() <= 0) { from.setTop(qMax(sy[y] - 1, 0)); from.setHeight(1); }
            if (!to.isEmpty())
                painter->drawPixmap(to, pm, from);
        }
    }
    if (content) {
        const QPixmap &g = load(s, s.glyph, s.glyphPixmap);
        if (!g.isNull()) {
            QRect to = centred(sized(g.size()));
            // the upper button of a spin box has a margin above it, which moves the middle half a pixel down
            if (s.owner->name == u"Spin" && s.key >> 8 == 1)
                to.moveTop(r.y() + (r.height() - to.height() + 1) / 2);
            painter->drawPixmap(to, g);
        }
    }
}

// Windows has its own drawings for larger scales. Finds the smallest one that is large enough, or else the largest one.
// Which ones there are depends on the screens of the PC they were taken from.
static const State &forScale(const State &s, qreal scale, qreal &factor)
{
    const State *best = &s;
    int found = 96;
    for (int dpi : {120, 144, 192, 288}) {
        if (found >= qRound(96 * scale))
            break;
        if (const State *larger = state(open(s.owner->name, dpi), s.key >> 8, s.key & 255)) {
            best = larger;
            found = dpi;
        }
    }
    factor = 96 * scale / found;
    return *best;
}

void draw(QPainter *painter, const State &s, const QRect &r, bool border, bool content)
{
    const QTransform device = painter->deviceTransform();
    const qreal scale = device.m11();
    if (device.type() > QTransform::TxScale || scale <= 1.01) {
        drawPieces(painter, s, r, 1, border, content);
        return;
    }
    // Work in the pixels of the screen, so that no edge falls between two of them.
    qreal factor = 1;
    const State &larger = forScale(s, scale, factor);
    const QRectF d = device.mapRect(QRectF(r));
    painter->save();
    painter->setWorldTransform(device.inverted() * painter->worldTransform());
    painter->setRenderHint(QPainter::SmoothPixmapTransform, !qFuzzyCompare(factor, 1));
    drawPieces(painter, larger, QRect(QPoint(qRound(d.left()), qRound(d.top())), QPoint(qRound(d.right()) - 1, qRound(d.bottom()) - 1)),
               factor, border, content);
    painter->restore();
}

} // namespace Ux

HTHEME OpenThemeData(HWND, const wchar_t *name)
{
    // only these three are opened by name
    const QString n = QString::fromWCharArray(name);
    return Ux::open(n == u"TOOLTIP" ? QStringLiteral("Tooltip") : n);
}

HRESULT GetThemePartSize(HTHEME t, HDC, int part, int state, const RECT *, int which, SIZE *size)
{
    const Ux::State *s = Ux::state(t, part, state);
    if (!s)
        return E_FAIL;
    const QSize z = which == TS_TRUE ? s->trueSize : s->minSize;
    *size = {z.width(), z.height()};
    return S_OK;
}

HRESULT GetThemeMargins(HTHEME t, HDC, int part, int state, int prop, const RECT *, MARGINS *m)
{
    const Ux::State *s = Ux::state(t, part, state);
    const bool sizing = prop == 3601; // TMT_SIZINGMARGINS, otherwise TMT_CONTENTMARGINS
    if (!s || !(sizing ? s->hasSizingMargins : s->hasContentMargins))
        return E_FAIL;
    const QMargins v = sizing ? s->sizingMargins : s->contentMargins;
    *m = {v.left(), v.right(), v.top(), v.bottom()};
    return S_OK;
}

HRESULT GetThemeColor(HTHEME t, int part, int state, int prop, COLORREF *c)
{
    const Ux::State *s = Ux::state(t, part, state);
    if (!s || !s->colors.contains(prop)) {
        *c = 0;
        return E_FAIL;
    }
    const QRgb rgb = s->colors.value(prop);
    *c = qRed(rgb) | qGreen(rgb) << 8 | qBlue(rgb) << 16;
    return S_OK;
}

HRESULT GetThemeInt(HTHEME t, int part, int state, int prop, int *v)
{
    const Ux::State *s = Ux::state(t, part, state);
    if (!s || !s->numbers.contains(prop))
        return E_FAIL;
    *v = s->numbers.value(prop);
    return S_OK;
}

HRESULT GetThemeEnumValue(HTHEME t, int part, int state, int prop, int *v)
{
    const Ux::State *s = Ux::state(t, part, state);
    if (s && prop == 4001) { // TMT_BGTYPE
        *v = s->background;
        return s->background < 0 ? E_FAIL : S_OK;
    }
    return GetThemeInt(t, part, state, prop, v);
}

HRESULT GetThemePropertyOrigin(HTHEME t, int part, int state, int prop, PROPERTYORIGIN *origin)
{
    const Ux::State *s = Ux::state(t, part, state);
    *origin = s && (s->colors.contains(prop) || s->numbers.contains(prop)) ? PO_CLASS : PO_NOTFOUND;
    return S_OK;
}

HRESULT GetThemeTransitionDuration(HTHEME t, int part, int from, int to, int, DWORD *ms)
{
    *ms = t ? t->transitions.value(part << 16 | from << 8 | to) : 0;
    return t ? S_OK : E_FAIL;
}

COLORREF GetSysColor(int which) { return which == COLOR_INACTIVECAPTIONTEXT ? 0x999999 : 0; }

int GetSystemMetrics(int which) { return which == SM_CXSIZE ? 36 : 22; }
