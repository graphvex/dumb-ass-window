#include "vex.h"
#include "win32_internal.h"
#include "graphvex/window/nio/dumb_window_memory.h"
#include "re/type/re_type.h"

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
static utf8 *win32Window_titleBuf(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).title;
}

;;GETTER
static any win32Window_shouldCloseAtom(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).shouldClose;
}

;;GETTER
static any win32Window_handoffAtom(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).handoffDepth;
}

static fn win32Window_writeTitleBuf(Win32Window win, string title)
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
static fn win32ApplyDwm(Win32Window win)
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
static fn win32Window_initDefaults(Win32Window win, Window window, bool ownsWindow,
                                   string title, i32 widthPx, i32 heightPx)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    memset(x, 0, sizeof(Win32WindowData));
    (*x).window = window;
    (*x).ownsWindow = ownsWindow;

    (*x).widthPx = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    (*x).heightPx = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;
    (*x).visible = false;
    (*x).decoration = WINDOW_DECORATION_STANDARD;
    (*x).resizable = true;
    (*x).opacity = 1.0f;
    (*x).alwaysOnTop = false;
    (*x).cursorType = WINDOW_CURSOR_DEFAULT;
    (*x).backdrop = WIN32_BACKDROP_NONE;
    (*x).darkTitleBar = false;
    (*x).cornerPref = WIN32_CORNER_DEFAULT;
    (*x).hasMinimizeBtn = true;
    (*x).hasMaximizeBtn = true;
    (*x).hasCloseBtn = true;
    (*x).displayScale = 1.0f;
    (*x).refreshHz = 60.0f;

    win32Window_writeTitleBuf(win, title);
    atomic_store((_Atomic bool*) win32Window_shouldCloseAtom(win), false);
    atomic_store((_Atomic u32*) win32Window_handoffAtom(win), 0);
}

;;CONSTRUCTOR
Win32Window win32Window_0()
{
    return win32Window_3("vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);
}

;;CONSTRUCTOR
Win32Window win32Window_1(Window window)
{
    Win32Window empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
        return empty;

    Win32WindowData *data = (Win32WindowData*) Memory_alloc(TYPE_BYTE_ARRAY, arena, sizeof(Win32WindowData));
    if(!data)
        return empty;

    Win32Window win;
    win.id = TYPE_BYTE_ARRAY;
    win.pointer = data;

    win32Window_initDefaults(win, window, false, "vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);

#if defined(VEX_PLATFORM_WINDOWS)
    if(window.pointer && window.pointer != FREED)
        win32ApplyDwm(win);
#endif

    return win;
}

;;CONSTRUCTOR
Win32Window win32Window_3(string title, i32 widthPx, i32 heightPx)
{
    Win32Window empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    string resolved = title;
    if(!resolved || resolved[0] == 0)
        resolved = "vex";

    i32 w = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    i32 h = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;

    Window raw = Window(resolved, w, h);
    if(!raw.pointer || raw.pointer == FREED)
        return empty;

    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
    {
        Window_destroy(&raw);
        return empty;
    }

    Win32WindowData *data = (Win32WindowData*) Memory_alloc(TYPE_BYTE_ARRAY, arena, sizeof(Win32WindowData));
    if(!data)
    {
        Window_destroy(&raw);
        return empty;
    }

    Win32Window win;
    win.id = TYPE_BYTE_ARRAY;
    win.pointer = data;

    win32Window_initDefaults(win, raw, true, resolved, w, h);

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif

    return win;
}

;;GETTER
static bool win32Window_ownsWindow(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).ownsWindow;
}

;;DECONSTRUCT
fn win32Window_destroy(Win32Window *win)
{
    if(!win)
        return;

    Win32Window w = *win;
    if(!w.pointer || w.pointer == FREED)
        return;

    if(win32Window_ownsWindow(w))
    {
        Window raw = win32Window_window(w);
        if(raw.pointer && raw.pointer != FREED)
            Window_destroy(&raw);
    }

    Object_free(*win);
}

;;GETTER
Window win32Window_window(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
    {
        Window empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*x).window;
}

any win32Window_nativeHandle(Win32Window win)
{
    Window raw = win32Window_window(win);
    if(!raw.pointer || raw.pointer == FREED)
        return nullptr;

    return Window_nativeHandle(raw);
}

fn win32Window_setTitle(Win32Window win, string title)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    win32Window_writeTitleBuf(win, title);

#if defined(VEX_PLATFORM_WINDOWS)
    any handle = win32Window_nativeHandle(win);
    if(handle)
        SetWindowTextA((HWND) handle, win32Window_title(win));
#endif
}

;;GETTER
string win32Window_title(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return "";

    return (*x).title;
}

;;SETTER
fn win32Window_setSizePx(Win32Window win, i32 widthPx, i32 heightPx)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED || widthPx <= 0 || heightPx <= 0)
        return;

    (*x).widthPx = widthPx;
    (*x).heightPx = heightPx;

#if defined(VEX_PLATFORM_WINDOWS)
    any handle = win32Window_nativeHandle(win);
    if(handle)
        SetWindowPos((HWND) handle, nullptr, 0, 0, widthPx, heightPx,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
}

;;GETTER
i32 win32Window_widthPx(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).widthPx;
}

;;GETTER
i32 win32Window_heightPx(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).heightPx;
}

;;SETTER
fn win32Window_setVisible(Win32Window win, bool visible)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).visible = visible;

#if defined(VEX_PLATFORM_WINDOWS)
    any handle = win32Window_nativeHandle(win);
    if(handle)
        ShowWindow((HWND) handle, visible ? SW_SHOW : SW_HIDE);
#endif
}

