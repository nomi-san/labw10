// Helpers for extract-windows.ps1. Must compile with the C# 5 compiler in Windows PowerShell 5.1.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;

public static class Pixels {
    public static Bitmap FromArgb(int[] px, int w, int h) {
        var b = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        var d = b.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        Marshal.Copy(px, 0, d.Scan0, w * h); b.UnlockBits(d); return b;
    }
    public static int[] ToArgb(Bitmap b) {
        var px = new int[b.Width * b.Height];
        var d = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        Marshal.Copy(d.Scan0, px, 0, px.Length); b.UnlockBits(d); return px;
    }
    // One image of an .ico, .cur or icon resource: a PNG, or a bitmap followed by a 1-bit mask.
    public static int[] Decode(byte[] f, int o, int len, out int w, out int h) {
        if (f[o] == 0x89 && f[o + 1] == 0x50) {
            using (var ms = new MemoryStream(f, o, len)) using (var src = new Bitmap(ms)) using (var b = src.Clone(new Rectangle(0, 0, src.Width, src.Height), PixelFormat.Format32bppArgb)) { w = b.Width; h = b.Height; return ToArgb(b); }
        }
        int hs = BitConverter.ToInt32(f, o), bpp = BitConverter.ToUInt16(f, o + 14), used = BitConverter.ToInt32(f, o + 32);
        w = BitConverter.ToInt32(f, o + 4); h = BitConverter.ToInt32(f, o + 8) / 2;
        int colors = bpp <= 8 ? (used != 0 ? used : 1 << bpp) : 0, pal = o + hs, bits = pal + colors * 4;
        int stride = (w * bpp + 31) / 32 * 4, mask = bits + stride * h, mstride = (w + 31) / 32 * 4;
        var px = new int[w * h]; bool alpha = false;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int row = bits + (h - 1 - y) * stride, c;
            if (bpp == 32) { c = BitConverter.ToInt32(f, row + x * 4); if ((c >> 24) != 0) alpha = true; }
            else if (bpp == 24) c = f[row + x * 3] | f[row + x * 3 + 1] << 8 | f[row + x * 3 + 2] << 16;
            else { int i = bpp == 8 ? f[row + x] : bpp == 4 ? (f[row + x / 2] >> (x % 2 == 0 ? 4 : 0)) & 15 : (f[row + x / 8] >> (7 - x % 8)) & 1; c = BitConverter.ToInt32(f, pal + i * 4) & 0xFFFFFF; }
            px[y * w + x] = c;
        }
        if (!alpha) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int m = mask + (h - 1 - y) * mstride + x / 8; bool clear = m < o + len && ((f[m] >> (7 - x % 8)) & 1) == 1;
            // A white pixel under a clear mask means "invert the screen", as in the text pointer. Black is the closest fixed colour.
            px[y * w + x] = !clear ? px[y * w + x] | unchecked((int)0xFF000000) : px[y * w + x] != 0 ? unchecked((int)0xFF000000) : 0;
        }
        return px;
    }
}

public static class Res {
    delegate bool NameProc(IntPtr m, IntPtr t, IntPtr n, IntPtr l);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr LoadLibraryExW(string f, IntPtr r, uint fl);
    [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr m);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern bool EnumResourceNamesW(IntPtr m, IntPtr t, NameProc p, IntPtr l);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern bool EnumResourceNamesW(IntPtr m, string t, NameProc p, IntPtr l);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr FindResourceW(IntPtr m, IntPtr n, IntPtr t);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr FindResourceW(IntPtr m, IntPtr n, string t);
    [DllImport("kernel32")] static extern IntPtr LoadResource(IntPtr m, IntPtr r);
    [DllImport("kernel32")] static extern IntPtr LockResource(IntPtr r);
    [DllImport("kernel32")] static extern int SizeofResource(IntPtr m, IntPtr r);

