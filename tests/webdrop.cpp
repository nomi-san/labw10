// SPDX-License-Identifier: GPL-2.0-or-later
// Links and pictures from browsers. The samples are what Firefox 140 and Chromium 143 gave in December 2026.
#include "common/fileclip.h"
#include "common/webdrop.h"

#include <QCoreApplication>
#include <QMimeData>
#include <cstdio>

static int bad = 0;
static void check(const char *what, const QString &is, const QString &should)
{
    if (is == should)
        return;
    ++bad;
    std::printf("WRONG: %s: %s, but should be %s\n", what, qPrintable(is), qPrintable(should));
}

using Formats = QList<std::pair<const char *, QByteArray>>;
// The one of Qt itself reads and writes addresses again. What comes from other programs stays as it is.
class Offer : public QMimeData
{
public:
    QMap<QString, QByteArray> all;
    QStringList formats() const override { return all.keys(); }
    bool hasFormat(const QString &format) const override { return all.contains(format); }

protected:
    QVariant retrieveData(const QString &format, QMetaType) const override { return all.value(format); }
};
static QByteArray wide(const QString &s) { return {reinterpret_cast<const char *>(s.utf16()), s.size() * 2}; }

static QString said(const Formats &formats)
{
    Offer data;
    for (const auto &[name, value] : formats)
        data.all.insert(QString::fromUtf8(name), value);
    const WebDrop d = WebDrop::read(&data);
    const char *kinds[] = {"nothing", "link", "picture"};
    return QStringLiteral("%1 | %2 | %3 | %4 | %5").arg(QLatin1StringView(kinds[WebDrop::of(&data)]), d.address, d.title, d.name, QString::fromUtf8(d.file.isEmpty() ? d.picture : "file " + d.file));
}

int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    const Formats firefox{{"text/uri-list", "https://example.com/some/page?x=1&y=2\r\n"}, {"_NETSCAPE_URL", "https://example.com/some/page?x=1&y=2\nA link: \"Gr\xc3\xbc\xc3\x9f" "e\" / other"},
        {"text/x-moz-url-data", wide(QStringLiteral("https://example.com/some/page?x=1&y=2"))}, {"text/x-moz-url-desc", wide(QStringLiteral("A link: \"Grüße\" / other"))}, {"text/plain", "https://example.com/some/page?x=1&y=2"}};
    check("a link from Firefox", said(firefox), QStringLiteral("link | https://example.com/some/page?x=1&y=2 | A link: \"Grüße\" / other |  | "));
    check("a link from Chromium", said({{"text/uri-list", "https://example.com/some/page?x=1&y=2\nA link: \"Gr\xc3\xbc\xc3\x9f" "e\" / other\r\n"}, {"text/plain", "https://example.com/some/page?x=1&y=2"}}),
        QStringLiteral("link | https://example.com/some/page?x=1&y=2 | A link: \"Grüße\" / other |  | "));
    check("without a title", said({{"text/uri-list", "http://example.com/\r\n"}}), QStringLiteral("link | http://example.com/ |  |  | "));
    check("the address is the title", said({{"text/uri-list", "http://example.com/\nhttp://example.com/\r\n"}}), QStringLiteral("link | http://example.com/ |  |  | "));
    check("a long title", QString::number(said({{"text/uri-list", "http://example.com/\n" + QByteArray(500, 'x') + "\r\n"}}).count(u'x')), QStringLiteral("101"));

    check("a picture from Chromium", said({{"text/uri-list", "http://example.com/Blue%20picture.jpg\nBlue one\r\n"}, {"text/html", "<img>"}, {"application/octet-stream;name=\"Blue picture.jpg\"", "original"}}),
        QStringLiteral("picture | http://example.com/Blue%20picture.jpg | Blue one | Blue picture.jpg | original"));
    Formats picture = firefox;
    picture << std::pair("application/x-moz-file-promise-dest-filename", wide(QStringLiteral("Blue picture.jpg"))) << std::pair("image/png", "a png") << std::pair("image/jpeg", "a jpeg");
    check("a picture from Firefox", said(picture), QStringLiteral("picture | https://example.com/some/page?x=1&y=2 | A link: \"Grüße\" / other | Blue picture.jpg | a jpeg"));
    picture[5].second = wide(QStringLiteral("moving.x.webp"));
    check("one of another type", said(picture).section(u'|', 3), QStringLiteral(" moving.x.png | a png"));
    picture[5].second = wide(QStringLiteral("image"));
    check("one without a type", said(picture).section(u'|', 3), QStringLiteral(" image.png | a png"));
    picture[0].second = "file:///tmp/dnd_file/Blue%20picture.webp\r\n";
    picture[5].second = wide(QStringLiteral("Blue picture.webp"));
    check("the original in a file", said(picture), QStringLiteral("picture |  | A link: \"Grüße\" / other | Blue picture.webp | file /tmp/dnd_file/Blue picture.webp"));

    // names that a page can choose
    const auto named = [](const QByteArray &name) { return said({{QByteArray("application/octet-stream;name=\"" + name + '"').constData(), "x"}}).section(QStringLiteral(" | "), 3, 3); };
    check("a path", named("../../.bashrc"), QStringLiteral("bashrc"));
    check("a path of Windows", named("C:\\\\x\\\\y.png"), QStringLiteral("y.png"));
    check("hidden", named(". .config"), QStringLiteral("config"));
    check("no name", named(""), QStringLiteral("picture"));
    check("a long one", QString::number(named(QByteArray(300, 'a') + ".jpeg").size()) + named(QByteArray(300, 'a') + ".jpeg").right(5), QStringLiteral("80.jpeg"));

    // something else
    check("a file", said({{"text/uri-list", "file:///home/a.txt\r\n"}}).left(7), QStringLiteral("nothing"));
    check("words", said({{"text/plain", "http://example.com/"}, {"text/html", "<b>x</b>"}}).left(7), QStringLiteral("nothing"));
    check("a program in a link", said({{"text/uri-list", "javascript:alert(1)\nClick\r\n"}}).left(7), QStringLiteral("nothing"));
    Offer download;
    download.all.insert(QStringLiteral("text/uri-list"), "file:///home/a/pack.zip\npack.zip\r\n");
    check("a download from Chromium is a file", QString::fromUtf8(FileClip::read(&download).addresses.join(' ')), QStringLiteral("file:///home/a/pack.zip"));

    std::printf(bad ? "%d wrong\n" : "all right\n", bad);
    return bad;
}
