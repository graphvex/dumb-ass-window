#include "vex.h"
#include "win32_internal.h"
#include "graphvex/window/nio/dumb_window_memory.h"

#include <math.h>
#include <string.h>

#if defined(VEX_PLATFORM_WINDOWS)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#endif

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: Win32Window (graphvex/window/win32/win32_window.c)
 * ============================================================================
 * Private Windows Win32/DWM window controller over lifetime's bare Window
 * handle (HWND). Owns Win32-specific chrome (DWM Mica/Acrylic/Tabbed backdrop,
 * immersive dark titlebar, Win11 corner preference, Win32 caption box flags),
 * standard window geometry/state, and Thread-0 message pump hooks.
 *
 * Follows the Public vs Private Visibility Law: all functions use the private
 * `win32Window_*` prefix for consumption by darling's Frame behind
 * `#if defined(VEX_PLATFORM_WINDOWS)`.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: Win32Window (win32/win32_window.c)
 * ============================================================================
 * Win32/DWM platform window backend allocated from DumbWindow_arena().
 *
 * --CONSTANTS----------------------------
 * private  const i32 DEFAULT_WIDTH_PX     default initial width (800)
 * private  const i32 DEFAULT_HEIGHT_PX    default initial height (600)
 *
 * --FIELDS-------------------------------
 * private  Window *window                 owns or borrows lifetime Window, 1:1
 * private  Win32BackdropMode backdrop     DWM system backdrop mode
 * private  bool darkTitleBar              DWM immersive dark mode
 * private  Win32CornerPreference cornerPref Win11 corner radius preference
 * private  _Atomic u32 handoffDepth       balanced resize handoff counter
 *
 * --CONSTRUCTORS-------------------------
 * private  win32Window_0()                default 800x600 owned Window
 * private  win32Window_1(Window*)         borrowed Window (or nullptr)
 * private  win32Window_3(title, w, h)     owned Window with title and pixel size
 *
 * --FUNCTIONS----------------------------
 * private  win32Window_destroy(...)       destroys owned Window and frees state
 * private  win32Window_pump(...)          single-pass Win32 message pump
 * private  win32Window_pumpStep()         non-blocking Win32 message drain
 * private  win32Window_wake()             thread-safe pump wakeup
 *
 * --GETTERS------------------------------
 * private  win32Window_window(...)
 * private  win32Window_backdrop(...)
 * private  win32Window_isDarkTitleBar(...)
 * private  win32Window_cornerPreference(...)
 *
 * --SETTERS------------------------------
 * private  win32Window_setTitle(...)
 * private  win32Window_setBackdrop(...)
 * private  win32Window_setDarkTitleBar(...)
 * private  win32Window_setCornerPreference(...)
 * private  win32Window_setCaptionButtons(...)
 * ============================================================================
 */

static const i32 DEFAULT_WIDTH_PX = 800;
static const i32 DEFAULT_HEIGHT_PX = 600;
static const bytes TITLE_CAP = 256;

;;GETTER
static utf8 *win32Window_titleBuf(Win32Window *win)
{
    if(!win)
        return nullptr;

    return (*win).title;
}

;;GETTER
static any win32Window_shouldCloseAtom(Win32Window *win)
{
    if(!win)
        return nullptr;

    return (any) &(*win).shouldClose;
}

;;GETTER
static any win32Window_handoffAtom(Win32Window *win)
{
    if(!win)
        return nullptr;

    return (any) &(*win).handoffDepth;
}

static fn win32Window_writeTitleBuf(Win32Window *win, string title)
{
    utf8 *buf = win32Window_titleBuf(win);
    if(!buf)
        return;

    string resolved = title;
    if(!resolved || resolved[0] == 0)
        resolved = "vex";

    bytes len = strlen(resolved);
    if(len >= TITLE_CAP)
        len = TITLE_CAP - 1;

    memcpy(buf, resolved, len);
    buf[len] = 0;
}

#if defined(VEX_PLATFORM_WINDOWS)
static fn win32ApplyDwm(Win32Window *win)
{
    any handle = win32Window_nativeHandle(win);
    if(!handle)
        return;

    HWND hwnd = (HWND) handle;
    BOOL dark = win32Window_isDarkTitleBar(win) ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));

    u32 corner = (u32) win32Window_cornerPreference(win);
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    u32 backdropVal = 1;
    Win32BackdropMode mode = win32Window_backdrop(win);
    if(mode == WIN32_BACKDROP_MICA)
    {
        backdropVal = 2;
    }
    else if(mode == WIN32_BACKDROP_ACRYLIC)
    {
        backdropVal = 3;
    }
    else if(mode == WIN32_BACKDROP_TABBED)
    {
        backdropVal = 4;
    }

    DwmSetWindowAttribute(hwnd, 38, &backdropVal, sizeof(backdropVal));
}
#endif