    static byte[] Bytes(IntPtr m, IntPtr r) {
        if (r == IntPtr.Zero) return null;
        var b = new byte[SizeofResource(m, r)]; Marshal.Copy(LockResource(LoadResource(m, r)), b, 0, b.Length); return b;
    }
    static string NameOf(IntPtr n) { long v = n.ToInt64(); return v >> 16 == 0 ? v.ToString() : Marshal.PtrToStringUni(n); }

    // A bitmap with square images in a row. Saves those that have a name: <dir>/<size>x<size>/shell/<name>.png
    public static bool Row(string file, int id, string[] names, string dir) {
        var m = LoadLibraryExW(file, IntPtr.Zero, 0x22); if (m == IntPtr.Zero) return false;
        var f = Bytes(m, FindResourceW(m, (IntPtr)id, (IntPtr)2)); FreeLibrary(m);
        if (f == null || BitConverter.ToUInt16(f, 14) != 32) return false;
        int start = BitConverter.ToInt32(f, 0), w = BitConverter.ToInt32(f, 4), s = BitConverter.ToInt32(f, 8);
        if (s <= 0 || w != s * names.Length) return false;
        dir = Path.Combine(dir, s + "x" + s, "shell"); Directory.CreateDirectory(dir);
        for (int i = 0; i < names.Length; i++) {
            if (string.IsNullOrEmpty(names[i])) continue;
            var px = new int[s * s]; for (int y = 0; y < s; y++) for (int x = 0; x < s; x++) px[y * s + x] = BitConverter.ToInt32(f, start + ((s - 1 - y) * w + i * s + x) * 4);
            using (var b = Pixels.FromArgb(px, s, s)) b.Save(Path.Combine(dir, names[i] + ".png"), ImageFormat.Png);
        }
        return true;
    }

    // Saves the best version of every size in every icon group: <dir>/<group>/<size>.png
    public static int Icons(string file, string dir, HashSet<string> only) {
        var m = LoadLibraryExW(file, IntPtr.Zero, 0x22); if (m == IntPtr.Zero) return 0; int n = 0;
        EnumResourceNamesW(m, (IntPtr)14, (a, t, name, l) => {
            var group = NameOf(name); if (only != null && !only.Contains(group)) return true;
            var g = Bytes(m, FindResourceW(m, name, t)); int count = BitConverter.ToUInt16(g, 4); var best = new Dictionary<int, int[]>();
            for (int i = 0; i < count; i++) { int e = 6 + i * 14, size = g[e] == 0 ? 256 : g[e], bpp = BitConverter.ToUInt16(g, e + 6), id = BitConverter.ToUInt16(g, e + 12); if (!best.ContainsKey(size) || best[size][0] < bpp) best[size] = new[] { bpp, id }; }
            Directory.CreateDirectory(Path.Combine(dir, group));
            foreach (var kv in best) { var f = Bytes(m, FindResourceW(m, (IntPtr)kv.Value[1], (IntPtr)3)); if (f == null) continue; int w, h; int[] px;
                try { px = Pixels.Decode(f, 0, f.Length, out w, out h); } catch (Exception) { continue; }
                using (var b = Pixels.FromArgb(px, w, h)) b.Save(Path.Combine(dir, group, w + ".png"), ImageFormat.Png); n++; }
            return true; }, IntPtr.Zero);
        FreeLibrary(m); return n;
    }
    // Saves PNG images stored under a named resource type, such as explorer.exe's IMAGE entries.
    public static int Images(string file, string type, string dir) {
        var m = LoadLibraryExW(file, IntPtr.Zero, 0x22); if (m == IntPtr.Zero) return 0; int n = 0; Directory.CreateDirectory(dir);
        EnumResourceNamesW(m, type, (a, t, name, l) => { var b = Bytes(m, FindResourceW(m, name, type)); if (b != null && b.Length > 8 && b[0] == 0x89 && b[1] == 0x50) { File.WriteAllBytes(Path.Combine(dir, NameOf(name) + ".png"), b); n++; } return true; }, IntPtr.Zero);
        FreeLibrary(m); return n;
    }
}

