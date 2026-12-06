// DiskLens — ui.h
// UI toolkit: Segoe UI fonts, dark-purple drawing primitives, the
// animated slider + toggle controls (real child windows, so Tab and
// arrow keys work), nav icons and stat cards. All pages share these,
// so the look stays consistent (Shneiderman) and new pages plug in.
#ifndef DISKLENS_UI_H
#define DISKLENS_UI_H
#include "common.h"
#include "anim.h"

// ---- nav icons (drawn with GDI, no icon font dependency) ----
#define NAV_OVERVIEW 0
#define NAV_SCAN     1
#define NAV_CLEANUP  2
#define NAV_DUPES    3
#define NAV_LARGEST  4
#define NAV_MONITOR  5
#define NAV_LOCK     6
#define NAV_SETTINGS 7
#define NAV_HELP     8

typedef struct {
    HFONT title;    // 22 semibold
    HFONT subtitle; // 13
    HFONT body;     // 14
    HFONT bodyBold; // 14 bold
    HFONT small;    // 12
    HFONT tiny;     // 11
    HFONT bigNum;   // 28 bold
} UiFonts;

void UiFontsInit(UiFonts* f);
void UiFontsFree(UiFonts* f);

// Drawing primitives (double-buffered paint target).
void FillRound(HDC hdc, RECT rc, int radius, COLORREF col);
void StrokeRound(HDC hdc, RECT rc, int radius, COLORREF col, int width);
void DrawTextC(HDC hdc, HFONT font, COLORREF col, RECT rc, const wchar_t* txt, UINT fmt);
int  TextW(HDC hdc, HFONT font, const wchar_t* txt);
void DrawNavIcon(HDC hdc, int iconId, RECT rc, COLORREF col);
void DrawStatCard(HDC hdc, UiFonts* f, RECT rc, const wchar_t* label,
                  const wchar_t* value, const wchar_t* sub);
void DrawUsageBar(HDC hdc, RECT rc, ULONGLONG used, ULONGLONG total);
void DrawProgress(HDC hdc, RECT rc, float frac); // 0..1, animated by caller

// Owner-draw button painting. Hover brightness eases (call UiBtnTickAll
// from the UI timer while any button is hovered).
void UiBtnPaint(HDC hdc, const DRAWITEMSTRUCT* di, const wchar_t* text, BOOL primary);
float UiBtnHover(HWND hBtn, BOOL hovering, float dt); // per-button eased 0..1
void UiBtnTickAll(float dt); // step all hover anims; invalidates moving buttons
BOOL UiBtnAnyActive(void);   // TRUE while any hover fade is still moving
// Implemented by the app (main.c): (re)start the on-demand animation timer.
void UiAnimKick(void);
HWND UiCreateButton(HWND parent, int id, int x, int y, int w, int h,
                    const wchar_t* text, BOOL primary);

// ---- animated slider (custom child window class "DiskLensSlider") ----
void UiSliderRegister(HINSTANCE hInst);
HWND UiSliderCreate(HWND parent, int id, int x, int y, int w, int h,
                    int minV, int maxV, int value);
int  UiSliderGetValue(HWND hSlider);
void UiSliderSetRange(HWND hSlider, int minV, int maxV, int value);
void UiSliderSetValue(HWND hSlider, int value);
// Notification: WM_COMMAND, id = control id, code = 1, value changed.

// ---- animated toggle switch (custom child window class "DiskLensToggle") ----
void UiToggleRegister(HINSTANCE hInst);
HWND UiToggleCreate(HWND parent, int id, int x, int y, BOOL checked);
BOOL UiToggleGetChecked(HWND hToggle);
void UiToggleSetChecked(HWND hToggle, BOOL checked);
// Notification: WM_COMMAND, id = control id, code = BN_CLICKED.

#endif