;;SETTER
static fn win32Window_initDefaults(Win32Window *win, Window *window, bool ownsWindow,
                                   string title, i32 widthPx, i32 heightPx)
{
    if(!win)
        return;

    memset(win, 0, sizeof(Win32Window));
    (*win).window = window;
    (*win).ownsWindow = ownsWindow;

    (*win).widthPx = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    (*win).heightPx = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;
    (*win).visible = false;
    (*win).decoration = WINDOW_DECORATION_STANDARD;
    (*win).resizable = true;
    (*win).opacity = 1.0f;
    (*win).alwaysOnTop = false;
    (*win).cursorType = WINDOW_CURSOR_DEFAULT;
    (*win).backdrop = WIN32_BACKDROP_NONE;
    (*win).darkTitleBar = false;
    (*win).cornerPref = WIN32_CORNER_DEFAULT;
    (*win).hasMinimizeBtn = true;
    (*win).hasMaximizeBtn = true;
    (*win).hasCloseBtn = true;
    (*win).displayScale = 1.0f;
    (*win).refreshHz = 60.0f;

    win32Window_writeTitleBuf(win, title);
    atomic_store((_Atomic bool*) win32Window_shouldCloseAtom(win), false);
    atomic_store((_Atomic u32*) win32Window_handoffAtom(win), 0);
}

;;CONSTRUCTOR
Win32Window *win32Window_0()
{
    return win32Window_3("vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);
}

;;CONSTRUCTOR
Win32Window *win32Window_1(Window *window)
{
    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
        return nullptr;

    Win32Window *win = (Win32Window*) MemoryArena_alloc(arena, 0, sizeof(Win32Window));
    if(!win)
        return nullptr;

    win32Window_initDefaults(win, window, false, "vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);

#if defined(VEX_PLATFORM_WINDOWS)
    if(window)
        win32ApplyDwm(win);
#endif

    return win;
}

;;CONSTRUCTOR
Win32Window *win32Window_3(string title, i32 widthPx, i32 heightPx)
{
    string resolved = title;
    if(!resolved || resolved[0] == 0)
        resolved = "vex";

    i32 w = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    i32 h = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;

    Window *raw = Window(resolved, w, h);
    if(!raw)
        return nullptr;

    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
    {
        Window_destroy(raw);
        return nullptr;
    }

    Win32Window *win = (Win32Window*) MemoryArena_alloc(arena, 0, sizeof(Win32Window));
    if(!win)
    {
        Window_destroy(raw);
        return nullptr;
    }

    win32Window_initDefaults(win, raw, true, resolved, w, h);

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif

    return win;
}

;;GETTER
static bool win32Window_ownsWindow(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).ownsWindow;
}

;;DECONSTRUCT
fn win32Window_destroy(Win32Window *win)
{
    if(!win)
        return;

    if(win32Window_ownsWindow(win))
    {
        Window *raw = win32Window_window(win);
        if(raw)
            Window_destroy(raw);
    }

    MemoryArena *arena = DumbWindow_arena();
    if(arena)
        MemoryArena_free(arena, win);
}

;;GETTER
Window *win32Window_window(const Win32Window *win)
{
    if(!win)
        return nullptr;

    return (*win).window;
}

any win32Window_nativeHandle(const Win32Window *win)
{
    Window *raw = win32Window_window(win);
    if(!raw)
        return nullptr;

    return Window_nativeHandle(raw);
}

fn win32Window_setTitle(Win32Window *win, string title)
{
    if(!win)
        return;

    win32Window_writeTitleBuf(win, title);

#if defined(VEX_PLATFORM_WINDOWS)
    any handle = win32Window_nativeHandle(win);
    if(handle)
        SetWindowTextA((HWND) handle, win32Window_title(win));
#endif
}

;;GETTER
string win32Window_title(const Win32Window *win)
{
    if(!win)
        return "";

    return (*win).title;
}

;;SETTER
fn win32Window_setSizePx(Win32Window *win, i32 widthPx, i32 heightPx)
{
    if(!win || widthPx <= 0 || heightPx <= 0)
        return;

    (*win).widthPx = widthPx;
    (*win).heightPx = heightPx;

#if defined(VEX_PLATFORM_WINDOWS)
    any handle = win32Window_nativeHandle(win);
    if(handle)
        SetWindowPos((HWND) handle, nullptr, 0, 0, widthPx, heightPx,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
}

;;GETTER
i32 win32Window_widthPx(const Win32Window *win)
{
    if(!win)
        return 0;

    return (*win).widthPx;
}

;;GETTER
i32 win32Window_heightPx(const Win32Window *win)
{
    if(!win)
        return 0;

    return (*win).heightPx;
}

;;SETTER
fn win32Window_setVisible(Win32Window *win, bool visible)
{
    if(!win)
        return;

    (*win).visible = visible;

#if defined(VEX_PLATFORM_WINDOWS)
    any handle = win32Window_nativeHandle(win);
    if(handle)
        ShowWindow((HWND) handle, visible ? SW_SHOW : SW_HIDE);
#endif
}

;;GETTER
bool win32Window_isVisible(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).visible;
}

;;SETTER
fn win32Window_setDecoration(Win32Window *win, WindowDecoration mode)
{
    if(!win)
        return;

    if(mode != WINDOW_DECORATION_STANDARD
        && mode != WINDOW_DECORATION_BORDERLESS
        && mode != WINDOW_DECORATION_NAKED)
        return;

    (*win).decoration = mode;
}

;;GETTER
WindowDecoration win32Window_decoration(const Win32Window *win)
{
    if(!win)
        return WINDOW_DECORATION_STANDARD;

    return (*win).decoration;
}

;;SETTER
fn win32Window_setResizable(Win32Window *win, bool resizable)
{
    if(!win)
        return;

    (*win).resizable = resizable;
}

;;GETTER
bool win32Window_isResizable(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).resizable;
}