public static class Theme {
    struct RECT { public int L, T, R, B; } struct SIZE { public int W, H; } struct MARGINS { public int L, R, T, B; }
    [StructLayout(LayoutKind.Sequential)] struct BITMAPINFOHEADER { public int size, width, height; public short planes, bits; public int compression, imageSize, xppm, yppm, used, important; }
    [DllImport("gdi32")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32")] static extern IntPtr CreateDIBSection(IntPtr dc, ref BITMAPINFOHEADER bi, uint usage, out IntPtr bits, IntPtr section, uint offset);
    [DllImport("gdi32")] static extern IntPtr SelectObject(IntPtr dc, IntPtr o);
    [DllImport("gdi32")] static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32")] static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32")] static extern bool GdiFlush();
    [DllImport("uxtheme", CharSet = CharSet.Unicode)] static extern IntPtr OpenThemeDataForDpi(IntPtr h, string c, uint dpi);
    [DllImport("uxtheme")] static extern int CloseThemeData(IntPtr t);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    [DllImport("uxtheme")] static extern bool IsThemePartDefined(IntPtr t, int p, int s);
    [DllImport("uxtheme")] static extern int GetThemePartSize(IntPtr t, IntPtr dc, int p, int s, IntPtr r, int e, out SIZE z);
    [DllImport("uxtheme")] static extern int GetThemeMargins(IntPtr t, IntPtr dc, int p, int s, int prop, IntPtr r, out MARGINS m);
    [DllImport("uxtheme")] static extern int GetThemeInt(IntPtr t, int p, int s, int prop, out int v);
    [DllImport("uxtheme")] static extern int GetThemeEnumValue(IntPtr t, int p, int s, int prop, out int v);
    [DllImport("uxtheme")] static extern int GetThemeColor(IntPtr t, int p, int s, int prop, out int v);
    [DllImport("uxtheme")] static extern int GetThemeTransitionDuration(IntPtr t, int p, int from, int to, int prop, out uint ms);
    [DllImport("uxtheme")] static extern int DrawThemeBackground(IntPtr t, IntPtr dc, int p, int s, ref RECT r, IntPtr clip);

    // Draws on a raw bitmap. Graphics.GetHdc() would not do: its surface does not start with our background.
    static int[] Render(IntPtr t, int p, int s, int w, int h, int bg) {
        var head = new BITMAPINFOHEADER { size = 40, width = w, height = -h, planes = 1, bits = 32 }; IntPtr mem;
        var dc = CreateCompatibleDC(IntPtr.Zero); var bmp = CreateDIBSection(dc, ref head, 0, out mem, IntPtr.Zero, 0); var old = SelectObject(dc, bmp);
        var px = new int[w * h]; for (int i = 0; i < px.Length; i++) px[i] = bg; Marshal.Copy(px, 0, mem, px.Length);
        var r = new RECT { R = w, B = h }; int hr = DrawThemeBackground(t, dc, p, s, ref r, IntPtr.Zero); GdiFlush();
        Marshal.Copy(mem, px, 0, px.Length); SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); return hr == 0 ? px : null;
    }
    // Drawing on black and on white shows how transparent each pixel is.
    static int[] RenderAlpha(IntPtr t, int p, int s, int w, int h) {
        var k = Render(t, p, s, w, h, 0); if (k == null) return null; var wh = Render(t, p, s, w, h, 0xFFFFFF); var o = new int[w * h]; bool any = false;
        for (int i = 0; i < o.Length; i++) {
            int kr = k[i] >> 16 & 255, kg = k[i] >> 8 & 255, kb = k[i] & 255, wr = wh[i] >> 16 & 255, wg = wh[i] >> 8 & 255, wb = wh[i] & 255;
            int a = 255 - Math.Max(0, Math.Min(wr - kr, Math.Min(wg - kg, wb - kb))); if (a == 0) continue; any = true;
            o[i] = a << 24 | Math.Min(255, (kr * 255 + a / 2) / a) << 16 | Math.Min(255, (kg * 255 + a / 2) / a) << 8 | Math.Min(255, (kb * 255 + a / 2) / a);
        }
        return any ? o : null;
    }
    static string Arr(params int[] v) { return "[" + string.Join(",", Array.ConvertAll(v, x => x.ToString(CultureInfo.InvariantCulture))) + "]"; }

    // Properties the style asks for. The numbers are the TMT_ values from vssym32.h.
    static readonly int[] Colors = { 3801, 3802, 3803, 3817, 3818, 3821, 3822 }, Ints = { 2403, 2411, 2412, 2415, 2416 }, Enums = { 4010 };

    static string SaveImage(int[] px, int w, int h, string dir, Dictionary<string, string> images, SHA1 sha) {
        var raw = new byte[px.Length * 4 + 8]; Buffer.BlockCopy(px, 0, raw, 8, px.Length * 4); BitConverter.GetBytes(w).CopyTo(raw, 0); BitConverter.GetBytes(h).CopyTo(raw, 4);
        var key = Convert.ToBase64String(sha.ComputeHash(raw)); string name;
        if (!images.TryGetValue(key, out name)) { name = (images.Count + 1).ToString("0000") + ".png"; images[key] = name; using (var b = Pixels.FromArgb(px, w, h)) b.Save(Path.Combine(dir, name), ImageFormat.Png); }
        return name;
    }

    // Some parts draw a small symbol, such as an arrow, in the middle of a plain background with a thin
    // edge. Cuts the symbol out so that both can be drawn at any size. Returns null if there is none.
    static int[] CutGlyph(int[] px, int w, int h, int Edge, out int gw, out int gh) {
        gw = gh = 0; var bg = new int[h]; int l = w, t = h, r = -1, b = -1;
        for (int y = Edge; y < h - Edge; y++) { // the background can be a gradient, so every row has its own colour
            var count = new Dictionary<int, int>(); int most = 0;
            for (int x = Edge; x < w - Edge; x++) { int c = px[y * w + x], n; count.TryGetValue(c, out n); count[c] = ++n; if (n > most) { most = n; bg[y] = c; } }
            for (int x = Edge; x < w - Edge; x++) if (px[y * w + x] != bg[y]) { if (x < l) l = x; if (x > r) r = x; if (y < t) t = y; if (y > b) b = y; }
        }
        if (r < 0) return null;
        gw = r - l + 1; gh = b - t + 1; var g = new int[gw * gh];
        for (int y = t; y <= b; y++) for (int x = l; x <= r; x++) { int i = y * w + x; g[(y - t) * gw + x - l] = px[i] == bg[y] ? 0 : px[i]; px[i] = bg[y]; }
        return g;
    }
    // Windows picks a glyph by the size of the control, so draw these at the size they really have.
    static SIZE UsualSize(string c, int part, int dpi) {
        int w = c == "Spin" && part > 2 ? 11 : 17, h = c == "ScrollBar" ? 17 : c == "Spin" ? (part <= 2 ? 11 : 17) : 21;
        return new SIZE { W = Scaled(w, dpi), H = Scaled(h, dpi) };
    }
    static int Scaled(int v, int dpi) { return (v * dpi + 48) / 96; }

    // Windows only has the drawings of a scale at hand while a screen uses that scale. Otherwise it quietly answers with
    // smaller ones. A check box shows which: it is 13 px wide at 100% and grows with the scale.
    public static bool HasScale(int dpi) {
        SetThreadDpiAwarenessContext(new IntPtr(-4)); // per monitor; other programs never get more than 100%
        var t = OpenThemeDataForDpi(IntPtr.Zero, "Button", (uint)dpi); if (t == IntPtr.Zero) return false;
        SIZE z; bool ok = GetThemePartSize(t, IntPtr.Zero, 3, 1, IntPtr.Zero, 1, out z) == 0 && z.W * 100 >= 13 * dpi * 100 / 96 - 50; CloseThemeData(t); return ok;
    }

    // Writes one <class>.json per class and numbered images, as Windows draws them at that DPI (96 is 100%).
    // Returns "<classes> classes, <entries> entries, <images> images".
    public static string Dump(string[] classes, string dir, int dpi) {
        if (Directory.Exists(dir)) foreach (var old in Directory.GetFiles(dir)) if (old.EndsWith(".png") || old.EndsWith(".json")) File.Delete(old);
        Directory.CreateDirectory(dir); int Edge = Scaled(2, dpi); var images = new Dictionary<string, string>(); int nc = 0, ne = 0; var sha = SHA1.Create();
        foreach (var c in classes) {
            var t = OpenThemeDataForDpi(IntPtr.Zero, c, (uint)dpi); if (t == IntPtr.Zero) continue;
            nc++; var j = new StringBuilder("{"); bool fp = true;
            for (int p = 0; p <= 120; p++) {
                if (p > 0 && !IsThemePartDefined(t, p, 0)) continue;
                var sb = new StringBuilder(); string first = null; bool fs = true;
                for (int s = (p == 0 ? 0 : 1); s <= (p == 0 ? 0 : 20); s++) {
                    var e = new StringBuilder(); int v; MARGINS m, cm; SIZE ts, ms;
                    int bg = GetThemeEnumValue(t, p, s, 4001, out v) == 0 ? v : -1; e.Append("\"bg\":" + bg);
                    int st = GetThemeEnumValue(t, p, s, 4004, out v) == 0 ? v : 1; e.Append(",\"st\":" + st);
                    bool glyph = GetThemeEnumValue(t, p, s, 4012, out v) == 0 && v == 1;
                    if (GetThemeMargins(t, IntPtr.Zero, p, s, 3601, IntPtr.Zero, out m) != 0) m = new MARGINS(); else e.Append(",\"m\":" + Arr(m.L, m.T, m.R, m.B));
                    if (GetThemeMargins(t, IntPtr.Zero, p, s, 3602, IntPtr.Zero, out cm) == 0) e.Append(",\"cm\":" + Arr(cm.L, cm.T, cm.R, cm.B));
                    if (GetThemePartSize(t, IntPtr.Zero, p, s, IntPtr.Zero, 1, out ts) == 0) e.Append(",\"ts\":" + Arr(ts.W, ts.H)); else ts = new SIZE();
                    if (GetThemePartSize(t, IntPtr.Zero, p, s, IntPtr.Zero, 0, out ms) == 0) e.Append(",\"ms\":" + Arr(ms.W, ms.H));
                    foreach (int id in Colors) if (GetThemeColor(t, p, s, id, out v) == 0) e.Append(string.Format(",\"c{0}\":\"#{1:X2}{2:X2}{3:X2}\"", id, v & 255, v >> 8 & 255, v >> 16 & 255));
                    foreach (int id in Ints) if (GetThemeInt(t, p, s, id, out v) == 0) e.Append(",\"i" + id + "\":" + v);
                    foreach (int id in Enums) if (GetThemeEnumValue(t, p, s, id, out v) == 0) e.Append(",\"e" + id + "\":" + v);
                    if (p > 0 && bg != 2 && bg != -1) {
                        int bs = 0; if (bg == 1) GetThemeInt(t, p, s, 2403, out bs);
                        int w = bg == 0 ? Math.Max(ts.W, 1) : 2 * bs + 4, h = bg == 0 ? Math.Max(ts.H, 1) : 2 * bs + 4;
                        bool cut = bg == 0 && glyph && st == 1; if (cut) { var u = UsualSize(c, p, dpi); w = u.W; h = u.H; }
                        if (w <= 600 && h <= 600) { var px = RenderAlpha(t, p, s, w, h); if (px != null) {
                            int gw = 0, gh = 0; var g = cut ? CutGlyph(px, w, h, Edge, out gw, out gh) : null; if (cut) e.Append(",\"bs\":" + Edge);
                            e.Append(",\"img\":\"" + SaveImage(px, w, h, dir, images, sha) + "\""); if (bg == 1) e.Append(",\"bs\":" + bs);
                            if (g != null) e.Append(",\"glyph\":\"" + SaveImage(g, gw, gh, dir, images, sha) + "\"");
                        } }
                    }
                    var str = e.ToString(); if (s <= 1) first = str; else if (str == first) continue;
                    sb.Append(fs ? "" : ",").Append("\"" + s + "\":{" + str + "}"); fs = false; ne++;
                }
                // animation length in ms when going from one state to another
                var tr = new StringBuilder(); if (p > 0) for (int a = 1; a <= 8; a++) for (int b = 1; b <= 8; b++) { uint d; if (a != b && GetThemeTransitionDuration(t, p, a, b, 6000, out d) == 0 && d > 0) tr.Append(tr.Length == 0 ? "" : ",").Append(Arr(a, b, (int)d)); }
                if (tr.Length > 0) sb.Append(",\"t\":[" + tr + "]");
                j.Append(fp ? "\n" : ",\n").Append("\"" + p + "\":{" + sb + "}"); fp = false;
            }
            j.Append("\n}\n"); File.WriteAllText(Path.Combine(dir, c.Replace("::", ".") + ".json"), j.ToString()); CloseThemeData(t);
        }
        return nc + " classes, " + ne + " entries, " + images.Count + " images";
    }
}

