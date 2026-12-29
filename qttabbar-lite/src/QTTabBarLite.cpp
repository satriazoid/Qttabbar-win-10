#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <exdisp.h>
#include <shldisp.h>
#include <commctrl.h>
#include <strsafe.h>
#include <cstdlib>
#include <cerrno>
#include <gdiplus.h>

// {71544241-0001-0000-0000-000000000001}
static const CLSID CLSID_QTTabBarLite =
    {0x71544241,0x0001,0x0000,{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01}};

// Context-menu handler CLSID {71544241-0002-0000-0000-000000000002}
static const CLSID CLSID_QTTabMenu =
    {0x71544241,0x0002,0x0000,{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02}};

// Shell service interface used by ShellServiceObjects.
// MinGW's shdeprecated.h declares a different IShellService (SetOwner),
// so declare the real one locally with the documented IID.
// {5836FB00-8187-11CF-A12B-00AA004AE837}
static const IID IID_IShellServiceLocal =
    {0x5836FB00,0x8187,0x11CF,{0xA1,0x2B,0x00,0xAA,0x00,0x4A,0xE8,0x37}};
struct IShellService : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetServices(IServiceProvider* pProvider) = 0;
};

static HINSTANCE g_hInst = nullptr;
static LONG g_lockCount = 0;

// ---------- config ----------
struct Cfg {
    int tabW = 120;
    int tabH = 29;
    bool loaded = false;
};
static Cfg g_cfg;

// Strip background follows Explorer's chrome color (sampled at runtime).
static COLORREF g_chromeBg = RGB(0xFA,0xFA,0xFA);

static COLORREF Shift(COLORREF c, int d) {
    int r = GetRValue(c) + d, g = GetGValue(c) + d, b = GetBValue(c) + d;
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return RGB(r, g, b);
}

static bool DarkBg(COLORREF c) {
    return (GetRValue(c) * 30 + GetGValue(c) * 59 + GetBValue(c) * 11) < 128 * 256;
}

static bool GrabInt(const char* s, const char* tag, int* out) {
    const char* open = strstr(s, tag);
    if (!open) return false;
    const char* a = open + strlen(tag);
    char* end = nullptr;
    long n = strtol(a, &end, 10);
    if (end == a) return false;
    if (n < -1000000 || n > 1000000) return false;
    *out = (int)n; return true;
}

static void Cfg_Load() {
    if (g_cfg.loaded) return;
    g_cfg.loaded = true;

    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(g_hInst, path, MAX_PATH)) return;
    if (!PathRemoveFileSpecW(path)) return;
    if (!PathAppendW(path, L"QTTabBarLiteConfig.xml")) return;

    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    DWORD sz = GetFileSize(h, nullptr);
    if (sz == INVALID_FILE_SIZE || sz > 32768) { CloseHandle(h); return; }

    char buf[32769];
    DWORD rd = 0;
    BOOL ok = ReadFile(h, buf, sz, &rd, nullptr);
    CloseHandle(h);
    if (!ok || rd == 0) return;
    buf[rd] = 0;

    int v;
    if (GrabInt(buf, "<TabWidth>", &v) && v >= 40 && v <= 400) g_cfg.tabW = v;
    if (GrabInt(buf, "<TabHeight>", &v) && v >= 16 && v <= 80) g_cfg.tabH = v;
    // Color tags are intentionally ignored: colors are theme-derived so they
    // stay correct in dark/light mode. Stale light values would break dark mode.
}

// ---------- strip ----------
static const wchar_t* STRIP_CLASS = L"QTTabBarLiteTabStrip";
struct TabInfo {
    wchar_t title[64];
    wchar_t path[260];   // target folder; empty = no navigation
};
enum { MAX_TABS = 32 };

struct FrameCtx; // defined below; strip activates tabs through it
static const wchar_t* FRAME_PROP = L"QTTabBarLiteFrameCtx";
static void NavigateTab(FrameCtx* fc, const wchar_t* path);
static void MarkNavSkip(HWND frame);
struct StripCtx {
    TabInfo tabs[MAX_TABS];
    int count = 0;
    int active = 0;
    int hover = -1;      // tab under mouse, -1 = none
    int hoverClose = -1; // tab whose close button is hovered
    bool hoverPlus = false;
    int scrollX = 0;     // horizontal scroll offset in px (0 = leftmost)
    bool hoverScrollL = false;
    bool hoverScrollR = false;
    bool dragging = false;   // a tab is being dragged to reorder it
    int dragIndex = -1;      // current index of the tab being dragged
    bool pressActive = false; // left button held; becomes a drag past the move threshold
    int downX = 0, downY = 0;
    int downTab = -1;        // tab under the press (-1 = none), action fires on LBUTTONUP
    bool downClose = false;
    bool downPlus = false;
};

static StripCtx* Strip_Get(HWND h) { return (StripCtx*)GetWindowLongPtrW(h, GWLP_USERDATA); }

static UINT Strip_Dpi(HWND hwnd) {
    UINT dpi = 96;
    HMODULE hmod = GetModuleHandleW(L"user32.dll");
    if (hmod) {
        auto GetDpiForWindow = (UINT (WINAPI*)(HWND))GetProcAddress(hmod, "GetDpiForWindow");
        if (GetDpiForWindow) dpi = GetDpiForWindow(hwnd);
    }
    return dpi ? dpi : 96;
}

