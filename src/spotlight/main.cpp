// SPDX-License-Identifier: GPL-2.0-or-later
// Fetches the picture of the day and ends. The shell starts it once a day, if someone chose Spotlight.
//   labw10-spotlight <bing|wikimedia> <width of the largest screen in pixels>
// Exit code: 0 done, 1 no answer or an unusable one, 2 no new picture yet
// Bing allows its pictures as wallpapers only, and marks those that may not be used. Those of Wikimedia Commons have free licences.
#include "common/spotlight.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTime>
#include <QUrlQuery>

#include <cstdio>

static QByteArray get(const QUrl &url, qint64 most)
{
    static QNetworkAccessManager net;
    QNetworkRequest r(url);
    r.setTransferTimeout(30000);
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("desktop-picture/1.0"));
    QNetworkReply *a = net.get(r);
    QObject::connect(a, &QNetworkReply::downloadProgress, a, [a, most](qint64 got) { if (got > most) a->abort(); });
    QObject::connect(a, &QNetworkReply::finished, qApp, &QCoreApplication::quit);
    QCoreApplication::exec();
    a->deleteLater();
    if (a->error() != QNetworkReply::NoError)
        std::fprintf(stderr, "%s: %s\n", qPrintable(url.host()), qPrintable(a->errorString()));
    return a->error() == QNetworkReply::NoError ? a->readAll() : QByteArray();
}

static QJsonObject ask(const QUrl &url) { return QJsonDocument::fromJson(get(url, 4 << 20)).object(); }

static QString plain(QString html)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    html.remove(tags);
    for (const auto &[from, to] : {std::pair("&quot;", '"'), std::pair("&#39;", '\''), std::pair("&#039;", '\''), std::pair("&lt;", '<'), std::pair("&gt;", '>'), std::pair("&nbsp;", ' '), std::pair("&amp;", '&')})
        html.replace(QLatin1StringView(from), QString(QLatin1Char(to)));
    return html.simplified();
}

struct Found { Spotlight::Picture about; QUrl url; };

static Found bing(int width)
{
    const QUrl site(QStringLiteral("https://www.bing.com"));
    const QJsonObject all = ask(site.resolved(QUrl(QStringLiteral("/HPImageArchive.aspx?format=js&idx=0&n=8&mkt=en-US"))));
    for (const QJsonValue &v : all[u"images"].toArray()) {
        const QJsonObject i = v.toObject();
        if (!i[u"wp"].toBool())
            continue; // not allowed as a wallpaper
        // "Reindeer in winter, Lapland, Finland (© Oliver Borchert/Shutterstock)"
        const QString text = i[u"copyright"].toString();
        const qsizetype by = text.lastIndexOf(u'(');
        Found f;
        f.about.title = text.left(by).trimmed();
        f.about.by = by < 0 ? QString() : text.sliced(by + 1).chopped(text.endsWith(u')')).trimmed();
        f.about.link = i[u"copyrightlink"].toString();
        f.about.file = QStringLiteral("bing-%1.jpg").arg(i[u"startdate"].toString());
        f.url = site.resolved(QUrl(i[u"urlbase"].toString() + (width > 1920 ? QStringLiteral("_UHD.jpg") : QStringLiteral("_1920x1080.jpg"))));
        return f;
    }
    return {};
}

static Found wikimedia(int width)
{
    for (int back = 0; back < 10; ++back) { // passes over videos and over pictures in portrait format
        const QDate day = QDate::currentDate().addDays(-back);
        QUrl url(QStringLiteral("https://commons.wikimedia.org/w/api.php"));
        url.setQuery(QUrlQuery{{QStringLiteral("action"), QStringLiteral("query")}, {QStringLiteral("generator"), QStringLiteral("images")},
                               {QStringLiteral("titles"), QStringLiteral("Template:Potd/") + day.toString(Qt::ISODate)}, {QStringLiteral("prop"), QStringLiteral("imageinfo")},
                               {QStringLiteral("iiprop"), QStringLiteral("url|size|mime|extmetadata")}, {QStringLiteral("iiurlwidth"), QString::number(width > 1920 ? 3840 : 1920)},
                               {QStringLiteral("iiextmetadatafilter"), QStringLiteral("Artist|LicenseShortName|ImageDescription")}, {QStringLiteral("iiextmetadatalanguage"), QStringLiteral("en")},
                               {QStringLiteral("format"), QStringLiteral("json")}, {QStringLiteral("formatversion"), QStringLiteral("2")}});
        const QJsonObject all = ask(url);
        if (all.isEmpty())
            return {};
        for (const QJsonValue &v : all[u"query"][u"pages"].toArray()) {
            const QJsonObject i = v[u"imageinfo"][0].toObject(), more = i[u"extmetadata"].toObject();
            const QString mime = i[u"mime"].toString();
            if ((mime != u"image/jpeg" && mime != u"image/png") || i[u"width"].toInt() < 1600 || i[u"width"].toInt() * 10 < i[u"height"].toInt() * 12)
                continue;
            const QString by = plain(more[u"Artist"][u"value"].toString()), licence = plain(more[u"LicenseShortName"][u"value"].toString());
            Found f;
            f.about.title = plain(more[u"ImageDescription"][u"value"].toString());
            f.about.by = QStringLiteral("© %1").arg(by.isEmpty() ? QStringLiteral("Wikimedia Commons") : by) + (licence.isEmpty() ? QString() : QStringLiteral(", ") + licence);
            f.about.link = i[u"descriptionurl"].toString();
            f.about.file = QStringLiteral("wikimedia-%1.%2").arg(day.toString(QStringLiteral("yyyyMMdd")), mime.endsWith(u"png") ? QStringLiteral("png") : QStringLiteral("jpg"));
            f.url = QUrl(i[u"thumburl"].toString(i[u"url"].toString()));
            return f;
        }
    }
    return {};
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    const QString source = args.value(1);
    const int width = args.value(2, QStringLiteral("1920")).toInt();
    Found f = source == u"bing" ? bing(width) : source == u"wikimedia" ? wikimedia(width) : Found();
    if (!f.url.isValid() || f.about.file.isEmpty())
        return 1;
    const QString name = f.about.file;
    const QDir folder(Spotlight::folder());
    f.about.file = folder.filePath(name);
    const Spotlight::Picture before = Spotlight::picture(source);
    if (before.file == f.about.file) {
        // Still yesterday's picture: in the morning it is worth asking again later.
        if (before.day == QDate::currentDate() || QTime::currentTime().hour() < 12)
            return before.day == QDate::currentDate() ? 0 : 2;
    } else {
        QByteArray data = get(f.url, 40 << 20);
        QBuffer b(&data);
        b.open(QIODevice::ReadOnly);
        const QSize size = QImageReader(&b).size();
        if (size.width() < 1000 || size.height() < 500 || !folder.mkpath(QStringLiteral(".")))
            return 1;
        QSaveFile out(f.about.file);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit())
            return 1;
    }
    f.about.day = QDate::currentDate();
    Spotlight::remember(source, f.about);
    // The one before stays, because the desktop fades from it.
    for (const QString &old : folder.entryList({source + QStringLiteral("-*")}, QDir::Files))
        if (old != name && folder.filePath(old) != before.file)
            QFile::remove(folder.filePath(old));
    return 0;
}