public static class Glyphs {
    // Fonts that are not installed because only one part of Windows uses them
    static readonly System.Drawing.Text.PrivateFontCollection own = new System.Drawing.Text.PrivateFontCollection();
    public static bool Add(string file) { if (!File.Exists(file)) return false; own.AddFontFile(file); return true; }
    static FontFamily Family(string name) { foreach (var f in own.Families) if (f.Name == name) return f; return new FontFamily(name); }

    public static void Tinted(string font, int code, int rgb, int s, string file) {
        using (var b = new Bitmap(s, s, PixelFormat.Format32bppArgb)) {
            using (var g = Graphics.FromImage(b)) using (var f = new Font(font, s, FontStyle.Regular, GraphicsUnit.Pixel)) using (var br = new SolidBrush(Color.FromArgb(255, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255))) {
                g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit; g.DrawString(char.ConvertFromUtf32(code), f, br, 0, 0, StringFormat.GenericTypographic);
            }
            b.Save(file, ImageFormat.Png);
        }
    }

    // A symbol that covers only a part of the picture, in its middle.
    public static void SaveFitted(string font, int code, string name, int[] sizes, string dir, float part) {
        foreach (var s in sizes) using (var b = new Bitmap(s, s, PixelFormat.Format32bppArgb)) using (var path = new GraphicsPath()) using (var family = new FontFamily(font)) using (var m = new Matrix()) {
            path.AddString(char.ConvertFromUtf32(code), family, 0, 1000, PointF.Empty, StringFormat.GenericTypographic);
            var r = path.GetBounds(); float k = s * part / Math.Max(r.Width, r.Height);
            m.Translate(s / 2f, s / 2f); m.Scale(k, k); m.Translate(-r.X - r.Width / 2, -r.Y - r.Height / 2); path.Transform(m);
            using (var g = Graphics.FromImage(b)) { g.SmoothingMode = SmoothingMode.AntiAlias; g.PixelOffsetMode = PixelOffsetMode.Half; g.FillPath(Brushes.White, path); }
            b.Save(Path.Combine(dir, name + "-" + s + ".png"), ImageFormat.Png);
        }
    }

