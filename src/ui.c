// DiskLens — ui.c (see ui.h)
#include "ui.h"

static HFONT MakeFont(int size, int weight) {
    return CreateFontW(size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

void UiFontsInit(UiFonts* f) {
    f->title = MakeFont(22, FW_SEMIBOLD);
    f->subtitle = MakeFont(13, FW_NORMAL);
    f->body = MakeFont(14, FW_NORMAL);
    f->bodyBold = MakeFont(14, FW_BOLD);
    f->small = MakeFont(12, FW_NORMAL);
    f->tiny = MakeFont(11, FW_NORMAL);
    f->bigNum = MakeFont(28, FW_BOLD);
}

void UiFontsFree(UiFonts* f) {
    HFONT* arr[] = { &f->title, &f->subtitle, &f->body, &f->bodyBold, &f->small, &f->tiny, &f->bigNum };
    for (int i = 0; i < 7; i++) { if (*arr[i]) DeleteObject(*arr[i]); *arr[i] = NULL; }
}

void FillRound(HDC hdc, RECT rc, int radius, COLORREF col) {
    HBRUSH br = CreateSolidBrush(col);
    HRGN rgn = CreateRoundRectRgn(rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    FillRgn(hdc, rgn, br);
    DeleteObject(rgn);
    DeleteObject(br);
}

void StrokeRound(HDC hdc, RECT rc, int radius, COLORREF col, int width) {
    HPEN pen = CreatePen(PS_SOLID, width, col);
    HPEN old = (HPEN)SelectObject(hdc, pen);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

void DrawTextC(HDC hdc, HFONT font, COLORREF col, RECT rc, const wchar_t* txt, UINT fmt) {
    HFONT old = (HFONT)SelectObject(hdc, font);
    SetTextColor(hdc, col);
    SetBkMode(hdc, TRANSPARENT);
    DrawTextW(hdc, txt, -1, &rc, fmt);
    SelectObject(hdc, old);
}

int TextW(HDC hdc, HFONT font, const wchar_t* txt) {
    HFONT old = (HFONT)SelectObject(hdc, font);
    SIZE sz; GetTextExtentPoint32W(hdc, txt, (int)wcslen(txt), &sz);
    SelectObject(hdc, old);
    return sz.cx;
}

// ---- nav icons (simple vector glyphs, 20x20 box) ----
void DrawNavIcon(HDC hdc, int iconId, RECT rc, COLORREF col) {
    int cx = (rc.left + rc.right) / 2, cy = (rc.top + rc.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HBRUSH br = CreateSolidBrush(col);
    HBRUSH nullBr = (HBRUSH)GetStockObject(NULL_BRUSH);
    HPEN oldPen = (HPEN)SelectObject(hdc, pen);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, nullBr);
    switch (iconId) {
    case NAV_OVERVIEW: // four squares
        SelectObject(hdc, br);
        Rectangle(hdc, cx - 8, cy - 8, cx - 1, cy - 1);
        Rectangle(hdc, cx + 1, cy - 8, cx + 8, cy - 1);
        Rectangle(hdc, cx - 8, cy + 1, cx - 1, cy + 8);
        Rectangle(hdc, cx + 1, cy + 1, cx + 8, cy + 8);
        break;
    case NAV_SCAN: { // magnifier
        Ellipse(hdc, cx - 7, cy - 8, cx + 5, cy + 4);
        HPEN thick = CreatePen(PS_SOLID, 3, col);
        SelectObject(hdc, thick);
        MoveToEx(hdc, cx + 3, cy + 2, NULL);
        LineTo(hdc, cx + 8, cy + 8);
        DeleteObject(thick);
        break;
    }
    case NAV_CLEANUP: // trash can
        MoveToEx(hdc, cx - 7, cy - 6, NULL); LineTo(hdc, cx + 7, cy - 6);
        MoveToEx(hdc, cx - 5, cy - 6, NULL); LineTo(hdc, cx - 4, cy + 8);
        LineTo(hdc, cx + 4, cy + 8); LineTo(hdc, cx + 5, cy - 6);
        MoveToEx(hdc, cx - 3, cy - 9, NULL); LineTo(hdc, cx + 3, cy - 9);
        break;
    case NAV_DUPES: // two overlapping squares
        Rectangle(hdc, cx - 8, cy - 4, cx + 2, cy + 8);
        Rectangle(hdc, cx - 2, cy - 8, cx + 8, cy + 4);
        break;
    case NAV_LARGEST: // ascending bars
        SelectObject(hdc, br);
        Rectangle(hdc, cx - 8, cy + 2, cx - 4, cy + 8);
        Rectangle(hdc, cx - 2, cy - 2, cx + 2, cy + 8);
        Rectangle(hdc, cx + 4, cy - 7, cx + 8, cy + 8);
        break;
    case NAV_MONITOR: { // pulse line
        HPEN thick = CreatePen(PS_SOLID, 2, col);
        SelectObject(hdc, thick);
        MoveToEx(hdc, cx - 9, cy, NULL);
        LineTo(hdc, cx - 4, cy);
        LineTo(hdc, cx - 1, cy - 7);
        LineTo(hdc, cx + 2, cy + 6);
        LineTo(hdc, cx + 5, cy);
        LineTo(hdc, cx + 9, cy);
        DeleteObject(thick);
        break;
    }
    case NAV_LOCK: // padlock
        SelectObject(hdc, br);
        RoundRect(hdc, cx - 7, cy - 1, cx + 7, cy + 8, 3, 3);
        SelectObject(hdc, nullBr);
        Arc(hdc, cx - 5, cy - 8, cx + 5, cy + 2, cx - 5, cy - 2, cx + 5, cy - 2);
        break;
    case NAV_SETTINGS: { // gear: circle + spokes
        Ellipse(hdc, cx - 5, cy - 5, cx + 5, cy + 5);
        for (int i = 0; i < 8; i++) {
            double a = i * 3.14159265 / 4.0;
            int x1 = cx + (int)(6 * cos(a)), y1 = cy + (int)(6 * sin(a));
            int x2 = cx + (int)(9 * cos(a)), y2 = cy + (int)(9 * sin(a));
            MoveToEx(hdc, x1, y1, NULL);
            LineTo(hdc, x2, y2);
        }
        break;
    }
    case NAV_HELP: { // question mark
        HFONT f = MakeFont(16, FW_BOLD);
        HFONT old = (HFONT)SelectObject(hdc, f);
        SetTextColor(hdc, col);
        SetBkMode(hdc, TRANSPARENT);
        RECT r = { cx - 8, cy - 10, cx + 8, cy + 10 };
        DrawTextW(hdc, L"?", 1, &r, DT_CENTER | DT_SINGLELINE);
        SelectObject(hdc, old);
        DeleteObject(f);
        break;
    }
    }
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
    DeleteObject(br);
}

void DrawStatCard(HDC hdc, UiFonts* f, RECT rc, const wchar_t* label,
                  const wchar_t* value, const wchar_t* sub) {
    FillRound(hdc, rc, 12, COL_CARD);
    RECT rl = { rc.left + 16, rc.top + 12, rc.right - 16, rc.top + 30 };
    DrawTextC(hdc, f->small, COL_MUTED, rl, label, DT_LEFT | DT_TOP | DT_SINGLELINE);
    RECT rv = { rc.left + 16, rc.top + 32, rc.right - 16, rc.top + 66 };
    DrawTextC(hdc, f->bigNum, COL_TEXT, rv, value, DT_LEFT | DT_TOP | DT_SINGLELINE);
    if (sub && sub[0]) {
        RECT rs = { rc.left + 16, rc.top + 68, rc.right - 16, rc.top + 88 };
        DrawTextC(hdc, f->small, COL_MUTED, rs, sub, DT_LEFT | DT_TOP | DT_SINGLELINE);
    }
}

void DrawUsageBar(HDC hdc, RECT rc, ULONGLONG used, ULONGLONG total) {
    FillRound(hdc, rc, 6, COL_TRACK);
    if (total > 0 && used > 0) {
        int w = (int)((double)used / (double)total * (rc.right - rc.left));
        if (w > 6) {
            RECT fl = { rc.left, rc.top, rc.left + w, rc.bottom };
            COLORREF c = (used * 100 / total) > 90 ? COL_RED_TX : COL_PURPLE;
            FillRound(hdc, fl, 6, c);
        }
    }
}

void DrawProgress(HDC hdc, RECT rc, float frac) {
    if (frac < 0) frac = 0; if (frac > 1) frac = 1;
    FillRound(hdc, rc, 6, COL_TRACK);
    int w = (int)(frac * (rc.right - rc.left));
    if (w > 6) {
        RECT fl = { rc.left, rc.top, rc.left + w, rc.bottom };
        FillRound(hdc, fl, 6, COL_PURPLE);
    }
}

// ---- owner-draw buttons ----
typedef struct { HWND h; Anim hover; } BtnHoverEntry;
static BtnHoverEntry g_btnHover[32];
static int g_btnHoverCount = 0;

float UiBtnHover(HWND hBtn, BOOL hovering, float dt) {
    BtnHoverEntry* e = NULL;
    for (int i = 0; i < g_btnHoverCount; i++)
        if (g_btnHover[i].h == hBtn) { e = &g_btnHover[i]; break; }
    if (!e) {
        if (g_btnHoverCount >= 32) return hovering ? 1.0f : 0.0f;
        e = &g_btnHover[g_btnHoverCount++];
        e->h = hBtn;
        AnimInit(&e->hover, 0, 12);
    }
    AnimSet(&e->hover, hovering ? 1.0f : 0.0f);
    AnimStep(&e->hover, dt);
    if (e->hover.cur != e->hover.target) UiAnimKick(); // keep the timer alive until the fade settles
    return e->hover.cur;
}

void UiBtnTickAll(float dt) {
    for (int i = 0; i < g_btnHoverCount; i++) {
        BtnHoverEntry* e = &g_btnHover[i];
        if (e->hover.cur != e->hover.target) {
            if (AnimStep(&e->hover, dt))
                InvalidateRect(e->h, NULL, FALSE);
            else
                InvalidateRect(e->h, NULL, FALSE);
        }
    }
}

BOOL UiBtnAnyActive(void) {
    for (int i = 0; i < g_btnHoverCount; i++)
        if (g_btnHover[i].hover.cur != g_btnHover[i].hover.target) return TRUE;
    return FALSE;
}

static COLORREF Blend(COLORREF a, COLORREF b, float t) {
    int r = (int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t);
    int g = (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t);
    int bl = (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t);
    return RGB(r, g, bl);
}

void UiBtnPaint(HDC hdc, const DRAWITEMSTRUCT* di, const wchar_t* text, BOOL primary) {
    BOOL pressed = (di->itemState & ODS_SELECTED) != 0;
    BOOL disabled = (di->itemState & ODS_DISABLED) != 0;
    BOOL focused = (di->itemState & ODS_FOCUS) != 0;
    BOOL hot = (di->itemState & ODS_HOTLIGHT) != 0;
    float hov = UiBtnHover(di->hwndItem, hot && !disabled, 0.016f);
    COLORREF fill;
    if (disabled) fill = COL_CARD2;
    else if (primary) fill = pressed ? COL_PURPLE_D : Blend(COL_PURPLE, COL_PURPLE_H, hov);
    else fill = pressed ? COL_CARD3 : Blend(COL_CARD, COL_CARD2, hov);
    RECT rc = di->rcItem;
    FillRound(hdc, rc, 10, fill);
    if (!primary) StrokeRound(hdc, rc, 10, COL_LINE, 1);
    if (focused) StrokeRound(hdc, rc, 10, COL_LILAC, 1);
    HFONT f = MakeFont(14, FW_SEMIBOLD);
    DrawTextC(hdc, f, disabled ? COL_FAINT : COL_TEXT, rc, text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(f);
}

HWND UiCreateButton(HWND parent, int id, int x, int y, int w, int h,
                    const wchar_t* text, BOOL primary) {
    HWND b = CreateWindowExW(0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_NOTIFY,
        x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SetWindowLongPtrW(b, GWLP_USERDATA, primary ? 1 : 0);
    return b;
}

// ---- animated slider ----
typedef struct {
    int minV, maxV, value;
    float thumbPos; // eased pixel position of the thumb
    BOOL dragging;
    BOOL timerOn;   // its 16ms timer runs only while the thumb is easing
} SliderData;

static void SliderEnsureTimer(HWND hwnd, SliderData* d) {
    if (!d->timerOn) { SetTimer(hwnd, 1, 16, NULL); d->timerOn = TRUE; }
}

static LRESULT CALLBACK SliderWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SliderData* d = (SliderData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        d = (SliderData*)calloc(1, sizeof(SliderData));
        // Range/value are set by UiSliderCreate right after creation.
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        free(d);
        return 0;
    case WM_TIMER: {
        RECT rc; GetClientRect(hwnd, &rc);
        float target = (float)(rc.right - 28) * (d->value - d->minV) / (float)(d->maxV - d->minV > 0 ? d->maxV - d->minV : 1);
        float diff = target - d->thumbPos;
        if (diff > -0.5f && diff < 0.5f) {
            d->thumbPos = target;
            KillTimer(hwnd, 1); d->timerOn = FALSE; // settled: stop ticking
        }
        else { d->thumbPos += diff * 0.35f; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
        HBRUSH bg = CreateSolidBrush(COL_BG);
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
        int cy = (rc.top + rc.bottom) / 2;
        RECT tr = { 14, cy - 3, rc.right - 14, cy + 3 };
        FillRound(mem, tr, 3, COL_TRACK);
        int tx = 14 + (int)(d->thumbPos + 0.5f);
        if (tx > 14) {
            RECT fl = { 14, cy - 3, tx, cy + 3 };
            FillRound(mem, fl, 3, COL_PURPLE);
        }
        BOOL focused = GetFocus() == hwnd;
        HBRUSH white = CreateSolidBrush(RGB(0xFF, 0xFF, 0xFF));
        HPEN ring = CreatePen(PS_SOLID, focused ? 4 : 3, focused ? COL_LILAC : COL_PURPLE);
        HPEN oldP = (HPEN)SelectObject(mem, ring);
        HBRUSH oldB = (HBRUSH)SelectObject(mem, white);
        Ellipse(mem, tx - 11, cy - 11, tx + 11, cy + 11);
        SelectObject(mem, oldB);
        SelectObject(mem, oldP);
        DeleteObject(white);
        DeleteObject(ring);
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN: {
        int v = d->value;
        if (wp == VK_LEFT || wp == VK_DOWN) v--;
        else if (wp == VK_RIGHT || wp == VK_UP) v++;
        else if (wp == VK_HOME) v = d->minV;
        else if (wp == VK_END) v = d->maxV;
        else if (wp == VK_PRIOR) v += 10;
        else if (wp == VK_NEXT) v -= 10;
        if (v < d->minV) v = d->minV;
        if (v > d->maxV) v = d->maxV;
        if (v != d->value) {
            d->value = v;
            SliderEnsureTimer(hwnd, d);
            SendMessageW(GetParent(hwnd), WM_COMMAND,
                MAKEWPARAM(GetDlgCtrlID(hwnd), 1), (LPARAM)hwnd);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        SetFocus(hwnd);
        SetCapture(hwnd);
        d->dragging = TRUE;
        SliderEnsureTimer(hwnd, d);
        // fall through to position update
    }
    case WM_MOUSEMOVE: {
        if (!d->dragging) return 0;
        RECT rc; GetClientRect(hwnd, &rc);
        int x = LOWORD(lp) - 14;
        int w = rc.right - 28;
        if (w <= 0) return 0;
        double f = (double)x / (double)w;
        if (f < 0) f = 0; if (f > 1) f = 1;
        int v = d->minV + (int)(f * (d->maxV - d->minV) + 0.5);
        if (v != d->value) {
            d->value = v;
            SliderEnsureTimer(hwnd, d);
            SendMessageW(GetParent(hwnd), WM_COMMAND,
                MAKEWPARAM(GetDlgCtrlID(hwnd), 1), (LPARAM)hwnd);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:
        if (d->dragging) { d->dragging = FALSE; ReleaseCapture(); }
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void UiSliderRegister(HINSTANCE hInst) {
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = SliderWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"DiskLensSlider";
    wc.hCursor = LoadCursorW(NULL, IDC_HAND);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
}

HWND UiSliderCreate(HWND parent, int id, int x, int y, int w, int h,
                    int minV, int maxV, int value) {
    HWND s = CreateWindowExW(0, L"DiskLensSlider", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        x, y, w, h, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SliderData* d = (SliderData*)GetWindowLongPtrW(s, GWLP_USERDATA);
    if (d) {
        d->minV = minV; d->maxV = maxV; d->value = value;
        d->thumbPos = (float)(w - 28) * (value - minV) / (float)(maxV - minV > 0 ? maxV - minV : 1);
    }
    return s;
}

int UiSliderGetValue(HWND hSlider) {
    SliderData* d = (SliderData*)GetWindowLongPtrW(hSlider, GWLP_USERDATA);
    return d ? d->value : 0;
}

void UiSliderSetRange(HWND hSlider, int minV, int maxV, int value) {
    SliderData* d = (SliderData*)GetWindowLongPtrW(hSlider, GWLP_USERDATA);
    if (!d) return;
    d->minV = minV; d->maxV = maxV;
    if (value < minV) value = minV;
    if (value > maxV) value = maxV;
    d->value = value;
    SliderEnsureTimer(hSlider, d);
    InvalidateRect(hSlider, NULL, FALSE);
}

void UiSliderSetValue(HWND hSlider, int value) {
    SliderData* d = (SliderData*)GetWindowLongPtrW(hSlider, GWLP_USERDATA);
    if (!d) return;
    if (value < d->minV) value = d->minV;
    if (value > d->maxV) value = d->maxV;
    d->value = value;
    SliderEnsureTimer(hSlider, d);
    InvalidateRect(hSlider, NULL, FALSE);
}

// ---- animated toggle ----
typedef struct {
    BOOL checked;
    Anim knob; // 0 = off, 1 = on
    BOOL timerOn; // its 16ms timer runs only while the knob is moving
} ToggleData;

static void ToggleEnsureTimer(HWND hwnd, ToggleData* d) {
    if (!d->timerOn) { SetTimer(hwnd, 1, 16, NULL); d->timerOn = TRUE; }
}

static LRESULT CALLBACK ToggleWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ToggleData* d = (ToggleData*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
    case WM_CREATE: {
        d = (ToggleData*)calloc(1, sizeof(ToggleData));
        AnimInit(&d->knob, 0, 14);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        free(d);
        return 0;
    case WM_TIMER: {
        if (!AnimStep(&d->knob, 0.016f)) { KillTimer(hwnd, 1); d->timerOn = FALSE; } // settled: stop ticking
        else InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);
        HBRUSH bg = CreateSolidBrush(COL_BG);
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
        BOOL focused = GetFocus() == hwnd;
        BOOL enabled = IsWindowEnabled(hwnd);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        int trackH = 24, trackW = 48;
        int tx = (w - trackW) / 2, ty = (h - trackH) / 2;
        RECT tr = { tx, ty, tx + trackW, ty + trackH };
        COLORREF track = !enabled ? COL_TRACK :
            (d->checked ? COL_PURPLE : COL_TRACK);
        FillRound(mem, tr, 12, track);
        if (focused) StrokeRound(mem, tr, 12, COL_LILAC, 2);
        float k = d->knob.cur;
        int kx = tx + 4 + (int)(k * (trackW - 28) + 0.5f);
        HBRUSH white = CreateSolidBrush(enabled ? RGB(0xFF,0xFF,0xFF) : COL_MUTED);
        HBRUSH oldB = (HBRUSH)SelectObject(mem, white);
        HPEN nullPen = (HPEN)GetStockObject(NULL_PEN);
        HPEN oldP = (HPEN)SelectObject(mem, nullPen);
        Ellipse(mem, kx, ty + 2, kx + 20, ty + 22);
        SelectObject(mem, oldB);
        SelectObject(mem, oldP);
        DeleteObject(white);
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SETFOCUS: case WM_KILLFOCUS:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        // fall through
    case WM_KEYDOWN: {
        if (msg == WM_KEYDOWN && wp != VK_SPACE && wp != VK_RETURN) break;
        if (!IsWindowEnabled(hwnd)) return 0;
        d->checked = !d->checked;
        AnimSet(&d->knob, d->checked ? 1.0f : 0.0f);
        ToggleEnsureTimer(hwnd, d);
        SendMessageW(GetParent(hwnd), WM_COMMAND,
            MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTCHARS;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void UiToggleRegister(HINSTANCE hInst) {
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = ToggleWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"DiskLensToggle";
    wc.hCursor = LoadCursorW(NULL, IDC_HAND);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
}

HWND UiToggleCreate(HWND parent, int id, int x, int y, BOOL checked) {
    HWND t = CreateWindowExW(0, L"DiskLensToggle", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        x, y, 56, 28, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    UiToggleSetChecked(t, checked);
    return t;
}

BOOL UiToggleGetChecked(HWND hToggle) {
    ToggleData* d = (ToggleData*)GetWindowLongPtrW(hToggle, GWLP_USERDATA);
    return d ? d->checked : FALSE;
}

void UiToggleSetChecked(HWND hToggle, BOOL checked) {
    ToggleData* d = (ToggleData*)GetWindowLongPtrW(hToggle, GWLP_USERDATA);
    if (!d) return;
    d->checked = checked;
    AnimSet(&d->knob, checked ? 1.0f : 0.0f);
    d->knob.cur = checked ? 1.0f : 0.0f;
    InvalidateRect(hToggle, NULL, FALSE);
}