;;GETTER
bool win32Window_isVisible(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).visible;
}

;;SETTER
fn win32Window_setDecoration(Win32Window win, WindowDecoration mode)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(mode != WINDOW_DECORATION_STANDARD
        && mode != WINDOW_DECORATION_BORDERLESS
        && mode != WINDOW_DECORATION_NAKED)
        return;

    (*x).decoration = mode;
}

;;GETTER
WindowDecoration win32Window_decoration(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return WINDOW_DECORATION_STANDARD;

    return (*x).decoration;
}

;;SETTER
fn win32Window_setResizable(Win32Window win, bool resizable)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).resizable = resizable;
}

;;GETTER
bool win32Window_isResizable(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).resizable;
}

;;SETTER
fn win32Window_setOpacity(Win32Window win, f32 opacity)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED || isnan(opacity) || isinf(opacity))
        return;

    f32 clamped = opacity;
    if(clamped < 0.0f)
        clamped = 0.0f;

    if(clamped > 1.0f)
        clamped = 1.0f;

    (*x).opacity = clamped;
}

;;GETTER
f32 win32Window_opacity(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).opacity;
}

;;SETTER
fn win32Window_setAlwaysOnTop(Win32Window win, bool onTop)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).alwaysOnTop = onTop;
}

;;GETTER
bool win32Window_isAlwaysOnTop(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).alwaysOnTop;
}

;;SETTER
fn win32Window_setCursorType(Win32Window win, WindowCursorType type)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED || (u32) type > (u32) WINDOW_CURSOR_HIDDEN)
        return;

    (*x).cursorType = type;
}

;;GETTER
WindowCursorType win32Window_cursorType(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return WINDOW_CURSOR_DEFAULT;

    return (*x).cursorType;
}

;;SETTER
fn win32Window_setBackdrop(Win32Window win, Win32BackdropMode mode)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED || (u32) mode > (u32) WIN32_BACKDROP_TABBED)
        return;

    (*x).backdrop = mode;

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif
}

;;GETTER
Win32BackdropMode win32Window_backdrop(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return WIN32_BACKDROP_NONE;

    return (*x).backdrop;
}

;;SETTER
fn win32Window_setDarkTitleBar(Win32Window win, bool dark)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).darkTitleBar = dark;

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif
}

;;GETTER
bool win32Window_isDarkTitleBar(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).darkTitleBar;
}

;;SETTER
fn win32Window_setCornerPreference(Win32Window win, Win32CornerPreference pref)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED || (u32) pref > (u32) WIN32_CORNER_ROUND_SMALL)
        return;

    (*x).cornerPref = pref;

#if defined(VEX_PLATFORM_WINDOWS)
    win32ApplyDwm(win);
#endif
}

;;GETTER
Win32CornerPreference win32Window_cornerPreference(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return WIN32_CORNER_DEFAULT;

    return (*x).cornerPref;
}

;;SETTER
fn win32Window_setCaptionButtons(Win32Window win, bool minimize, bool maximize, bool closeBtn)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).hasMinimizeBtn = minimize;
    (*x).hasMaximizeBtn = maximize;
    (*x).hasCloseBtn = closeBtn;
}

;;GETTER
bool win32Window_hasMinimizeButton(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).hasMinimizeBtn;
}

;;GETTER
bool win32Window_hasMaximizeButton(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).hasMaximizeBtn;
}

;;GETTER
bool win32Window_hasCloseButton(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).hasCloseBtn;
}

;;GETTER
f32 win32Window_displayScale(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).displayScale;
}

WindowDisplayMetrics win32Window_displayMetrics(Win32Window win)
{
    if(!win.pointer || win.pointer == FREED)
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
f32 win32Window_refreshHz(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return 60.0f;

    return (*x).refreshHz;
}

;;SETTER
fn win32Window_setCallbacks(Win32Window win, const WindowEventCallbacks *callbacks)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(!callbacks)
    {
        WindowEventCallbacks zero;
        memset(&zero, 0, sizeof(WindowEventCallbacks));
        (*x).callbacks = zero;
        return;
    }

    (*x).callbacks = *callbacks;
}

;;GETTER
static WindowEventCallbacks win32Window_callbacksCopy(Win32Window win)
{
    WindowEventCallbacks empty;
    memset(&empty, 0, sizeof(WindowEventCallbacks));

    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return empty;

    return (*x).callbacks;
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
bool win32Window_shouldClose(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).shouldClose);
}

fn win32Window_setShouldClose(Win32Window win, bool shouldClose)
{
    _Atomic bool *atom = (_Atomic bool*) win32Window_shouldCloseAtom(win);
    if(!atom)
        return;

    atomic_store(atom, shouldClose);
}

static u32 win32Window_incHandoffDepth(Win32Window win)
{
    _Atomic u32 *atom = (_Atomic u32*) win32Window_handoffAtom(win);
    if(!atom)
        return 0;

    return atomic_fetch_add(atom, 1);
}

static u32 win32Window_decHandoffDepth(Win32Window win)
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
static u32 win32Window_handoffDepth(Win32Window win)
{
    Win32WindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return atomic_load(&(*x).handoffDepth);
}

fn win32Window_beginHandoff(Win32Window win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 prev = win32Window_incHandoffDepth(win);
    if(prev == 0)
    {
        WindowEventCallbacks cb = win32Window_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, true);
    }
}

fn win32Window_endHandoff(Win32Window win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 prev = win32Window_decHandoffDepth(win);
    if(prev == 1)
    {
        WindowEventCallbacks cb = win32Window_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, false);
    }
}

bool win32Window_isInLiveResize(Win32Window win)
{
    return win32Window_handoffDepth(win) > 0;
}
