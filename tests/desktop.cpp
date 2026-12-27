// SPDX-License-Identifier: GPL-2.0-or-later
// Checks the grid of the desktop icons against numbers measured in Windows 10, how names are broken, and that icons keep their places.
// Prints what is wrong and returns how many checks failed.
#include "../src/shell/deskgrid.h"
#include "../src/shell/deskplaces.h"
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <cstdio>

static int failed;
static void check(const char *what, const QString &is, const QString &should)
{
    if (is == should)
        return;
    ++failed;
    printf("%s: %s, but should be %s\n", what, qPrintable(is), qPrintable(should));
}

static QString said(const QList<DeskPlaces::Spot> &spots)
{
    QStringList all;
    for (const DeskPlaces::Spot &s : spots)
        all << (s.room < 0 ? QStringLiteral("-") : QStringLiteral("%1:%2,%3").arg(s.room).arg(s.cell.x(), 0, 'g', 4).arg(s.cell.y(), 0, 'g', 4));
    return all.join(u' ');
}

static void places()
{
    using Rooms = QList<DeskPlaces::Room>;
    const Rooms both{{QStringLiteral("A"), {3, 3}}, {QStringLiteral("B"), {2, 2}}}, one{{QStringLiteral("A"), {3, 3}}};
    const auto names = [](const char *s) { return QString::fromLatin1(s).split(u' ', Qt::SkipEmptyParts); };
    const QTemporaryDir dir;
    DeskPlaces p;
    p.load(dir.filePath(QStringLiteral("x.json")));
    check("before it settles", said(p.arrange(names("a b"), Rooms{{QStringLiteral("A"), {3, 1}}})), QStringLiteral("0:0,0 0:1,0"));
    p.settle();
    check("new ones, column by column", said(p.arrange(names("a b c d"), both)), QStringLiteral("0:0,0 0:0,1 0:0,2 0:1,0"));
    p.put(QStringLiteral("b"), {1, {1, 1}}, both);
    p.put(QStringLiteral("d"), {0, {2, 2}}, both);
    check("moved", said(p.arrange(names("a b c d"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:2,2"));
    check("the first gap", said(p.arrange(names("a b c d e"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:2,2 0:0,1"));
    check("a screen is gone", said(p.arrange(names("a b c d e"), one)), QStringLiteral("0:0,0 0:1,1 0:0,2 0:2,2 0:0,1"));
    check("and back", said(p.arrange(names("a b c d e"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:2,2 0:0,1"));
    check("larger icons", said(p.arrange(names("a b c d e"), Rooms{{QStringLiteral("A"), {2, 2}}, both[1]})), QStringLiteral("0:0,0 1:1,1 0:1,1 0:1,0 0:0,1"));
    check("no room", said(p.arrange(names("a b c d e f"), Rooms{{QStringLiteral("A"), {1, 2}}})), QStringLiteral("0:0,0 - - - 0:0,1 -"));
    check("the other one is the main screen", said(p.arrange(names("a b"), Rooms{both[1], both[0]})), QStringLiteral("0:0,0 0:1,1"));
    check("a file is gone", said(p.arrange(names("a b c d"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:2,2"));
    check("and comes back", said(p.arrange(names("a b c d e"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:2,2 0:0,1"));
    p.rename(QStringLiteral("d"), QStringLiteral("x"));
    check("a new name", said(p.arrange(names("a b c e x"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:0,1 0:2,2"));
    p.arrange(names("a"), both, false);
    p.save();
    DeskPlaces again;
    again.load(dir.filePath(QStringLiteral("x.json")));
    check("after signing in again", said(again.arrange(names("a b c e x"), both)), QStringLiteral("0:0,0 1:1,1 0:0,2 0:0,1 0:2,2"));
}

// Between the cells of the grid
static void anywhere()
{
    using Rooms = QList<DeskPlaces::Room>;
    const Rooms one{{QStringLiteral("A"), {3, 3}, {0.4, 0.2}}}, small{{QStringLiteral("A"), {2, 2}}}, both{one[0], {QStringLiteral("B"), {2, 2}}};
    const auto names = [](const char *s) { return QString::fromLatin1(s).split(u' ', Qt::SkipEmptyParts); };
    const QTemporaryDir dir;
    DeskPlaces p;
    p.load(dir.filePath(QStringLiteral("x.json")));
    p.settle();
    const auto all = [&](const Rooms &r, const char *icons = "a b c d") { return said(p.arrange(names(icons), r, true, DeskPlaces::Free)); };
    check("new ones stand in the grid", all(one), QStringLiteral("0:0,0 0:0,1 0:0,2 0:1,0"));
    p.put(QStringLiteral("a"), {0, {1.25, 0.5}}, one);
    p.put(QStringLiteral("b"), {0, {1.5, 0.75}}, one);
    p.put(QStringLiteral("c"), {0, {2.4, 2.2}}, one);
    check("on top of each other, and in the last corner", all(one), QStringLiteral("0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 0:1,0"));
    check("new ones keep clear of them", all(one, "a b c d e f g h"), QStringLiteral("0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 0:1,0 0:0,0 0:0,1 0:0,2 0:1,2"));
    check("larger icons", all(small), QStringLiteral("0:0,0 0:0,1 0:1,1 0:1,0"));
    check("and small ones again", all(one), QStringLiteral("0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 0:1,0"));
    p.put(QStringLiteral("d"), {1, {0.5, 0.5}}, both);
    check("another screen", all(both), QStringLiteral("0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 1:0.5,0.5"));
    check("it is gone", all(one), QStringLiteral("0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 0:0,0"));
    p.save();
    DeskPlaces again;
    again.load(dir.filePath(QStringLiteral("x.json")));
    check("after signing in again", said(again.arrange(names("a b c d"), both, true, DeskPlaces::Free)), QStringLiteral("0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 1:0.5,0.5"));
    check("before it settles the grid changes nothing", said(again.arrange(names("a b c d"), both)) + u' ' + said(again.arrange(names("a b c d"), both, true, DeskPlaces::Free)),
        QStringLiteral("0:1,0 0:1,1 0:2,2 1:0,0 0:1.25,0.5 0:1.5,0.75 0:2.4,2.2 1:0.5,0.5"));
    check("the grid is switched on", said(p.arrange(names("a b c d"), one)), QStringLiteral("0:1,0 0:1,1 0:2,2 0:0,0"));
    check("which is for good, but not for a guest", all(both), QStringLiteral("0:1,0 0:1,1 0:2,2 1:0.5,0.5"));

    const QList<QPointF> taken{{0, 0}, {0.5, 1.5}};
    const auto near = [&](double x, double y, bool aligned) { return said({{0, DeskPlaces::nearest({x, y}, one[0], taken, aligned)}}); };
    check("a free place", near(1.5, 0.25, false), QStringLiteral("0:1.5,0.25"));
    check("in the grid", near(1.6, 0.25, true), QStringLiteral("0:2,0"));
    check("not free", near(0.5, 0.25, false), QStringLiteral("0:1,0"));
    check("everything is full", said({{0, DeskPlaces::nearest({0.2, 0.2}, {QStringLiteral("A"), {1, 1}}, taken, true)}}), QStringLiteral("0:0.2,0.2"));
}

// Without gaps, and in a chosen order
static void inOrder()
{
    using Rooms = QList<DeskPlaces::Room>;
    const Rooms both{{QStringLiteral("A"), {3, 3}}, {QStringLiteral("B"), {2, 2}}}, one{{QStringLiteral("A"), {3, 3}}};
    const auto names = [](const char *s) { return QString::fromLatin1(s).split(u' ', Qt::SkipEmptyParts); };
    DeskPlaces p;
    p.settle();
    p.arrange(names("a b c d"), both);
    p.put(QStringLiteral("b"), {1, {1, 1}}, both);
    p.put(QStringLiteral("d"), {0, {2, 2}}, both);
    check("gaps are closed", said(p.arrange(names("a b c d"), both, true, DeskPlaces::Close)), QStringLiteral("0:0,0 1:0,0 0:0,1 0:0,2"));
    check("new ones at the end", said(p.arrange(names("a aa b c d"), both, true, DeskPlaces::Close)), QStringLiteral("0:0,0 0:1,0 1:0,0 0:0,1 0:0,2"));
    check("one less", said(p.arrange(names("aa b c d"), both, true, DeskPlaces::Close)), QStringLiteral("0:0,2 1:0,0 0:0,0 0:0,1"));
    check("larger icons keep the order", said(p.arrange(names("aa b c d"), Rooms{{QStringLiteral("A"), {3, 2}}, both[1]}, true, DeskPlaces::Close)), QStringLiteral("0:1,0 1:0,0 0:0,0 0:0,1"));
    check("a guest comes last", said(p.arrange(names("aa b c d"), one, true, DeskPlaces::Close)), QStringLiteral("0:0,2 0:1,0 0:0,0 0:0,1"));
    check("and goes home", said(p.arrange(names("aa b c d"), both, true, DeskPlaces::Close)), QStringLiteral("0:0,2 1:0,0 0:0,0 0:0,1"));
    check("no room", said(p.arrange(names("aa b c d"), Rooms{{QStringLiteral("A"), {1, 2}}, {QStringLiteral("B"), {1, 1}}}, true, DeskPlaces::Close)), QStringLiteral("- 1:0,0 0:0,0 0:0,1"));
    p.sort(names("d c b aa"), both);
    check("sorted", said(p.arrange(names("aa b c d"), both)), QStringLiteral("0:0,2 1:0,0 0:0,1 0:0,0"));
    p.put(QStringLiteral("aa"), {1, {0, 1}}, both);
    p.sort(names("aa b c d"), both);
    check("each on its screen", said(p.arrange(names("aa b c d"), both)), QStringLiteral("1:0,0 1:0,1 0:0,0 0:0,1"));
}

int main(int argc, char **argv)
{
    const QGuiApplication app(argc, argv);
    // icons of this size: width and height of a cell, height of the strip with the picture
    for (const auto &[size, w, h, strip] : {std::tuple(30, 75, 80, 34), std::tuple(32, 75, 82, 36), std::tuple(48, 75, 98, 52), std::tuple(64, 75, 115, 68), std::tuple(96, 105, 148, 100)}) {
        const DeskGrid g(size, 1);
        check("grid", QStringLiteral("%1: %2x%3, %4").arg(size).arg(g.cell.width()).arg(g.cell.height()).arg(g.icon + 2 * g.above), QStringLiteral("%1: %2x%3, %4").arg(size).arg(w).arg(h).arg(strip));
    }
    QStringList up, down;
    for (int s = 48; s < 256; up << QString::number(s = DeskGrid::next(s, true))) {}
    for (int s = 48; s > 16; down << QString::number(s = DeskGrid::next(s, false))) {}
    check("mouse wheel up", up.first(6).join(u' '), QStringLiteral("53 59 66 73 81 90"));
    check("mouse wheel down", down.first(6).join(u' '), QStringLiteral("43 39 35 32 29 26"));
    places();
    anywhere();
    inOrder();

    QFont font;
    font.setPixelSize(12);
    const QFontMetricsF m(font);
    const DeskGrid g(48, 1);
    const auto widest = [&](const QStringList &lines) {
        qreal w = 0;
        for (const QString &l : lines)
            w = qMax(w, m.horizontalAdvance(l));
        return w;
    };
    QRandomGenerator r(1);
    for (int n = 0; n < 5000; ++n) {
        QString name;
        for (int i = 0, k = 1 + r.bounded(60); i < k; ++i)
            name += u"abcdefghiWm.-_ äß日本"[r.bounded(20)];
        const DeskGrid::Parts whole = g.parts(name, m, true), two = g.parts(name, m, false);
        const auto bare = [](QString s) { return s.remove(u' '); };
        if (bare(whole.lines.join(QString())) != bare(name) || (whole.lines.size() > 1 && widest(whole.lines) > g.cell.width()) || two.lines.size() > 2
            || (widest(two.lines) > widest(whole.lines) && widest(two.lines) > m.horizontalAdvance(QStringLiteral("W...")))) {
            ++failed;
            printf("name \"%s\": %s | %s\n", qPrintable(name), qPrintable(whole.lines.join(u'/')), qPrintable(two.lines.join(u'/')));
            break;
        }
    }
    printf(failed ? "%d checks failed\n" : "all right\n", failed);
    return failed;
}
