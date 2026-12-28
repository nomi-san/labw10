// SPDX-License-Identifier: GPL-2.0-or-later
// Makes three more sets out of the pointers. install.sh runs this: pointer-shadow <folder with the pointers> <empty folder for the new ones>
//   labw10-shadow          with the shadow that Windows 10 draws for "Show shadows under mouse pointer"
//   labw10-small           for labwc itself, which always loads a whole set, for every scale: without empty edges, and only with the names it needs
//   labw10-small-shadow    the same with the shadow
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

// What a program can ask labwc for (the protocol cursor-shape-v1), each followed by names under which older sets have something like it
static const std::vector<std::vector<std::string>> shapes = {
    {"default", "left_ptr"}, {"left_ptr", "default"}, {"context-menu"}, {"help", "question_arrow", "whats_this"}, {"pointer", "hand2", "hand1", "hand"},
    {"progress", "left_ptr_watch", "half-busy", "wait", "watch"}, {"wait", "watch"}, {"cell", "plus", "crosshair", "cross"}, {"crosshair", "cross", "tcross"},
    {"text", "xterm", "ibeam"}, {"vertical-text", "text", "xterm"}, {"alias", "dnd-link", "link"}, {"copy", "dnd-copy"}, {"move", "dnd-move", "fleur"},
    {"no-drop", "dnd-no-drop", "not-allowed", "crossed_circle"}, {"not-allowed", "crossed_circle", "forbidden"}, {"grab", "openhand", "hand1"},
    {"grabbing", "closedhand", "grab", "fleur"}, {"e-resize", "right_side", "ew-resize"}, {"w-resize", "left_side", "ew-resize"},
    {"n-resize", "top_side", "ns-resize"}, {"s-resize", "bottom_side", "ns-resize"}, {"ne-resize", "top_right_corner"}, {"nw-resize", "top_left_corner"},
    {"se-resize", "bottom_right_corner"}, {"sw-resize", "bottom_left_corner"}, {"ew-resize", "size_hor", "sb_h_double_arrow"},
    {"ns-resize", "size_ver", "sb_v_double_arrow"}, {"nesw-resize", "size_bdiag", "fd_double_arrow", "ne-resize", "top_right_corner"},
    {"nwse-resize", "size_fdiag", "bd_double_arrow", "nw-resize", "top_left_corner"}, {"col-resize", "split_h", "sb_h_double_arrow"},
    {"row-resize", "split_v", "sb_v_double_arrow"}, {"all-scroll", "fleur", "size_all"}, {"zoom-in"}, {"zoom-out"}, {"dnd-ask", "help", "question_arrow"},
    {"all-resize", "move", "fleur"}};

static void trimAll(std::vector<Picture> &all)
{
    std::set<int> sizes;
    for (const Picture &p : all)
        sizes.insert(p.size);
    for (const int size : sizes)
        trim(all, size);
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    const fs::path from = argv[1], to = argv[2], shadow = to / "labw10-shadow/cursors", small = to / "labw10-small/cursors", smallShadow = to / "labw10-small-shadow/cursors";
    for (const fs::path &folder : {shadow, small, smallShadow})
        fs::create_directories(folder);
    std::set<fs::path> files;
    for (const auto &file : fs::directory_iterator(from))
        if (file.is_regular_file())
            files.insert(file.path());
    std::map<Words, fs::path> done; // Most pointers are there under several names.
    std::map<fs::path, fs::path> names; // under which of them the pictures are
    for (const fs::path &file : files) {
        const fs::path name = file.filename();
        Words content = load(file);
        if (const auto same = done.find(content); same != done.end()) {
            fs::create_symlink(same->second, shadow / name);
            names[name] = same->second;
            continue;
        }
        std::vector<Picture> all = pictures(content);
        if (all.empty()) // not a pointer
            continue;
        std::transform(all.begin(), all.end(), all.begin(), withShadow);
        trimAll(all);
        save(all, shadow / name);
        done.emplace(std::move(content), name);
        names[name] = name;
    }

    for (const std::vector<std::string> &shape : shapes) {
        auto found = names.end();
        for (size_t i = 0; i < shape.size() && found == names.end(); i++)
            found = names.find(shape[i]);
        for (const char *arrow : {"default", "left_ptr"})
            if (found == names.end())
                found = names.find(arrow);
        if (found == names.end())
            continue;
        const fs::path &picture = found->second;
        fs::create_symlink("../../labw10-shadow/cursors" / picture, smallShadow / shape[0]);
        const fs::path hidden = "../pictures" / picture; // labwc would load what lies beside the names once more
        if (!fs::exists(small / hidden)) {
            fs::create_directories(small / "../pictures");
            std::vector<Picture> all = pictures(load(from / picture));
            trimAll(all);
            save(all, small / hidden);
        }
        fs::create_symlink(hidden, small / shape[0]);
    }
    return done.empty();
}