    // White symbols on a transparent background, one file per size, to be coloured when drawn.
    public static void Save(string font, int code, string name, int[] sizes, string dir) {
        Directory.CreateDirectory(dir);
        foreach (var s in sizes) using (var b = new Bitmap(s, s, PixelFormat.Format32bppArgb)) {
            using (var g = Graphics.FromImage(b)) using (var f = new Font(Family(font), s, FontStyle.Regular, GraphicsUnit.Pixel)) {
                g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
                if (s > 72) g.PixelOffsetMode = PixelOffsetMode.Half; // these are drawn as outlines, which are half a pixel off otherwise
                g.DrawString(char.ConvertFromUtf32(code), f, Brushes.White, 0, 0, StringFormat.GenericTypographic);
            }
            b.Save(Path.Combine(dir, name + "-" + s + ".png"), ImageFormat.Png);
        }
    }
}

public static class Cursors {
    class Frame { public int Size, W, H, X, Y, Delay; public int[] Px; }

    static void ReadCur(byte[] f, int o, int len, int delay, List<Frame> into) {
        int n = BitConverter.ToUInt16(f, o + 4);
        for (int i = 0; i < n; i++) { int e = o + 6 + i * 16, w, h; var px = Pixels.Decode(f, o + BitConverter.ToInt32(f, e + 12), BitConverter.ToInt32(f, e + 8), out w, out h);
            into.Add(new Frame { Size = w, W = w, H = h, X = Math.Min(BitConverter.ToUInt16(f, e + 4), w - 1), Y = Math.Min(BitConverter.ToUInt16(f, e + 6), h - 1), Delay = delay, Px = px }); }
    }
    static List<Frame> Read(string file) {
        var f = File.ReadAllBytes(file); var o = new List<Frame>();
        if (Encoding.ASCII.GetString(f, 0, 4) != "RIFF") { ReadCur(f, 0, f.Length, 0, o); return o; }
        var icons = new List<int[]>(); int[] rate = null, seq = null; int steps = 0, jif = 10;
        Action<int, int> walk = null; walk = (p, end) => { while (p + 8 <= end) {
            var id = Encoding.ASCII.GetString(f, p, 4); int len = BitConverter.ToInt32(f, p + 4), d = p + 8;
            if (id == "LIST") walk(d + 4, d + len);
            else if (id == "anih") { steps = BitConverter.ToInt32(f, d + 8); jif = BitConverter.ToInt32(f, d + 28); }
            else if (id == "rate" || id == "seq ") { var a = new int[len / 4]; Buffer.BlockCopy(f, d, a, 0, a.Length * 4); if (id == "rate") rate = a; else seq = a; }
            else if (id == "icon") icons.Add(new[] { d, len });
            p = d + len + (len & 1); } };
        walk(12, f.Length); if (steps == 0) steps = icons.Count;
        for (int s = 0; s < steps; s++) { int k = seq != null && s < seq.Length ? seq[s] : s; if (k < icons.Count) ReadCur(f, icons[k][0], icons[k][1], Math.Max(1, (rate != null && s < rate.Length ? rate[s] : jif) * 1000 / 60), o); }
        return o;
    }
    // The format is described in the Xcursor(3) manual page. Pixels are premultiplied.
    public static int Convert(string file, string[] targets) {
        var fr = Read(file); fr.Sort((a, b) => a.Size.CompareTo(b.Size) != 0 ? a.Size.CompareTo(b.Size) : 0);
        // List.Sort is not stable, so put animation frames back in reading order.
        var ordered = new List<Frame>(); var src = Read(file); var sizes = new SortedSet<int>(); foreach (var x in src) sizes.Add(x.Size); foreach (var z in sizes) foreach (var x in src) if (x.Size == z) ordered.Add(x);
        var ms = new MemoryStream(); var w = new BinaryWriter(ms); w.Write(0x72756358u); w.Write(16u); w.Write(0x10000u); w.Write((uint)ordered.Count);
        uint pos = 16 + 12 * (uint)ordered.Count;
        foreach (var x in ordered) { w.Write(0xFFFD0002u); w.Write((uint)x.Size); w.Write(pos); pos += 36 + 4 * (uint)(x.W * x.H); }
        foreach (var x in ordered) { w.Write(36u); w.Write(0xFFFD0002u); w.Write((uint)x.Size); w.Write(1u); w.Write((uint)x.W); w.Write((uint)x.H); w.Write((uint)x.X); w.Write((uint)x.Y); w.Write((uint)x.Delay);
            foreach (var c in x.Px) { int a = c >> 24 & 255; w.Write((uint)(a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255)); } }
        var bytes = ms.ToArray(); foreach (var t in targets) File.WriteAllBytes(t, bytes); return ordered.Count;
    }
}
