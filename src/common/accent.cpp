// SPDX-License-Identifier: GPL-2.0-or-later
#include "accent.h"
#include "data.h"

#include <QSettings>

#include <cmath>

const Labw10::NamedColor Labw10::accentColors[48] = {
    {0xffb900, "Yellow gold"}, {0xff8c00, "Gold"}, {0xf7630c, "Orange bright"}, {0xca5010, "Orange dark"}, {0xda3b01, "Rust"}, {0xef6950, "Pale rust"}, {0xd13438, "Brick red"}, {0xff4343, "Mod red"},
    {0xe74856, "Pale red"}, {0xe81123, "Red"}, {0xea005e, "Rose bright"}, {0xc30052, "Rose"}, {0xe3008c, "Plum light"}, {0xbf0077, "Plum"}, {0xc239b3, "Orchid light"}, {0x9a0089, "Orchid"},
    {0x0078d7, "Default blue"}, {0x0063b1, "Navy blue"}, {0x8e8cd8, "Purple shadow"}, {0x6b69d6, "Purple shadow dark"}, {0x8764b8, "Iris pastel"}, {0x744da9, "Iris spring"}, {0xb146c2, "Violet red light"}, {0x881798, "Violet red"},
    {0x0099bc, "Cool blue bright"}, {0x2d7d9a, "Cool blue"}, {0x00b7c3, "Seafoam"}, {0x038387, "Seafoam teal"}, {0x00b294, "Mint light"}, {0x018574, "Mint dark"}, {0x00cc6a, "Turf green"}, {0x10893e, "Sport green"},
    {0x7a7574, "Gray"}, {0x5d5a58, "Gray brown"}, {0x68768a, "Steel blue"}, {0x515c6b, "Metal blue"}, {0x567c73, "Pale moss"}, {0x486860, "Moss"}, {0x498205, "Meadow green"}, {0x107c10, "Green"},
    {0x767676, "Overcast"}, {0x4c4a48, "Storm"}, {0x69797e, "Blue gray"}, {0x4a5459, "Gray dark"}, {0x647c64, "Liddy green"}, {0x525e54, "Sage"}, {0x847545, "Camouflage desert"}, {0x7e735f, "Camouflage"}};

QColor Labw10::shadeOf(const QColor &c, int shade)
{
    if (!shade)
        return c;
    if (c.rgb() == 0xff0078d7) { // as Windows has them
        static constexpr QRgb own[] = {0x002642, 0x004275, 0x005a9e, 0, 0x429ce3, 0x76b9ed, 0xa6d8ff};
        return QColor(own[qBound(-3, shade, 3) + 3]);
    }
    // They keep the hue. The other colours follow the same steps.
    static constexpr float dark[] = {0.735f, 0.545f, 0.31f}, light[] = {0.26f, 0.49f, 0.71f};
    const float l = c.lightnessF();
    return QColor::fromHslF(qMax<float>(0, c.hslHueF()), c.hslSaturationF(), shade < 0 ? l * dark[-shade - 1] : l + (1 - l) * light[shade - 1]);
}

QColor Labw10::accent(int shade)
{
    const QColor c(settings().value(QStringLiteral("accent")).toString());
    return shadeOf(c.isValid() ? c : QColor(0x00, 0x78, 0xd7), shade);
}

bool Labw10::wantsWhite(const QColor &c)
{
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF()) < 0.3; // a contrast of 3 : 1
}

QColor Labw10::accentFor(const QImage &picture)
{
    // Which hue stands out most? Strong and bright colours count more than pale and dark ones.
    static constexpr int slices = 24;
    double weight[slices] = {}, red[slices] = {}, green[slices] = {}, blue[slices] = {}, all = 0;
    const QImage small = picture.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < small.height(); ++y)
        for (int x = 0; x < small.width(); ++x) {
            const QColor c(small.pixel(x, y));
            all += 1;
            if (c.hsvSaturationF() < 0.2f || c.valueF() < 0.15f)
                continue;
            const int i = int(c.hsvHueF() * slices) % slices;
            const double w = c.hsvSaturationF() * c.hsvSaturationF() * c.valueF();
            weight[i] += w;
            red[i] += w * c.redF();
            green[i] += w * c.greenF();
            blue[i] += w * c.blueF();
        }
    int best = 0;
    double most = 0;
    for (int i = 0; i < slices; ++i) // a colour often lies on the border of two slices
        if (const double w = weight[i] + 0.6 * (weight[(i + 1) % slices] + weight[(i + slices - 1) % slices]); w > most) {
            most = w;
            best = i;
        }
    if (most < 0.01 * all || !weight[best])
        return QColor(0x4c, 0x4a, 0x48); // a picture without colours
    const QColor own = QColor::fromRgbF(red[best] / weight[best], green[best] / weight[best], blue[best] / weight[best]);
    // The closest of the 48, where the hue is more important than the brightness
    QColor fit;
    double least = 1e9;
    for (const NamedColor &n : accentColors) {
        const QColor c(n.rgb);
        if (c.hsvSaturationF() < 0.35f)
            continue; // the greys do not fit a colourful picture
        double hue = std::abs(c.hsvHueF() - own.hsvHueF());
        hue = std::min(hue, 1 - hue);
        const double far = 100 * hue * hue + 0.4 * std::pow(c.hsvSaturationF() - own.hsvSaturationF(), 2) + std::pow(c.valueF() - own.valueF(), 2);
        if (far < least) {
            least = far;
            fit = c;
        }
    }
    return fit;
}