;;SETTER
fn win32Window_setOpacity(Win32Window *win, f32 opacity)
{
    if(!win || isnan(opacity) || isinf(opacity))
        return;

    f32 clamped = opacity;
    if(clamped < 0.0f)
        clamped = 0.0f;

    if(clamped > 1.0f)
        clamped = 1.0f;

    (*win).opacity = clamped;
}

;;GETTER
f32 win32Window_opacity(const Win32Window *win)
{
    if(!win)
        return 1.0f;

    return (*win).opacity;
}

;;SETTER
fn win32Window_setAlwaysOnTop(Win32Window *win, bool onTop)
{
    if(!win)
        return;

    (*win).alwaysOnTop = onTop;
}

;;GETTER
bool win32Window_isAlwaysOnTop(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).alwaysOnTop;
}

;;SETTER
fn win32Window_setCursorType(Win32Window *win, WindowCursorType type)
{
    if(!win || (u32) type > (u32) WINDOW_CURSOR_HIDDEN)
        return;

    (*win).cursorType = type;
}

;;GETTER
WindowCursorType win32Window_cursorType(const Win32Window *win)
{
    if(!win)
        return WINDOW_CURSOR_DEFAULT;

    return (*win).cursorType;
}

;;SETTER
fn win32Window_setBackdrop(Win32Window *win, Win32BackdropMode mode)
{
    if(!win || (u32) mode > (u32) WIN32_BACKDROP_TABBED)
        return;

    (*win).backdrop = mode;

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif
}

;;GETTER
Win32BackdropMode win32Window_backdrop(const Win32Window *win)
{
    if(!win)
        return WIN32_BACKDROP_NONE;

    return (*win).backdrop;
}

;;SETTER
fn win32Window_setDarkTitleBar(Win32Window *win, bool dark)
{
    if(!win)
        return;

    (*win).darkTitleBar = dark;

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif
}

;;GETTER
bool win32Window_isDarkTitleBar(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).darkTitleBar;
}

;;SETTER
fn win32Window_setCornerPreference(Win32Window *win, Win32CornerPreference pref)
{
    if(!win || (u32) pref > (u32) WIN32_CORNER_ROUND_SMALL)
        return;

    (*win).cornerPref = pref;

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif
}

;;GETTER
Win32CornerPreference win32Window_cornerPreference(const Win32Window *win)
{
    if(!win)
        return WIN32_CORNER_DEFAULT;

    return (*win).cornerPref;
}

;;SETTER
fn win32Window_setCaptionButtons(Win32Window *win, bool minimize, bool maximize, bool closeBtn)
{
    if(!win)
        return;

    (*win).hasMinimizeBtn = minimize;
    (*win).hasMaximizeBtn = maximize;
    (*win).hasCloseBtn = closeBtn;
}

;;GETTER
bool win32Window_hasMinimizeButton(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).hasMinimizeBtn;
}

;;GETTER
bool win32Window_hasMaximizeButton(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).hasMaximizeBtn;
}

