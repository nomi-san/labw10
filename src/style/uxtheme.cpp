// SPDX-License-Identifier: GPL-2.0-only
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

const Class *open(const QString &name)
{
    static QHash<QString, const Class *> cache;
    if (auto it = cache.constFind(name); it != cache.constEnd())
        return *it;

    Class *c = nullptr;
    QFile f(Labw10::dataPath(QStringLiteral("theme/%1.json").arg(name)));
    if (f.open(QIODevice::ReadOnly)) {
        c = new Class; // lives as long as the program
        const QJsonObject parts = QJsonDocument::fromJson(f.readAll()).object();
        for (auto p = parts.begin(); p != parts.end(); ++p) {
            const int part = p.key().toInt();
            const QJsonObject states = p.value().toObject();
            for (auto s = states.begin(); s != states.end(); ++s) {
                if (s.key() == u"t") {
                    for (const QJsonValue &t : s.value().toArray())
                        c->transitions.insert(part << 16 | t[0].toInt() << 8 | t[1].toInt(), t[2].toInt());
                } else {
                    c->states.insert(part << 8 | s.key().toInt(), parse(s.value().toObject()));
                }
            }
        }
    }
    cache.insert(name, c);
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

static const QPixmap &load(const QString &file, QPixmap &slot)
{
    if (slot.isNull() && !file.isEmpty())
        slot.load(Labw10::dataPath(QStringLiteral("theme/") + file));
    return slot;
}

void draw(QPainter *painter, const State &s, const QRect &r, bool border, bool content)
{
    const QPixmap &pm = load(s.image, s.imagePixmap);
    if (pm.isNull() || r.isEmpty())
        return;

    if (s.sizing == 0) { // true size: centred, and only ever made smaller
        QSize size = pm.size();
        if (size.width() > r.width() || size.height() > r.height())
            size.scale(r.size(), Qt::KeepAspectRatio);
        QRect target(QPoint(), size);
        target.moveTopLeft(r.topLeft() + QPoint((r.width() - size.width()) / 2, (r.height() - size.height()) / 2));
        painter->drawPixmap(target, pm);
        return;
    }

    // Nine pieces: the corners keep their size, the rest stretches.
    const QMargins m = s.sizingMargins;
    int l = m.left(), t = m.top(), rt = m.right(), b = m.bottom();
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
        const QPixmap &g = load(s.glyph, s.glyphPixmap);
        if (!g.isNull())
            painter->drawPixmap(r.x() + (r.width() - g.width()) / 2, r.y() + (r.height() - g.height()) / 2, g);
    }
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