// Layout helpers shared by render + hit test so glyphs, rects and clicks
// can never drift apart. All sizes scale with strip DPI.
static int Strip_Scaled(HWND h, int v96) { return MulDiv(v96, (int)Strip_Dpi(h), 96); }
static int TabGap(HWND h) { return Strip_Scaled(h, 4); }
static int PadLpx(HWND h) { return Strip_Scaled(h, 6); }
static int TabHpx(HWND h) { return Strip_Scaled(h, g_cfg.tabH); }
static int ScrollBtnW(HWND h) { return Strip_Scaled(h, 18); }
// Width of the tab row (tabs + gaps) plus the + button, ignoring the viewport.
static int ContentW(HWND h, StripCtx* c) {
    int tw = Strip_Scaled(h, g_cfg.tabW);
    return PadLpx(h) + c->count * (tw + TabGap(h)) + Strip_Scaled(h, 28) + PadLpx(h);
}
// True when the tab row is wider than the strip, so arrows are needed.
static bool NeedsScroll(HWND h, StripCtx* c, int viewW) {
    return ContentW(h, c) > viewW;
}
static int MaxScroll(HWND h, StripCtx* c, int viewW) {
    int over = ContentW(h, c) - viewW;
    return over > 0 ? over : 0;
}
static RECT ScrollLeftRect(HWND h, int stripH) {
    int w = ScrollBtnW(h);
    RECT r = {0, Strip_Scaled(h, 4), w, stripH};
    return r;
}
static RECT ScrollRightRect(HWND h, int viewW, int stripH) {
    int w = ScrollBtnW(h);
    RECT r = {viewW - w, Strip_Scaled(h, 4), viewW, stripH};
    return r;
}
static RECT TabRect(HWND h, StripCtx* c, int i, int stripH) {
    int tw = Strip_Scaled(h, g_cfg.tabW);
    int x = PadLpx(h) + i * (tw + TabGap(h)) - c->scrollX;
    RECT r = {x, Strip_Scaled(h, 4), x + tw, stripH};
    return r;
}
// One arrow click / wheel notch moves by a single tab slot.
static int ScrollStep(HWND h) {
    return Strip_Scaled(h, g_cfg.tabW) + TabGap(h);
}
static void ScrollBy(HWND h, StripCtx* c, int dx) {
    RECT rc; GetClientRect(h, &rc);
    int maxScroll = MaxScroll(h, c, rc.right);
    int v = c->scrollX + dx;
    if (v < 0) v = 0;
    if (v > maxScroll) v = maxScroll;
    if (v != c->scrollX) {
        c->scrollX = v;
        InvalidateRect(h, nullptr, FALSE);
    }
}
// Keep the active tab visible after activation / add / close.
static void EnsureVisible(HWND h, StripCtx* c) {
    RECT rc; GetClientRect(h, &rc);
    if (!NeedsScroll(h, c, rc.right)) { c->scrollX = 0; return; }
    int viewL = ScrollBtnW(h);
    int viewR = rc.right - ScrollBtnW(h);
    int sh = TabHpx(h);
    RECT r = TabRect(h, c, c->active, sh);
    if (r.left < viewL) c->scrollX -= (viewL - r.left);
    else if (r.right > viewR) c->scrollX += (r.right - viewR);
    int maxScroll = MaxScroll(h, c, rc.right);
    if (c->scrollX < 0) c->scrollX = 0;
    if (c->scrollX > maxScroll) c->scrollX = maxScroll;
}
static RECT CloseRect(HWND h, const RECT& tab, int stripH) {
    (void)stripH;
    // Glyph is arm 5 + pen 2 => 12px wide, same as the + icon. Box is 16px so
    // the glyph has 2px breathing room. Margin 8 clears the tab's rounded
    // corner (diam 12 => radius 6) so the button never spills past the tab edge.
    int sz = Strip_Scaled(h, 16);
    int m = Strip_Scaled(h, 8);
    int cy = (tab.top + tab.bottom) / 2;  // center on the tab, not the strip
    RECT r = {tab.right - sz - m, cy - sz / 2, tab.right - m, cy + sz / 2};
    return r;
}
static RECT PlusRect(HWND h, StripCtx* c, int stripH) {
    int tw = Strip_Scaled(h, g_cfg.tabW);
    int x = PadLpx(h) + c->count * (tw + TabGap(h)) - c->scrollX;
    int w = Strip_Scaled(h, 28);
    RECT r = {x, Strip_Scaled(h, 4), x + w, stripH};
    return r;
}
static bool PtIn(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
static int HitTab(HWND h, StripCtx* c, int x, int y) {
    int sh = TabHpx(h);
    RECT rc; GetClientRect(h, &rc);
    // Tabs scrolled under the arrow buttons must not be clickable.
    if (NeedsScroll(h, c, rc.right)) {
        int w = ScrollBtnW(h);
        if (x < w || x >= rc.right - w) return -1;
    }
    for (int i = 0; i < c->count; ++i) if (PtIn(TabRect(h, c, i, sh), x, y)) return i;
    return -1;
}

// GDI+ is initialized lazily on first glyph draw: GdiplusStartup must not run
// inside DllMain (loader lock), and Explorer's UI thread is the only caller.
static ULONG_PTR g_gdipToken = 0;
static void Gdip_Ensure() {
    static LONG state = 0; // 0 = not started, 1 = starting/started
    if (InterlockedCompareExchange(&state, 1, 0) == 0) {
        Gdiplus::GdiplusStartupInput in;
        Gdiplus::GdiplusStartup(&g_gdipToken, &in, nullptr);
    }
}

static void DrawX(HDC hdc, const RECT& r, COLORREF col, int arm, int penW) {
    // Same glyph metrics as DrawPlus so + and X read as one icon set.
    Gdip_Ensure();
    using namespace Gdiplus;
    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    Pen pen(Color(255, GetRValue(col), GetGValue(col), GetBValue(col)), (REAL)penW);
    pen.SetAlignment(PenAlignmentInset);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    REAL cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f, a = (REAL)arm;
    g.DrawLine(&pen, cx - a, cy - a, cx + a, cy + a);
    g.DrawLine(&pen, cx + a, cy - a, cx - a, cy + a);
}
static void DrawPlus(HDC hdc, const RECT& r, COLORREF col, int arm, int penW) {
    Gdip_Ensure();
    using namespace Gdiplus;
    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    Pen pen(Color(255, GetRValue(col), GetGValue(col), GetBValue(col)), (REAL)penW);
    pen.SetAlignment(PenAlignmentInset);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    REAL cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f, a = (REAL)arm;
    g.DrawLine(&pen, cx - a, cy, cx + a, cy);
    g.DrawLine(&pen, cx, cy - a, cx, cy + a);
}
// Chevron for the scroll arrows: same arm/pen metrics as + and X.
static void DrawChevron(HDC hdc, const RECT& r, COLORREF col, int arm, int penW, bool left) {
    Gdip_Ensure();
    using namespace Gdiplus;
    Graphics g(hdc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    Pen pen(Color(255, GetRValue(col), GetGValue(col), GetBValue(col)), (REAL)penW);
    pen.SetAlignment(PenAlignmentInset);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    REAL cx = (r.left + r.right) * 0.5f, cy = (r.top + r.bottom) * 0.5f;
    REAL dx = left ? -(REAL)arm / 2 : (REAL)arm / 2, a = (REAL)arm;
    g.DrawLine(&pen, cx - dx, cy - a, cx + dx, cy);
    g.DrawLine(&pen, cx + dx, cy, cx - dx, cy + a);
}

static void Strip_Render(HDC hdc, HWND hwnd, StripCtx* c, const RECT& rc) {
    bool dark = DarkBg(g_chromeBg);
    COLORREF fg = dark ? RGB(0xE0,0xE0,0xE0) : RGB(0x20,0x20,0x20);
    COLORREF fgMuted = Shift(fg, dark ? -36 : 28);
    COLORREF line = dark ? RGB(0x45,0x45,0x45) : RGB(0xC4,0xC4,0xC4);
    COLORREF accent = RGB(0x00,0x78,0xD7);
    int stripH = rc.bottom;
    HBRUSH bg = CreateSolidBrush(g_chromeBg);
    FillRect(hdc, &rc, bg); DeleteObject(bg);

    HFONT font = CreateFontW(-MulDiv(9, (int)Strip_Dpi(hwnd), 72), 0, 0, 0, FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT oldFont = font ? (HFONT)SelectObject(hdc, font) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    int diam = Strip_Scaled(hwnd, 12);
    int penW = Strip_Scaled(hwnd, 2) ? Strip_Scaled(hwnd, 2) : 1;
    bool scroll = NeedsScroll(hwnd, c, rc.right);
    // Clamp the offset so the row can never be scrolled past its ends.
    int maxScroll = MaxScroll(hwnd, c, rc.right);
    if (c->scrollX > maxScroll) c->scrollX = maxScroll;
    if (c->scrollX < 0) c->scrollX = 0;
    // Viewport for tabs: inset by the arrow buttons when scrolling is active.
    int viewL = scroll ? ScrollBtnW(hwnd) : 0;
    int viewR = scroll ? rc.right - ScrollBtnW(hwnd) : rc.right;
    HRGN clip = CreateRectRgn(viewL, 0, viewR, rc.bottom);
    SelectClipRgn(hdc, clip);

    for (int i = 0; i < c->count; ++i) {
        bool active = (i == c->active);
        bool hover = (i == c->hover);
        bool closeHot = (i == c->hoverClose);
        RECT r = TabRect(hwnd, c, i, stripH);
        if (r.right <= viewL || r.left >= viewR) continue;  // fully off-screen
        COLORREF fill = closeHot ? RGB(0xE8,0x11,0x23)
                       : active ? Shift(g_chromeBg, dark ? 26 : 12)
                      : hover ? Shift(g_chromeBg, dark ? 12 : -10)
                              : g_chromeBg;
        HBRUSH b = CreateSolidBrush(fill);
        HPEN p = CreatePen(PS_SOLID, 1, closeHot ? RGB(0xE8,0x11,0x23)
                                              : (active || hover) ? line : g_chromeBg);
        HGDIOBJ ob = SelectObject(hdc, b);
        HGDIOBJ open = SelectObject(hdc, p);
        RoundRect(hdc, r.left, r.top, r.right, r.bottom, diam, diam);
        SelectObject(hdc, ob); SelectObject(hdc, open);
        DeleteObject(b); DeleteObject(p);
        if (active && !closeHot) { // accent bar inset from rounded corners
            HPEN pa = CreatePen(PS_SOLID, Strip_Scaled(hwnd, 3), accent);
            HPEN oa = (HPEN)SelectObject(hdc, pa);
            int ins = Strip_Scaled(hwnd, 8);
            MoveToEx(hdc, r.left + ins, r.top + 1, nullptr);
            LineTo(hdc, r.right - ins, r.top + 1);
            SelectObject(hdc, oa); DeleteObject(pa);
        }
        RECT cr = CloseRect(hwnd, r, stripH);
        RECT tr = {r.left + Strip_Scaled(hwnd, 10), r.top, cr.left - Strip_Scaled(hwnd, 6), r.bottom};
        if (tr.right > tr.left) {
            SetTextColor(hdc, closeHot ? RGB(0xFF,0xFF,0xFF) : (active ? fg : fgMuted));
            DrawTextW(hdc, c->tabs[i].title, -1, &tr,
                      DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (i == c->hoverClose) {
            DrawX(hdc, cr, RGB(0xFF,0xFF,0xFF), Strip_Scaled(hwnd, 5), penW);
        } else {
            DrawX(hdc, cr, (active || hover) ? fg : fgMuted, Strip_Scaled(hwnd, 5), penW);
        }
    }
    // new-tab (+) button: same chrome as tabs, glyph drawn not text
    RECT pr = PlusRect(hwnd, c, stripH);
    if (pr.right <= viewR && pr.left >= viewL) {
        if (c->hoverPlus) {
            COLORREF fill = Shift(g_chromeBg, dark ? 12 : -10);
            HBRUSH hb = CreateSolidBrush(fill);
            HPEN hp = CreatePen(PS_SOLID, 1, line);
            HGDIOBJ ob3 = SelectObject(hdc, hb);
            HGDIOBJ op3 = SelectObject(hdc, hp);
            RoundRect(hdc, pr.left, pr.top, pr.right, pr.bottom, diam, diam);
            SelectObject(hdc, ob3); SelectObject(hdc, op3);
            DeleteObject(hb); DeleteObject(hp);
        }
        DrawPlus(hdc, pr, fg, Strip_Scaled(hwnd, 5), penW);
    }
    SelectClipRgn(hdc, nullptr);
    DeleteObject(clip);
    // Scroll arrows: only when the tab row overflows the strip.
    if (scroll) {
        RECT lr = ScrollLeftRect(hwnd, stripH);
        RECT rr = ScrollRightRect(hwnd, rc.right, stripH);
        bool canL = c->scrollX > 0;
        bool canR = c->scrollX < maxScroll;
        if (c->hoverScrollL && canL) {
            HBRUSH hb = CreateSolidBrush(Shift(g_chromeBg, dark ? 12 : -10));
            HPEN hp = CreatePen(PS_SOLID, 1, line);
            HGDIOBJ ob4 = SelectObject(hdc, hb);
            HGDIOBJ op4 = SelectObject(hdc, hp);
            RoundRect(hdc, lr.left, lr.top, lr.right, lr.bottom, diam, diam);
            SelectObject(hdc, ob4); SelectObject(hdc, op4);
            DeleteObject(hb); DeleteObject(hp);
        }
        if (c->hoverScrollR && canR) {
            HBRUSH hb = CreateSolidBrush(Shift(g_chromeBg, dark ? 12 : -10));
            HPEN hp = CreatePen(PS_SOLID, 1, line);
            HGDIOBJ ob4 = SelectObject(hdc, hb);
            HGDIOBJ op4 = SelectObject(hdc, hp);
            RoundRect(hdc, rr.left, rr.top, rr.right, rr.bottom, diam, diam);
            SelectObject(hdc, ob4); SelectObject(hdc, op4);
            DeleteObject(hb); DeleteObject(hp);
        }
        DrawChevron(hdc, lr, canL ? fg : fgMuted, Strip_Scaled(hwnd, 5), penW, true);
        DrawChevron(hdc, rr, canR ? fg : fgMuted, Strip_Scaled(hwnd, 5), penW, false);
    }
    if (oldFont) SelectObject(hdc, oldFont);
    if (font) DeleteObject(font);
}

static void Strip_Paint(HWND hwnd, StripCtx* c) {
    PAINTSTRUCT ps; HDC hdcScreen = BeginPaint(hwnd, &ps);
    RECT rc; GetClientRect(hwnd, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) { EndPaint(hwnd, &ps); return; }

    // Double-buffer: compose the whole strip in memory, then blit once. Avoids
    // the white flash on resize (unpainted background showing through mid-repaint).
    HDC hdc = CreateCompatibleDC(hdcScreen);
    HBITMAP bmp = CreateCompatibleBitmap(hdcScreen, rc.right, rc.bottom);
    HBITMAP obmp = (HBITMAP)SelectObject(hdc, bmp);

    Strip_Render(hdc, hwnd, c, rc);

    BitBlt(hdcScreen, 0, 0, rc.right, rc.bottom, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, obmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
    EndPaint(hwnd, &ps);
}

static void ActivateTab(HWND strip, StripCtx* c, int idx) {
    if (!c || idx < 0 || idx >= c->count) return;
    c->active = idx;
    EnsureVisible(strip, c);
    HWND frame = GetAncestor(strip, GA_ROOT);
    FrameCtx* fc = frame ? (FrameCtx*)GetPropW(frame, FRAME_PROP) : nullptr;
    if (fc) {
        MarkNavSkip(frame);
        NavigateTab(fc, c->tabs[idx].path);
    }
    InvalidateRect(strip, nullptr, TRUE);
}

static bool PickFolder(HWND owner, wchar_t* out, int cch) {
    BROWSEINFOW bi = {0};
    bi.hwndOwner = owner;
    bi.lpszTitle = L"Pilih folder untuk tab baru";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return false;
    bool ok = SHGetPathFromIDListW(pidl, out) != FALSE;
    CoTaskMemFree(pidl);
    if (ok) out[cch - 1] = 0;
    return ok;
}

static LRESULT CALLBACK StripProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    StripCtx* c = Strip_Get(hwnd);
    switch (msg) {
    case WM_ERASEBKGND: return 1;  // background fully painted in WM_PAINT (no flash)
    case WM_SIZE: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_PAINT: if (c) Strip_Paint(hwnd, c); return 0;
    case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
    case WM_KEYDOWN:
        if (!c) break;
        if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == VK_TAB && c->count > 1) {
            ActivateTab(hwnd, c, (c->active + 1) % c->count);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (!c) break; {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            int sh = TabHpx(hwnd);
            RECT rc; GetClientRect(hwnd, &rc);
            bool scroll = NeedsScroll(hwnd, c, rc.right);
            if (scroll && PtIn(ScrollLeftRect(hwnd, sh), x, y)) {
                ScrollBy(hwnd, c, -ScrollStep(hwnd));
                return 0;
            }
            if (scroll && PtIn(ScrollRightRect(hwnd, rc.right, sh), x, y)) {
                ScrollBy(hwnd, c, ScrollStep(hwnd));
                return 0;
            }
            int idx = HitTab(hwnd, c, x, y);
            bool onClose = (idx >= 0 &&
                           PtIn(CloseRect(hwnd, TabRect(hwnd, c, idx, sh), sh), x, y));
            bool onPlus = (idx < 0) && PtIn(PlusRect(hwnd, c, sh), x, y);
            // Defer the click action to LBUTTONUP so a press that moves past the
            // threshold becomes a strip drag instead (grab any spot to move it).
            c->pressActive = true;
            c->downX = x; c->downY = y;
            c->downTab = onPlus ? -1 : idx;
            c->downClose = onClose;
            c->downPlus = onPlus;
            SetCapture(hwnd);
        }
        return 0;
    case WM_LBUTTONUP:
        if (!c) break; {
            if (c->dragging) {
                c->dragging = false;
            } else if (c->pressActive) {
                if (c->downPlus) {
                    if (c->count < MAX_TABS) {
                        wchar_t folder[260];
                        if (PickFolder(hwnd, folder, 260)) {
                            lstrcpynW(c->tabs[c->count].path, folder, 260);
                            const wchar_t* name = PathFindFileNameW(folder);
                            lstrcpynW(c->tabs[c->count].title, (name && *name) ? name : folder, 64);
                            c->count++;
                            ActivateTab(hwnd, c, c->count - 1);
                        }
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (c->downTab >= 0) {
                    if (c->downClose) {
                        for (int i = c->downTab; i < c->count - 1; ++i)
                            c->tabs[i] = c->tabs[i + 1];
                        c->count--;
                        if (c->count == 0) c->active = 0;
                        else if (c->active >= c->count) c->active = c->count - 1;
                        if (c->hover >= c->count) c->hover = -1;
                        c->hoverClose = -1;
                        EnsureVisible(hwnd, c);
                    } else {
                        ActivateTab(hwnd, c, c->downTab);
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            c->pressActive = false;
            ReleaseCapture();
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (!c) break; {
            RECT rc; GetClientRect(hwnd, &rc);
            if (!NeedsScroll(hwnd, c, rc.right)) break;
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            ScrollBy(hwnd, c, delta > 0 ? -ScrollStep(hwnd) : ScrollStep(hwnd));
        }
        return 0;
    case WM_MOUSEMOVE:
        if (!c) break; {
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (c->pressActive && !c->dragging && c->downTab >= 0 && !c->downClose) {
                int dx = x - c->downX;
                if (dx > 4 || dx < -4) {  // moved past threshold: tab press becomes a tab drag
                    c->dragging = true;
                    c->dragIndex = c->downTab;
                }
            }
            if (c->dragging) {
                // Live-reorder: as the pointer crosses tab boundaries, swap the
                // dragged tab with the one it passes over.
                int sh = TabHpx(hwnd);
                int overIdx = HitTab(hwnd, c, x, y);
                if (overIdx >= 0 && overIdx != c->dragIndex) {
                    TabInfo t = c->tabs[c->dragIndex];
                    c->tabs[c->dragIndex] = c->tabs[overIdx];
                    c->tabs[overIdx] = t;
                    if (c->active == c->dragIndex) c->active = overIdx;
                    else if (c->active == overIdx) c->active = c->dragIndex;
                    c->dragIndex = overIdx;
                    c->hover = overIdx;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            int sh = TabHpx(hwnd);
            RECT rc; GetClientRect(hwnd, &rc);
            bool scroll = NeedsScroll(hwnd, c, rc.right);
            int idx = HitTab(hwnd, c, x, y);
            int newClose = (idx >= 0 && PtIn(CloseRect(hwnd, TabRect(hwnd, c, idx, sh), sh), x, y)) ? idx : -1;
            bool newPlus = PtIn(PlusRect(hwnd, c, sh), x, y);
            bool newL = scroll && PtIn(ScrollLeftRect(hwnd, sh), x, y);
            bool newR = scroll && PtIn(ScrollRightRect(hwnd, rc.right, sh), x, y);
            if (idx != c->hover || newClose != c->hoverClose || newPlus != c->hoverPlus ||
                newL != c->hoverScrollL || newR != c->hoverScrollR) {
                c->hover = idx;
                c->hoverClose = newClose;
                c->hoverPlus = newPlus;
                c->hoverScrollL = newL;
                c->hoverScrollR = newR;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (!c) break;
        if (c->hover != -1 || c->hoverClose != -1 || c->hoverPlus ||
            c->hoverScrollL || c->hoverScrollR) {
            c->hover = -1; c->hoverClose = -1; c->hoverPlus = false;
            c->hoverScrollL = false; c->hoverScrollR = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MBUTTONDOWN:
        if (!c) break; {
            int idx = HitTab(hwnd, c, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (idx >= 0) {
                for (int i = idx; i < c->count - 1; ++i)
                    c->tabs[i] = c->tabs[i + 1];
                c->count--;
                if (c->count == 0) c->active = 0;
                else if (c->active >= c->count) c->active = c->count - 1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void Strip_RegisterClass() {
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = StripProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = STRIP_CLASS;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;  // painted entirely in WM_PAINT (no flash)
    wc.style = CS_HREDRAW | CS_VREDRAW;
    RegisterClassExW(&wc);
}

static HWND Strip_Create(HWND parent) {
    StripCtx* c = new StripCtx();
    lstrcpynW(c->tabs[0].title, L"C:\\", 64);
    lstrcpynW(c->tabs[0].path, L"C:\\", 260);  // default folder
    c->count = 1;
    int tabH = MulDiv(g_cfg.tabH, (int)Strip_Dpi(parent), 96);
    HWND h = CreateWindowExW(0, STRIP_CLASS, L"", WS_CHILD,
                             0, 0, 1, tabH, parent, nullptr, g_hInst, nullptr);
    if (h) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)c);
    return h;
}

// ---------- frame subclass ----------
struct FrameCtx {
    HWND frame = nullptr;   // top-level cabinet frame (strip parent/owner)
    HWND browserHwnd = nullptr; // HWND from IShellBrowser::GetWindow (ShellWindows match)
    HWND rebar = nullptr;   // address band; strip anchors under it
    HWND defview = nullptr; // file pane; strip starts at its left edge (nav pane stays visible)
    HWND strip = nullptr;
    IShellBrowser* browser = nullptr;
    int subId = 1;
    int syncSkip = 0;       // ticks to skip path sync after a programmatic nav
    int anchorY = -1;       // cached strip top from the ReBar bottom (absolute, never drifts)
    HWND hostSub = nullptr; // DefView host (CtrlNotifySink) subclassed by HostProc
    HWND defSub = nullptr;  // DefView subclassed by DefViewSizeProc
    FrameCtx* next = nullptr;
};

static HWND g_frame = nullptr;
static FrameCtx* g_frameList = nullptr;

static void NavigateTab(FrameCtx* fc, const wchar_t* path) {
    if (!fc || !fc->browser || !path || path[0] == L'\0') return;
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (SUCCEEDED(SHParseDisplayName(path, nullptr, &pidl, 0, nullptr)) && pidl) {
        fc->browser->BrowseObject(pidl, SBSP_ABSOLUTE);
        CoTaskMemFree(pidl);
    }
}
static void MarkNavSkip(HWND frame) {
    FrameCtx* fc = frame ? (FrameCtx*)GetPropW(frame, FRAME_PROP) : nullptr;
    if (fc) fc->syncSkip = 3;
}
// Read the folder currently shown in the file pane. Returns false when the
// view is not a filesystem folder (e.g. virtual namespace) or not ready.
static bool GetCurrentFolderPath(FrameCtx* fc, wchar_t* out, int cch) {
    if (!fc || !fc->frame || !out || cch <= 0) return false;
    // Modern Explorer (DirectUI) views do not expose IPersistFolder2 or
    // IShellFolder via GetItemObject. Enumerate ShellWindows, match the
    // IWebBrowser2 whose HWND belongs to this frame, then read the folder
    // path through IShellFolderViewDual -> Folder2 -> FolderItem::get_Path.
    IShellWindows* sw = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL,
                                IID_IShellWindows, (void**)&sw)) || !sw)
        return false;
    bool ok = false;
    long count = 0;
    sw->get_Count(&count);
    for (long i = 0; i < count && !ok; ++i) {
        VARIANT vi; VariantInit(&vi); vi.vt = VT_I4; vi.lVal = i;
        IDispatch* disp = nullptr;
        if (FAILED(sw->Item(vi, &disp)) || !disp) continue;
        IWebBrowser2* wb = nullptr;
        if (SUCCEEDED(disp->QueryInterface(IID_IWebBrowser2, (void**)&wb)) && wb) {
            LONG_PTR hw = 0;
            wb->get_HWND(&hw);
            HWND w = (HWND)hw;
            bool match = (w == fc->frame) || (w == fc->browserHwnd) ||
                         (w && GetAncestor(w, GA_ROOT) == fc->frame);
            if (match) {
                IDispatch* doc = nullptr;
                if (SUCCEEDED(wb->get_Document(&doc)) && doc) {
                    IShellFolderViewDual* fvd = nullptr;
                    if (SUCCEEDED(doc->QueryInterface(IID_IShellFolderViewDual,
                                                     (void**)&fvd)) && fvd) {
                        Folder* f = nullptr;
                        if (SUCCEEDED(fvd->get_Folder(&f)) && f) {
                            Folder2* f2 = nullptr;
                            if (SUCCEEDED(f->QueryInterface(IID_Folder2, (void**)&f2))
                                && f2) {
                                FolderItem* self = nullptr;
                                if (SUCCEEDED(f2->get_Self(&self)) && self) {
                                    BSTR p = nullptr;
                                    if (SUCCEEDED(self->get_Path(&p)) && p && p[0]) {
                                        // Skip virtual namespace paths (::GUID).
                                        if (p[0] != L':' || p[1] != L':') {
                                            lstrcpynW(out, p, cch);
                                            ok = true;
                                        }
                                    }
                                    if (p) SysFreeString(p);
                                    self->Release();
                                }
                                f2->Release();
                            }
                            f->Release();
                        }
                        fvd->Release();
                    }
                    doc->Release();
                }
            }
            wb->Release();
        }
        disp->Release();
    }
    sw->Release();
    return ok;
}
// Keep the active tab's path/title in sync with the real Explorer location.
// Called from the frame timer so address-bar typing, folder clicks and
// back/forward all get tracked without an event sink.
static void SyncActiveTab(FrameCtx* fc) {
    if (!fc || !fc->strip) return;
    StripCtx* c = Strip_Get(fc->strip);
    if (!c || c->count <= 0 || c->active < 0 || c->active >= c->count) return;
    wchar_t cur[260] = {0};
    if (!GetCurrentFolderPath(fc, cur, 260)) return;
    TabInfo& t = c->tabs[c->active];
    if (lstrcmpiW(t.path, cur) == 0) return;  // nothing changed
    lstrcpynW(t.path, cur, 260);
    const wchar_t* name = PathFindFileNameW(cur);
    lstrcpynW(t.title, (name && *name) ? name : cur, 64);
    InvalidateRect(fc->strip, nullptr, TRUE);
}

static HHOOK g_keyboardHook = nullptr;
static void UninstallKeyboardHook();
static HWND FindReBar(HWND root);
static HWND FindDefView(HWND root);
static void LayoutStrip(FrameCtx* fc);
static const UINT_PTR STRIP_TIMER_ID = 0x51554;

static LRESULT CALLBACK FrameProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                  UINT_PTR /*idSubclass*/, DWORD_PTR /*refData*/) {
    FrameCtx* fc = (FrameCtx*)GetPropW(hwnd, FRAME_PROP);
    if (!fc) return DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == WM_TIMER && wp == STRIP_TIMER_ID) {
        LayoutStrip(fc);  // nav-pane splitter drags fire no frame WM_SIZE
        if (fc->syncSkip > 0) fc->syncSkip--;
        else SyncActiveTab(fc);
        return 0;
    }
    if (msg == WM_SIZE && fc->strip) {
        LRESULT r = DefSubclassProc(hwnd, msg, wp, lp);  // Explorer lays out first
        LayoutStrip(fc);
        return r;
    }
    // Wheel goes to the focused window, not the one under the cursor, so the
    // strip never sees it on its own. Forward when the cursor is over the strip.
    if (msg == WM_MOUSEWHEEL && fc->strip && IsWindow(fc->strip)) {
        POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT sr; GetWindowRect(fc->strip, &sr);
        if (PtIn(sr, pt.x, pt.y)) {
            SendMessageW(fc->strip, WM_MOUSEWHEEL, wp, lp);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) {
        KillTimer(hwnd, STRIP_TIMER_ID);
        if (fc->strip) DestroyWindow(fc->strip);
        if (fc->browser) { fc->browser->Release(); fc->browser = nullptr; }
        RemovePropW(hwnd, FRAME_PROP);
        RemoveWindowSubclass(hwnd, FrameProc, fc->subId);
        // unlink from list
        FrameCtx** it = &g_frameList;
        while (*it) {
            if (*it == fc) { *it = fc->next; break; }
            it = &(*it)->next;
        }
        if (g_frame == hwnd) g_frame = nullptr;
        delete fc;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void UnhookFrame() {
    while (g_frameList) {
        FrameCtx* fc = g_frameList;
        if (fc->frame && IsWindow(fc->frame)) {
            KillTimer(fc->frame, STRIP_TIMER_ID);
            RemoveWindowSubclass(fc->frame, FrameProc, fc->subId);
            RemovePropW(fc->frame, FRAME_PROP);
        }
        g_frameList = fc->next;
        if (fc->browser) fc->browser->Release();
        delete fc;
    }
    g_frame = nullptr;
    UninstallKeyboardHook();
}

// Thread-local keyboard hook (KI-2). Scoped to the Explorer UI thread that
// loaded us, so Ctrl+TAB in other apps is untouched.
static LRESULT CALLBACK KeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && wParam == VK_TAB && (GetKeyState(VK_CONTROL) & 0x8000)) {
        FrameCtx* fc = g_frame ? (FrameCtx*)GetPropW(g_frame, FRAME_PROP) : nullptr;
        if (fc && fc->strip) {
            StripCtx* c = Strip_Get(fc->strip);
            if (c && c->count > 1) {
                bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                int n = c->count;
                int idx = back ? (c->active - 1 + n) % n : (c->active + 1) % n;
                ActivateTab(fc->strip, c, idx);
                return 1;
            }
        }
    }
    return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
}

static void InstallKeyboardHook() {
    if (!g_keyboardHook)
        g_keyboardHook = SetWindowsHookExW(WH_KEYBOARD, KeyboardProc, g_hInst,
                                           GetCurrentThreadId());
}

static void UninstallKeyboardHook() {
    if (g_keyboardHook) {
        UnhookWindowsHookEx(g_keyboardHook);
        g_keyboardHook = nullptr;
    }
}

static HWND FindReBar(HWND root) {
    struct Ctx { HWND found; } c{nullptr};
    EnumChildWindows(root, [](HWND h, LPARAM lp)->BOOL {
        wchar_t cls[64];
        GetClassNameW(h, cls, 64);
        if (lstrcmpW(cls, L"ReBarWindow32") == 0) {
            RECT r; GetWindowRect(h, &r);
            if (r.right - r.left > 200) { reinterpret_cast<Ctx*>(lp)->found = h; return FALSE; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&c));
    return c.found;
}

static HWND FindDefView(HWND root) {
    struct Ctx { HWND found; } c{nullptr};
    EnumChildWindows(root, [](HWND h, LPARAM lp)->BOOL {
        wchar_t cls[64];
        GetClassNameW(h, cls, 64);
        if (lstrcmpW(cls, L"SHELLDLL_DefView") == 0) {
            RECT r; GetWindowRect(h, &r);
            if (r.right - r.left > 200) { reinterpret_cast<Ctx*>(lp)->found = h; return FALSE; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&c));
    return c.found;
}

// Explorer's DirectUI layout positions the DefView host (CtrlNotifySink)
// inside DirectUIHWND with absolute proposals (x=navWidth, y=0, size=rest),
// confirmed by logging its WM_WINDOWPOSCHANGING during resizes. Reserve the
// strip height by adjusting that proposal here: y += stripH, cy -= stripH.
// DirectUI recomputes the proposal from its own layout state on the next
// pass (it does not read back the HWND rect), so repeated passes cannot
// accumulate — unlike moving DefView from a timer, which Explorer's frame
// layout re-adds on every pass (measured drift +189/+162 per push).
static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                 UINT_PTR /*idSubclass*/, DWORD_PTR refData) {
    if (msg == WM_WINDOWPOSCHANGING && lp) {
        FrameCtx* fc = (FrameCtx*)refData;
        WINDOWPOS* p = (WINDOWPOS*)lp;
        if (fc && fc->strip && !(p->flags & (SWP_NOMOVE | SWP_NOSIZE)) &&
            p->y >= -2 && p->y <= 2) {
            int h = TabHpx(fc->frame);
            if (p->cy > h + 40) {
                p->y += h;
                p->cy -= h;
            }
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// The host sizes DefView from its own (unadjusted) layout rect, so DefView
// can be taller than the adjusted host and its bottom row is clipped.
// Clamp DefView's proposed height to the host's client height; proposals
// that already fit are left untouched.
static LRESULT CALLBACK DefViewSizeProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                        UINT_PTR /*idSubclass*/, DWORD_PTR refData) {
    if (msg == WM_WINDOWPOSCHANGING && lp) {
        FrameCtx* fc = (FrameCtx*)refData;
        WINDOWPOS* p = (WINDOWPOS*)lp;
        HWND host = GetParent(hwnd);
        if (fc && host && host == fc->hostSub &&
            !(p->flags & (SWP_NOMOVE | SWP_NOSIZE))) {
            RECT hc; GetClientRect(host, &hc);
            if (p->cy > hc.bottom && p->y + p->cy > hc.bottom) {
                p->cy = hc.bottom - p->y;
            }
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// Strip layout: the strip sits under the address band, starting at the file
// pane's left edge so the nav pane (Quick Access tree) is never covered.
// The strip top is an absolute anchor taken from the ReBar bottom and cached
// in FrameCtx; it is never derived from the pane position, so repeated
// layout ticks cannot drift the strip downward. The strip's height is
// reserved inside Explorer's own layout by adjusting the DefView host's
// proposed rect in WM_WINDOWPOSCHANGING (HostProc below); the pane window
// itself is never moved from a timer, because Explorer's frame layout
// re-adds external moves on every pass (measured drift), and DefView never
// receives WM_WINDOWPOSCHANGING (Explorer sizes it through its host).
static void LayoutStrip(FrameCtx* fc) {
    if (!fc || !fc->strip || !fc->frame || !IsWindow(fc->strip)) return;
    HWND frame = fc->frame;
    RECT rc; GetClientRect(frame, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    if (!fc->rebar || !IsWindow(fc->rebar)) fc->rebar = FindReBar(frame);
    if (!fc->defview || !IsWindow(fc->defview)) fc->defview = FindDefView(frame);

    int anchorX = 0, anchorY = -1;
    RECT dr = {};
    POINT dtl = {};
    if (fc->rebar && IsWindow(fc->rebar)) {
        RECT rr; GetWindowRect(fc->rebar, &rr);
        POINT tl = {rr.left, rr.bottom}; ScreenToClient(frame, &tl);
        anchorX = tl.x; anchorY = tl.y;
        fc->anchorY = anchorY;
    }
    if (fc->defview && IsWindow(fc->defview)) {
        GetWindowRect(fc->defview, &dr);
        dtl = {dr.left, dr.top}; ScreenToClient(frame, &dtl);
        anchorX = dtl.x;
        if (anchorY < 0)
            anchorY = fc->anchorY >= 0 ? fc->anchorY : dtl.y;
    }
    if (anchorY < 0) return;  // no anchor yet; try again next tick

    int x = anchorX, y = anchorY;
    if (x < 0) x = 0;
    if (x > rc.right - 80) x = rc.right > 80 ? rc.right - 80 : 0;
    int w = rc.right - x, h = TabHpx(frame);

    RECT cur; GetWindowRect(fc->strip, &cur);
    POINT ctl = {cur.left, cur.top}; ScreenToClient(frame, &ctl);
    RECT oldClient = {ctl.x, ctl.y, ctl.x + (cur.right - cur.left),
                      ctl.y + (cur.bottom - cur.top)};
    bool vis = (GetWindowLongPtrW(fc->strip, GWL_STYLE) & WS_VISIBLE) != 0;
    bool placed = vis && ctl.x == x && ctl.y == y &&
                  (cur.right - cur.left) == w && (cur.bottom - cur.top) == h;
    if (!placed) {
        // Erase the vacated rect first; SWP_NOREDRAW alone leaves a ghost bar.
        InvalidateRect(frame, &oldClient, TRUE);
        SetWindowPos(fc->strip, HWND_TOP, x, y, w, h, SWP_NOREDRAW | SWP_NOOWNERZORDER);
        if (!vis) ShowWindow(fc->strip, SW_SHOWNOACTIVATE);
        InvalidateRect(fc->strip, nullptr, FALSE);
    }

    // Reserve the strip height inside Explorer's own layout: subclass the
    // DefView host (CtrlNotifySink) once and adjust its proposed rect in
    // WM_WINDOWPOSCHANGING (HostProc); also clamp DefView to the host's
    // client height (DefViewSizeProc). A recreated host/DefView is
    // re-subclassed on a later tick. Never move these windows from a timer:
    // Explorer's frame layout re-adds external moves on every pass.
    if (fc->defview && IsWindow(fc->defview)) {
        HWND host = GetParent(fc->defview);
        if (host && host != frame && fc->hostSub != host) {
            SetWindowSubclass(host, HostProc, 1, (DWORD_PTR)fc);
            fc->hostSub = host;
            HWND hp = GetParent(host);
            // Nudge the host with its current rect so the reserve applies
            // immediately instead of waiting for Explorer's next layout pass.
            RECT hr; GetWindowRect(host, &hr);
            POINT ht = {hr.left, hr.top};
            if (hp) ScreenToClient(hp, &ht);
            SetWindowPos(host, nullptr, ht.x, ht.y, hr.right - hr.left,
                         hr.bottom - hr.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (fc->defSub != fc->defview) {
            SetWindowSubclass(fc->defview, DefViewSizeProc, 1, (DWORD_PTR)fc);
            fc->defSub = fc->defview;
        }
    }
}

// Detect Explorer's theme from the registry (reliable even when the window is
// off-screen, where pixel sampling returns black). AppsUseLightTheme=0 => dark.
static void SampleChrome(HWND /*frame*/) {
    DWORD light = 1, sz = sizeof(light);
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &k) == ERROR_SUCCESS) {
        RegQueryValueExW(k, L"AppsUseLightTheme", nullptr, nullptr, (BYTE*)&light, &sz);
        RegCloseKey(k);
    }
    g_chromeBg = light ? RGB(0xF3,0xF3,0xF3) : RGB(0x20,0x20,0x20);
}

static void HookFrame(HWND browserWin, IShellBrowser* browser) {
    if (!browserWin) return;
    HWND frame = GetAncestor(browserWin, GA_ROOT);
    if (!frame) frame = browserWin;
    FrameCtx* existing = (FrameCtx*)GetPropW(frame, FRAME_PROP);
    if (existing) { // already hooked; just attach browser if missing
        if (browser && !existing->browser) { existing->browser = browser; browser->AddRef(); }
        return;
    }
    Cfg_Load();
    Strip_RegisterClass();
    SampleChrome(frame);
    FrameCtx* fc = new FrameCtx();
    fc->frame = frame;
    fc->browserHwnd = browserWin;
    fc->rebar = FindReBar(frame);
    fc->strip = Strip_Create(frame);   // overlay child of frame; pane untouched
    if (browser) { fc->browser = browser; browser->AddRef(); }
    fc->next = g_frameList;
    g_frameList = fc;
    SetPropW(frame, FRAME_PROP, fc);
    SetWindowSubclass(frame, FrameProc, fc->subId, 0);
    g_frame = frame;
    InstallKeyboardHook();
    LayoutStrip(fc);  // placed correctly before first show; hidden until now
    SetTimer(frame, STRIP_TIMER_ID, 500, nullptr);
}

// ---------- COM object ----------
class QTTabBarLite : public IShellService, public IObjectWithSite {
public:
    QTTabBarLite() { InterlockedIncrement(&g_lockCount); }
    ~QTTabBarLite() { InterlockedDecrement(&g_lockCount); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IShellServiceLocal)
            *ppv = static_cast<IShellService*>(this);
        else if (riid == IID_IObjectWithSite)
            *ppv = static_cast<IObjectWithSite*>(this);
        if (*ppv) { AddRef(); return S_OK; }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&m_ref); }
    STDMETHODIMP_(ULONG) Release() {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) { delete this; return 0; }
        return r;
    }

    STDMETHODIMP SetServices(IServiceProvider* pSP) {
        if (!pSP) return E_POINTER;
        IShellBrowser* sb = nullptr;
        if (SUCCEEDED(pSP->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void**)&sb)) && sb) {
            HWND frame = nullptr;
            sb->GetWindow(&frame);
            HookFrame(frame, sb);
            sb->Release();
        }
        return S_OK;
    }

    STDMETHODIMP SetSite(IUnknown* site) {
        if (m_site) { m_site->Release(); m_site = nullptr; }
        m_site = site;
        if (site) {
            IShellBrowser* sb = nullptr;
            if (SUCCEEDED(site->QueryInterface(IID_IShellBrowser, (void**)&sb)) && sb) {
                HWND frame = nullptr;
                sb->GetWindow(&frame);
                HookFrame(frame, sb);
                sb->Release();
            } else {
                // Some hosts hand us a service provider instead of a browser.
                IServiceProvider* sp = nullptr;
                if (SUCCEEDED(site->QueryInterface(IID_IServiceProvider, (void**)&sp)) && sp) {
                    if (SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void**)&sb)) && sb) {
                        HWND frame = nullptr;
                        sb->GetWindow(&frame);
                        HookFrame(frame, sb);
                        sb->Release();
                    }
                    sp->Release();
                }
            }
        }
        return S_OK;
    }
    STDMETHODIMP GetSite(REFIID riid, void** ppv) {
        if (!m_site) return E_FAIL;
        return m_site->QueryInterface(riid, ppv);
    }

private:
    LONG m_ref = 1;
    IUnknown* m_site = nullptr;
};

// ---------- class factory ----------
class QTTabBarFactory : public IClassFactory {
public:
    QTTabBarFactory() { InterlockedIncrement(&g_lockCount); }
    ~QTTabBarFactory() { InterlockedDecrement(&g_lockCount); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IClassFactory)
            *ppv = static_cast<IClassFactory*>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }

    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) {
        if (outer) return CLASS_E_NOAGGREGATION;
        QTTabBarLite* obj = new QTTabBarLite();
        HRESULT hr = obj->QueryInterface(riid, ppv);
        obj->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL) { return S_OK; }
};

// ---------- shared: open folder in a new tab of the active frame ----------
static void OpenInNewTab(const wchar_t* path) {
    if (!path || !path[0]) return;
    FrameCtx* fc = g_frame ? (FrameCtx*)GetPropW(g_frame, FRAME_PROP) : nullptr;
    if (!fc || !fc->strip) return;
    StripCtx* c = Strip_Get(fc->strip);
    if (!c || c->count >= MAX_TABS) return;
    TabInfo& t = c->tabs[c->count];
    lstrcpynW(t.path, path, 260);
    const wchar_t* name = PathFindFileNameW(path);
    lstrcpynW(t.title, (name && *name) ? name : path, 64);
    c->count++;
    c->active = c->count - 1;
    EnsureVisible(fc->strip, c);
    MarkNavSkip(fc->frame);
    NavigateTab(fc, t.path);
    InvalidateRect(fc->strip, nullptr, TRUE);
}

// ---------- context-menu handler (right-click folder -> new tab) ----------
class QTTabMenu : public IShellExtInit, public IContextMenu {
public:
    QTTabMenu() { InterlockedIncrement(&g_lockCount); }
    ~QTTabMenu() { InterlockedDecrement(&g_lockCount); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IShellExtInit)
            *ppv = static_cast<IShellExtInit*>(this);
        else if (riid == IID_IContextMenu)
            *ppv = static_cast<IContextMenu*>(this);
        if (*ppv) { AddRef(); return S_OK; }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&m_ref); }
    STDMETHODIMP_(ULONG) Release() {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) { delete this; return 0; }
        return r;
    }

    // IShellExtInit: capture the clicked folder path.
    STDMETHODIMP Initialize(LPCITEMIDLIST pidlFolder, IDataObject* pdtobj,
                            HKEY hkeyProgID) {
        m_path[0] = 0;
        if (pidlFolder) {
            WCHAR buf[260] = {0};
            if (SHGetPathFromIDListW(pidlFolder, buf)) lstrcpynW(m_path, buf, 260);
        }
        if ((!m_path[0]) && pdtobj) {
            FORMATETC fe = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM st = {0};
            if (SUCCEEDED(pdtobj->GetData(&fe, &st)) && st.hGlobal) {
                HDROP h = (HDROP)st.hGlobal;
                UINT n = DragQueryFileW(h, 0, m_path, 260);
                if (n == 0 && DragQueryFileW(h, 0, nullptr, 0) == 0) {
                    // background drop: no file; leave empty
                }
                ReleaseStgMedium(&st);
            }
        }
        return S_OK;
    }

    STDMETHODIMP QueryContextMenu(HMENU hmenu, UINT index, UINT idCmd,
                                  UINT, UINT flags) {
        if (flags & CMF_DEFAULTONLY) return E_FAIL;
        const wchar_t* label = L"Open in new tab";
        InsertMenuW(hmenu, index, MF_STRING | MF_BYPOSITION, idCmd, label);
        m_idCmd = idCmd;
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 1);
    }

    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO ici) {
        if (!ici || ici->cbSize == 0) return E_INVALIDARG;
        if (HIWORD(ici->lpVerb) != 0) return E_INVALIDARG; // only our verb 0
        if (m_path[0]) OpenInNewTab(m_path);
        return S_OK;
    }

    STDMETHODIMP GetCommandString(UINT_PTR, UINT uFlags, UINT*, LPSTR, UINT) {
        if (uFlags == GCS_HELPTEXT) return E_NOTIMPL;
        return E_NOTIMPL;
    }

private:
    LONG m_ref = 1;
    UINT m_idCmd = 0;
    wchar_t m_path[260] = {0};
};

// ---------- context-menu factory ----------
class QTTabMenuFactory : public IClassFactory {
public:
    QTTabMenuFactory() { InterlockedIncrement(&g_lockCount); }
    ~QTTabMenuFactory() { InterlockedDecrement(&g_lockCount); }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IClassFactory)
            *ppv = static_cast<IClassFactory*>(this);
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) {
        if (outer) return CLASS_E_NOAGGREGATION;
        QTTabMenu* obj = new QTTabMenu();
        HRESULT hr = obj->QueryInterface(riid, ppv);
        obj->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL) { return S_OK; }
};

// ---------- exports ----------
STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    IClassFactory* f = nullptr;
    if (rclsid == CLSID_QTTabBarLite) f = new QTTabBarFactory();
    else if (rclsid == CLSID_QTTabMenu) f = new QTTabMenuFactory();
    else return CLASS_E_CLASSNOTAVAILABLE;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow() {
    return g_lockCount == 0 ? S_OK : S_FALSE;
}

static void SetReg(HKEY root, const wchar_t* path, const wchar_t* name, const wchar_t* val) {
    HKEY k;
    if (RegCreateKeyExW(root, path, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        if (val)
            RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)val,
                           (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
        RegCloseKey(k);
    }
}

STDAPI DllRegisterServer() {
    wchar_t mod[MAX_PATH]; GetModuleFileNameW(g_hInst, mod, MAX_PATH);
    wchar_t clsid[64]; StringFromGUID2(CLSID_QTTabBarLite, clsid, 64);
    wchar_t p[256];

    StringCchPrintfW(p, 256, L"CLSID\\%s", clsid);
    SetReg(HKEY_CLASSES_ROOT, p, nullptr, L"QTTabBarLite Shell Extension");

    StringCchPrintfW(p, 256, L"CLSID\\%s\\InprocServer32", clsid);
    SetReg(HKEY_CLASSES_ROOT, p, nullptr, mod);
    SetReg(HKEY_CLASSES_ROOT, p, L"ThreadingModel", L"Apartment");

    StringCchPrintfW(p, 256, L"CLSID\\%s\\AppID", clsid);
    SetReg(HKEY_CLASSES_ROOT, p, nullptr, clsid);

    StringCchPrintfW(p, 256, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved\\%s", clsid);
    SetReg(HKEY_LOCAL_MACHINE, p, nullptr, L"QTTabBarLite");

    StringCchPrintfW(p, 256, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellServiceObjects\\%s", clsid);
    SetReg(HKEY_LOCAL_MACHINE, p, nullptr, clsid);

    // Context-menu handler: register CLSID + hook onto folders.
    wchar_t mclsid[64]; StringFromGUID2(CLSID_QTTabMenu, mclsid, 64);
    StringCchPrintfW(p, 256, L"CLSID\\%s", mclsid);
    SetReg(HKEY_CLASSES_ROOT, p, nullptr, L"QTTabBarLite New Tab");
    StringCchPrintfW(p, 256, L"CLSID\\%s\\InprocServer32", mclsid);
    SetReg(HKEY_CLASSES_ROOT, p, nullptr, mod);
    SetReg(HKEY_CLASSES_ROOT, p, L"ThreadingModel", L"Apartment");
    // HKCU per-user context-menu registration (no admin).
    StringCchPrintfW(p, 256, L"Software\\Classes\\CLSID\\%s\\InprocServer32", mclsid);
    SetReg(HKEY_CURRENT_USER, p, nullptr, mod);
    SetReg(HKEY_CURRENT_USER, p, L"ThreadingModel", L"Apartment");
    StringCchPrintfW(p, 256, L"Software\\Classes\\Directory\\shellex\\ContextMenuHandlers\\QTTabBarLite");
    SetReg(HKEY_CURRENT_USER, p, nullptr, mclsid);
    StringCchPrintfW(p, 256, L"Software\\Classes\\Folder\\shellex\\ContextMenuHandlers\\QTTabBarLite");
    SetReg(HKEY_CURRENT_USER, p, nullptr, mclsid);
    StringCchPrintfW(p, 256, L"Software\\Classes\\Directory\\Background\\shellex\\ContextMenuHandlers\\QTTabBarLite");
    SetReg(HKEY_CURRENT_USER, p, nullptr, mclsid);
    return S_OK;
}

STDAPI DllUnregisterServer() {
    wchar_t clsid[64]; StringFromGUID2(CLSID_QTTabBarLite, clsid, 64);
    wchar_t mclsid[64]; StringFromGUID2(CLSID_QTTabMenu, mclsid, 64);
    wchar_t p[256];
    StringCchPrintfW(p, 256, L"CLSID\\%s", clsid);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, p);
    StringCchPrintfW(p, 256, L"CLSID\\%s", mclsid);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, p);
    StringCchPrintfW(p, 256, L"Software\\Classes\\CLSID\\%s", mclsid);
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"Software\\Classes\\Directory\\shellex\\ContextMenuHandlers\\QTTabBarLite");
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"Software\\Classes\\Folder\\shellex\\ContextMenuHandlers\\QTTabBarLite");
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"Software\\Classes\\Directory\\Background\\shellex\\ContextMenuHandlers\\QTTabBarLite");
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved\\%s", clsid);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, p);
    StringCchPrintfW(p, 256, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellServiceObjects\\%s", clsid);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, p);

    // Per-user (no-admin) registration locations.
    StringCchPrintfW(p, 256, L"Software\\Classes\\CLSID\\%s", clsid);
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Browser Helper Objects\\%s", clsid);
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved\\%s", clsid);
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    StringCchPrintfW(p, 256, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellServiceObjects\\%s", clsid);
    RegDeleteTreeW(HKEY_CURRENT_USER, p);
    return S_OK;
}

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = h;
        DisableThreadLibraryCalls(h);
    }
    return TRUE;
}
