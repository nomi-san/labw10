// SPDX-License-Identifier: GPL-2.0-or-later
// What Win+V remembers, and for how long
#include "shell/cliphistory.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0;
static void check(bool ok, const char *what)
{
    if (!ok) {
        ++bad;
        std::printf("WRONG: %s\n", what);
    }
}
template <typename Is>
static bool wait(Is is)
{
    QElapsedTimer t;
    for (t.start(); !is() && t.elapsed() < 5000;)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return is();
}

static Copy text(const QByteArray &plain, const QByteArray &html = {})
{
    Copy c{{{Copy::text, Copy::ready(plain)}}};
    if (!html.isEmpty())
        c.kinds << Copy::Kind{Copy::html, Copy::ready(html)};
    return c;
}
static QByteArray png(QSize size, QColor color = Qt::red)
{
    QImage p(size, QImage::Format_RGB32);
    p.fill(color);
    QBuffer b;
    p.save(&b, "PNG");
    return b.data();
}
static Copy picture(const QByteArray &data, uint snip = 0) { return {.kinds = {{Copy::png, Copy::ready(data)}}, .snip = snip}; }

static void put(ClipHistory &h, const Copy &copy)
{
    const quint64 before = h.entries().value(0).number;
    h.add(copy);
    check(wait([&] {
        const ClipHistory::Entry e = h.entries().value(0);
        return e.number != before && e.copy.get(Copy::text) == copy.get(Copy::text) && e.copy.get(Copy::png) == copy.get(Copy::png);
    }), "it arrives");
}
// Everything stays in order, so what was added before is done when this one is there.
static void finish(ClipHistory &h)
{
    static int n = 0;
    put(h, text("last " + QByteArray::number(++n)));
    h.remove(h.entries().constFirst().number);
}
static void putNothing(ClipHistory &h, const Copy &copy)
{
    h.add(copy);
    finish(h);
}
static QByteArray at(const ClipHistory &h, int i) { return h.entries().value(i).copy.get(Copy::text); }

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir dir;
    const QString folder = dir.path() + QStringLiteral("/labw10/clipboard");
    const auto files = [&] { return QDir(folder).entryList(QDir::Files, QDir::Name); };
    {
        ClipHistory h(folder);
        h.add(text("too early"));
        h.setOn(true);
        finish(h);
        check(h.entries().isEmpty(), "nothing at the start");

        put(h, text("one"));
        putNothing(h, text("one"));
        check(h.entries().size() == 1 && at(h, 0) == "one", "the same twice in a row");
        put(h, text("two"));
        put(h, text("one"));
        check(h.entries().size() == 3 && at(h, 0) == "one" && at(h, 1) == "two" && at(h, 2) == "one", "the same with something between");
        put(h, text("one", "<b>one</b>"));
        check(h.entries().size() == 4 && h.entries().constFirst().copy.has(Copy::html), "the same with formatting");
        putNothing(h, text(""));
        Copy list = text("/home/anna/a.txt");
        list.files = true;
        putNothing(h, list);
        putNothing(h, picture("no picture"));
        putNothing(h, {{{"image/bmp", Copy::ready("BM")}}});
        check(h.entries().size() == 4, "nothing, files and broken pictures are left out");

        put(h, text("\r\n \n\t  first\tline \r\n\n\n  second\n third\nfourth\n"));
        check(h.entries().constFirst().text == u"first line\nsecond\nthird", "the first lines");
        put(h, text(QByteArray(10000, 'x') + "\nmore"));
        check(h.entries().constFirst().text.size() == 4000 && h.entries().constFirst().size == 10005, "a long line");
        put(h, text(QByteArray("ends with nothing\0", 18)));
        check(h.entries().constFirst().text == u"ends with nothing", "a zero at the end");

        const std::pair<QSize, QSizeF> sizes[] = {{{60, 40}, {60, 40}}, {{400, 300}, {80, 60}}, {{900, 120}, {220, 29.33}}, {{220, 60}, {220, 60}}, {{3000, 1}, {220, 1}}};
        for (const auto &[size, shown] : sizes) {
            put(h, picture(png(size)));
            const QSizeF is = h.entries().constFirst().picture.deviceIndependentSize();
            check(h.entries().constFirst().text.isEmpty() && qAbs(is.width() - shown.width()) < 1 && qAbs(is.height() - shown.height()) < 1, "the size of a picture");
        }
        h.clear();
        check(h.entries().isEmpty() && files().isEmpty(), "all is cleared");
    }
    {
        ClipHistory h(folder);
        h.setOn(true);
        put(h, text("pinned", "<i>pinned</i>"));
        h.setPinned(h.entries().constFirst().number, true);
        for (int i = 1; i <= 30; ++i)
            put(h, text(QByteArray::number(i)));
        check(h.entries().size() == 25 && at(h, 0) == "30" && at(h, 23) == "7" && at(h, 24) == "pinned", "25 entries, and what is pinned stays");
        check(files().size() == 2 && files()[0].endsWith(u".html") && files()[1].endsWith(u".txt"), "the files of a formatted text");
        const auto only = QFile::ReadOwner | QFile::WriteOwner, me = only | QFile::ReadUser | QFile::WriteUser;
        check(QFileInfo(folder).permissions() == (me | QFile::ExeOwner | QFile::ExeUser) && QFileInfo(folder + u'/' + files()[0]).permissions() == me, "nobody else can read them");

        put(h, text(QByteArray(20 << 20, 'a')));
        put(h, text(QByteArray(20 << 20, 'b')));
        check(h.entries().size() == 25 && at(h, 1).startsWith('a'), "two large ones");
        put(h, text(QByteArray(20 << 20, 'c')));
        check(h.entries().size() == 3 && at(h, 0).startsWith('c') && at(h, 1).startsWith('b') && at(h, 2) == "pinned", "the oldest ones make room");
        put(h, text(QByteArray(ClipHistory::room, 'd')));
        check(h.entries().size() == 2 && at(h, 0).startsWith('d') && at(h, 1) == "pinned", "the newest one always stays");

        // a snip that is marked twice, and pinned before the second time
        const QByteArray one = png({100, 50}, Qt::red), two = png({100, 50}, Qt::green), three = png({80, 50}, Qt::blue);
        put(h, picture(one, 7));
        put(h, text("between"));
        put(h, picture(two, 7));
        check(h.entries().size() == 3 && h.entries()[0].copy.get(Copy::png) == two && at(h, 1) == "between", "one entry for a snip, on top");
        const quint64 number = h.entries().constFirst().number;
        h.setPinned(number, true);
        put(h, text("after it"));
        put(h, picture(three, 7));
        check(h.entries()[0].pinned && h.entries()[0].copy.get(Copy::png) == three && !h.find(number) && at(h, 1) == "after it" && at(h, 2) == "between", "it stays pinned");
        put(h, picture(one, 8));
        check(!h.entries()[0].pinned && h.entries()[1].pinned, "another snip");
        h.clear();
        finish(h);
        check(h.entries().size() == 2 && files().size() == 3 && QFileInfo(folder + u'/' + files()[2]).size() == three.size(), "what is pinned is not cleared");
        h.setPinned(h.entries()[1].number, false);
        finish(h);
        check(h.entries().size() == 2 && files().size() == 1 && files()[0].endsWith(u".png"), "not pinned any more");
        h.setPinned(h.entries()[1].number, true);
        finish(h);
    }
    for (const char *name : {"notes.txt", "12.exe", "13.png", "14"}) {
        QFile f(folder + u'/' + QLatin1String(name));
        check(f.open(QFile::WriteOnly) && f.write("other") == 5, "a file of somebody else");
    }
    {
        ClipHistory h(folder);
        h.setOn(true);
        check(wait([&] { return h.entries().size() == 2; }) && !h.entries()[0].picture.isNull() && at(h, 1) == "pinned" && h.entries()[1].copy.get(Copy::html) == "<i>pinned</i>"
              && h.entries()[0].pinned && h.entries()[1].pinned && h.entries()[0].number > h.entries()[1].number, "they are there after signing in again");
        put(h, text("new"));
        check(h.entries().size() == 3 && !h.entries()[0].pinned, "with something new");

        std::promise<QByteArray> later;
        h.add({{{Copy::text, later.get_future().share()}}});
        h.setOn(false);
        check(!h.isOn() && h.entries().isEmpty(), "turned off");
        later.set_value("still on its way");
        h.add(text("after it was turned off"));
        h.setOn(true);
        finish(h);
        check(h.entries().size() == 2 && at(h, 1) == "pinned", "turned on again");
        for (const quint64 n : {h.entries()[0].number, h.entries()[1].number})
            h.remove(n);
        finish(h);
        check(h.entries().isEmpty() && files() == QStringList({QStringLiteral("12.exe"), QStringLiteral("13.png"), QStringLiteral("14"), QStringLiteral("notes.txt")}), "pinned ones are removed, and nothing else");
    }
    std::printf("%d wrong\n", bad);
    return bad;
}