;;GETTER
bool win32Window_hasCloseButton(const Win32Window *win)
{
    if(!win)
        return false;

    return (*win).hasCloseBtn;
}

;;GETTER
f32 win32Window_displayScale(const Win32Window *win)
{
    if(!win)
        return 1.0f;

    return (*win).displayScale;
}

WindowDisplayMetrics win32Window_displayMetrics(const Win32Window *win)
{
    if(!win)
        return WindowDisplayMetrics();

    f32 scale = win32Window_displayScale(win);
    if(!(scale > 0.0f))
        scale = 1.0f;

    u32 bw = win32Window_widthPx(win) > 0 ? (u32) win32Window_widthPx(win) : 1u;
    u32 bh = win32Window_heightPx(win) > 0 ? (u32) win32Window_heightPx(win) : 1u;
    u32 lw = (u32) ((f32) bw / scale + 0.5f);
    u32 lh = (u32) ((f32) bh / scale + 0.5f);
    if(lw == 0u)
        lw = 1u;

    if(lh == 0u)
        lh = 1u;

    return WindowDisplayMetrics(lw, lh, bw, bh, bw, bh, win32Window_refreshHz(win));
}

;;GETTER
f32 win32Window_refreshHz(const Win32Window *win)
{
    if(!win)
        return 60.0f;

    return (*win).refreshHz;
}

;;SETTER
fn win32Window_setCallbacks(Win32Window *win, const WindowEventCallbacks *callbacks)
{
    if(!win)
        return;

    if(!callbacks)
    {
        WindowEventCallbacks zero;
        memset(&zero, 0, sizeof(WindowEventCallbacks));
        (*win).callbacks = zero;
        return;
    }

    (*win).callbacks = *callbacks;
}

;;GETTER
static WindowEventCallbacks win32Window_callbacksCopy(const Win32Window *win)
{
    WindowEventCallbacks empty;
    memset(&empty, 0, sizeof(WindowEventCallbacks));

    if(!win)
        return empty;

    return (*win).callbacks;
}

bool win32Window_pump(u64 timeoutNs)
{
#if defined(VEX_PLATFORM_WINDOWS)
    if(timeoutNs > 0)
    {
        DWORD ms = (DWORD) (timeoutNs / 1000000ULL);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, ms, QS_ALLINPUT);
    }

    MSG msg;
    bool processed = false;
    while(PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
        processed = true;
    }

    return processed;
#else
    (discard) timeoutNs;
    return false;
#endif
}

bool win32Window_pumpStep()
{
    return win32Window_pump(0);
}

fn win32Window_wake()
{
#if defined(VEX_PLATFORM_WINDOWS)
    PostThreadMessageA(GetCurrentThreadId(), WM_NULL, 0, 0);
#endif
}

;;GETTER
bool win32Window_shouldClose(const Win32Window *win)
{
    if(!win)
        return false;

    return atomic_load(&(*win).shouldClose);
}

fn win32Window_setShouldClose(Win32Window *win, bool shouldClose)
{
    _Atomic bool *atom = (_Atomic bool*) win32Window_shouldCloseAtom(win);
    if(!atom)
        return;

    atomic_store(atom, shouldClose);
}

static u32 win32Window_incHandoffDepth(Win32Window *win)
{
    _Atomic u32 *atom = (_Atomic u32*) win32Window_handoffAtom(win);
    if(!atom)
        return 0;

    return atomic_fetch_add(atom, 1);
}

static u32 win32Window_decHandoffDepth(Win32Window *win)
{
    _Atomic u32 *atom = (_Atomic u32*) win32Window_handoffAtom(win);
    if(!atom)
        return 0;

    u32 cur = atomic_load(atom);
    while(cur > 0)
    {
        if(atomic_compare_exchange_weak(atom, &cur, cur - 1))
            return cur;
    }

    return 0;
}

;;GETTER
static u32 win32Window_handoffDepth(const Win32Window *win)
{
    if(!win)
        return 0;

    return atomic_load(&(*win).handoffDepth);
}

fn win32Window_beginHandoff(Win32Window *win)
{
    if(!win)
        return;

    u32 prev = win32Window_incHandoffDepth(win);
    if(prev == 0)
    {
        WindowEventCallbacks cb = win32Window_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, true);
    }
}

fn win32Window_endHandoff(Win32Window *win)
{
    if(!win)
        return;

    u32 prev = win32Window_decHandoffDepth(win);
    if(prev == 1)
    {
        WindowEventCallbacks cb = win32Window_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, false);
    }
}

bool win32Window_isInLiveResize(const Win32Window *win)
{
    return win32Window_handoffDepth(win) > 0;
}
