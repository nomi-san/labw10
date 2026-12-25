// SPDX-License-Identifier: GPL-2.0-or-later
// A stand-in for the few functions of Windows' uxtheme.dll that the ported Qt style calls.
// It answers from the images and numbers collected by assets/extract-windows.ps1.
#pragma once
#include <QHash>
#include <QMargins>
#include <QPixmap>
#include <QString>

class QPainter;

namespace Ux {

struct Class;

struct State {
    const Class *owner = nullptr;
    int key = 0;         // part << 8 | state
    int background = -1; // 0 image, 1 border and fill, 2 nothing
    int sizing = 1;      // 0 true size, 1 stretch, 2 tile
    QMargins sizingMargins, contentMargins;
    bool hasSizingMargins = false, hasContentMargins = false;
    QSize trueSize, minSize;
    QString image, glyph;
    QHash<int, int> numbers;  // keyed by TMT_ number
    QHash<int, QRgb> colors;  // keyed by TMT_ number
    mutable QPixmap imagePixmap, glyphPixmap;
};

struct Class {
    QString name, folder;
    QHash<int, State> states;     // part << 8 | state
    QHash<int, int> transitions;  // part << 16 | from << 8 | to, in ms
};

bool available();
// dpi is 96 for 100% scale. The style works out sizes with the 96 DPI numbers. Only draw() uses the others.
const Class *open(const QString &name, int dpi = 96);
const State *state(const Class *c, int part, int state);
void draw(QPainter *painter, const State &s, const QRect &rect, bool border = true, bool content = true);

} // namespace Ux

// The names and types that the ported code expects.
using HTHEME = const Ux::Class *;
using HWND = void *;
using HDC = void *;
using HRESULT = int;
using COLORREF = unsigned int; // 0x00BBGGRR
using DWORD = unsigned int;
using BOOL = int;
struct RECT { int left, top, right, bottom; };
struct SIZE { int cx, cy; };
struct MARGINS { int cxLeftWidth, cxRightWidth, cyTopHeight, cyBottomHeight; };
using PROPERTYORIGIN = int;

constexpr HRESULT S_OK = 0, E_FAIL = -1;
constexpr bool SUCCEEDED(HRESULT r) { return r >= 0; }
constexpr int GetRValue(COLORREF c) { return c & 255; }
constexpr int GetGValue(COLORREF c) { return c >> 8 & 255; }
constexpr int GetBValue(COLORREF c) { return c >> 16 & 255; }

enum { TS_TRUE = 1 };
enum { PO_STATE, PO_PART, PO_CLASS, PO_GLOBAL, PO_NOTFOUND };
enum { SM_CXSIZE = 30, SM_CYSIZE = 31 };
enum { COLOR_CAPTIONTEXT = 9, COLOR_INACTIVECAPTIONTEXT = 19 };

HTHEME OpenThemeData(HWND, const wchar_t *name);
HRESULT GetThemePartSize(HTHEME, HDC, int part, int state, const RECT *, int which, SIZE *);
HRESULT GetThemeMargins(HTHEME, HDC, int part, int state, int prop, const RECT *, MARGINS *);
HRESULT GetThemeColor(HTHEME, int part, int state, int prop, COLORREF *);
HRESULT GetThemeInt(HTHEME, int part, int state, int prop, int *);
HRESULT GetThemeEnumValue(HTHEME, int part, int state, int prop, int *);
HRESULT GetThemePropertyOrigin(HTHEME, int part, int state, int prop, PROPERTYORIGIN *);
HRESULT GetThemeTransitionDuration(HTHEME, int part, int from, int to, int prop, DWORD *ms);
COLORREF GetSysColor(int which);
int GetSystemMetrics(int which);
