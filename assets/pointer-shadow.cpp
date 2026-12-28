// SPDX-License-Identifier: GPL-2.0-or-later
// Makes the second set of pointers, with the shadow that Windows 10 draws for "Show shadows under mouse pointer".
// install.sh runs this: pointer-shadow <folder with the pointers> <empty folder for the new ones>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Words = std::vector<uint32_t>; // Everything in these files is 32 bits wide. The manual page Xcursor(3) describes them.

static constexpr uint32_t PictureKind = 0xfffd0002;

struct Picture {
    int size, w, h, x, y, delay; // x and y are the point that clicks
    Words px; // premultiplied

    // Everybody divides these numbers by the scale of the screen and leaves out the rest, which blurs a pointer or puts it one pixel off.
    // The size 32 is for 100%, so x and y may change only by multiples of this, and width and height have to be multiples of the other,
    // which takes into account that 32 is also used at 125% and 48 at 175%.
    int step() const { return size % 16 ? 1 : size % 32 ? size / 16 : size / 32; }
    int whole() const { return size == 32 ? 5 : size == 48 ? 21 : step(); }
};

static Words load(const fs::path &file)
{
    Words all(fs::file_size(file) / 4);
    std::ifstream(file, std::ios::binary).read(reinterpret_cast<char *>(all.data()), std::streamsize(all.size() * 4));
    return all;
}

static std::vector<Picture> pictures(const Words &file)
{
    std::vector<Picture> all;
    for (size_t entry = 4; entry + 3 <= file.size() && entry < 4 + 3 * size_t(file[3]); entry += 3) {
        const size_t at = file[entry + 2] / 4;
        if (file[entry] != PictureKind || at + 9 > file.size())
            continue;
        const uint32_t *h = &file[at];
        constexpr uint32_t most = 1024;
        if (h[2] - 1 >= most || h[4] - 1 >= most || h[5] - 1 >= most || h[6] >= h[4] || h[7] >= h[5] || at + 9 + h[4] * h[5] > file.size())
            continue;
        all.push_back({int(h[2]), int(h[4]), int(h[5]), int(h[6]), int(h[7]), int(h[8]), Words(h + 9, h + 9 + h[4] * h[5])});
    }
    return all;
}

// Windows gives none to the pointers that it draws by inverting the screen, for text and the crosshair. Ours for them have only pixels
// that are black, white or empty.
static bool isBlackAndWhite(const Picture &p)
{
    return std::all_of(p.px.begin(), p.px.end(), [](uint32_t c) { return !c || c == 0xff000000 || c == 0xffffffff; });
}

// The shadow is the pointer, moved by 3 pixels to the right and 1 down, blurred with 1 2 3 2 1 in both directions, and black at 30%.
// So this is how much of a pixel reaches the one that lies this far to the right or below. Larger pointers have the same shadow.
static int reaches(int moved, int far) { return std::max(0, 3 - std::abs(far - moved)); }

static Picture withShadow(const Picture &p)
{
    if (isBlackAndWhite(p))
        return p;
    const int room = (5 / p.step() + 1) * p.step(); // on every side
    Picture o{p.size, p.w + 2 * room, p.h + 2 * room, p.x + room, p.y + room, p.delay, {}};
    o.px.resize(size_t(o.w) * o.h);

    std::vector<int> blurred(size_t(o.w) * p.h); // only to the sides
    for (int far = -room; far <= room; far++)
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++)
                blurred[y * o.w + x + room + far] += int(p.px[y * p.w + x] >> 24) * reaches(3, far);
    for (int y = 0; y < o.h; y++)
        for (int x = 0; x < o.w; x++) {
            int sum = 0;
            for (int from = std::max(0, y - 2 * room); from < std::min(p.h, y + 1); from++)
                sum += blurred[from * o.w + x] * reaches(1, y - room - from);
            const bool inside = x >= room && y >= room && x < room + p.w && y < room + p.h;
            const uint32_t own = inside ? p.px[(y - room) * p.w + x - room] : 0, shade = uint32_t(sum * 78 / (81 * 255));
            o.px[y * o.w + x] = own + ((shade * (255 - (own >> 24)) + 127) / 255 << 24);
        }
    return o;
}

// Cuts off what is empty at the edges in all pictures of the same size, because some graphics cards draw only small pointers themselves,
// the one of VMware up to 64 x 64. What nobody can see (1%) goes too. So the arrow still begins at the point that clicks.
static void trim(std::vector<Picture> &all, int size)
{
    int left = 1 << 20, top = left, right = 0, bottom = 0;
    for (const Picture &p : all)
        for (int i = 0; p.size == size && i < p.w * p.h; i++)
            if (const int x = i % p.w, y = i / p.w; p.px[i] >> 24 > 3 || (x == p.x && y == p.y)) {
                left = std::min(left, x / p.step() * p.step());
                top = std::min(top, y / p.step() * p.step());
                right = std::max(right, x + 1);
                bottom = std::max(bottom, y + 1);
            }
    for (Picture &p : all) {
        if (p.size != size)
            continue;
        const int whole = p.whole(), w = (right - left + whole - 1) / whole * whole, h = (bottom - top + whole - 1) / whole * whole;
        Words px;
        for (int y = top; y < top + h; y++)
            for (int x = left; x < left + w; x++)
                px.push_back(x < p.w && y < p.h ? p.px[y * p.w + x] : 0);
        p = {size, w, h, p.x - left, p.y - top, p.delay, std::move(px)};
    }
}

static void save(const std::vector<Picture> &all, const fs::path &file)
{
    Words out{0x72756358, 16, 0x10000, uint32_t(all.size())}; // "Xcur"
    uint32_t at = uint32_t(16 + 12 * all.size());
    for (const Picture &p : all) {
        out.insert(out.end(), {PictureKind, uint32_t(p.size), at});
        at += uint32_t(36 + 4 * p.px.size());
    }
    for (const Picture &p : all) {
        out.insert(out.end(), {36, PictureKind, uint32_t(p.size), 1, uint32_t(p.w), uint32_t(p.h), uint32_t(p.x), uint32_t(p.y), uint32_t(p.delay)});
        out.insert(out.end(), p.px.begin(), p.px.end());
    }
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(out.data()), std::streamsize(out.size() * 4));
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    std::set<fs::path> files;
    for (const auto &file : fs::directory_iterator(argv[1]))
        if (file.is_regular_file())
            files.insert(file.path());
    std::map<Words, fs::path> done; // Most pointers are there under several names.
    for (const fs::path &file : files) {
        const fs::path name = file.filename();
        Words content = load(file);
        if (const auto same = done.find(content); same != done.end()) {
            fs::create_symlink(same->second, argv[2] / name);
            continue;
        }
        std::vector<Picture> all = pictures(content);
        std::set<int> sizes;
        for (Picture &p : all) {
            p = withShadow(p);
            sizes.insert(p.size);
        }
        for (const int size : sizes)
            trim(all, size);
        if (all.empty()) // not a pointer
            continue;
        save(all, argv[2] / name);
        done.emplace(std::move(content), name);
    }
    return done.empty();
}
