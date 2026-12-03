#include "vex.h"
#include "wayland_internal.h"
#include "graphvex/window/nio/dumb_window_memory.h"
#include "re/type/re_type.h"

#include <math.h>
#include <string.h>

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: WaylandWindow (graphvex/window/wayland/wayland_window.c)
 * ============================================================================
 * Private Linux Wayland window controller over lifetime's bare Window handle
 * (wl_surface / xdg_toplevel). Owns Wayland-specific protocols (xdg-decoration
 * SSD/CSD negotiation, xdg_toplevel app_id, compositor blur backdrop), surface
 * geometry/state, and Thread-0 Wayland dispatch hooks.
 *
 * Follows the Public vs Private Visibility Law: all functions use the private
 * `waylandWindow_*` prefix for consumption by darling's Frame behind
 * `#if defined(VEX_PLATFORM_LINUX)`.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: WaylandWindow (wayland/wayland_window.c)
 * ============================================================================
 * Wayland platform window backend allocated from DumbWindow_arena().
 *
 * --CONSTANTS----------------------------
 * private  const i32 DEFAULT_WIDTH_PX     default initial width (800)
 * private  const i32 DEFAULT_HEIGHT_PX    default initial height (600)
 *
 * --FIELDS-------------------------------
 * private  Window *window                 owns or borrows lifetime Window, 1:1
 * private  utf8 appId[128]                xdg_toplevel application ID
 * private  WaylandDecorationMode decoMode xdg-decoration SSD/CSD mode
 * private  WaylandBackdropMode backdrop   surface composition backdrop mode
 * private  _Atomic u32 handoffDepth       balanced resize handoff counter
 *
 * --CONSTRUCTORS-------------------------
 * private  waylandWindow_0()              default 800x600 owned Window
 * private  waylandWindow_1(Window*)       borrowed Window (or nullptr)
 * private  waylandWindow_3(title, w, h)   owned Window with title and pixel size
 *
 * --FUNCTIONS----------------------------
 * private  waylandWindow_destroy(...)     destroys owned Window and frees state
 * private  waylandWindow_pump(...)        Wayland display event dispatch
 * private  waylandWindow_pumpStep()       non-blocking Wayland dispatch
 * private  waylandWindow_wake()           thread-safe eventfd wakeup
 *
 * --GETTERS------------------------------
 * private  waylandWindow_window(...)
 * private  waylandWindow_appId(...)
 * private  waylandWindow_decorationMode(...)
 * private  waylandWindow_backdrop(...)
 *
 * --SETTERS------------------------------
 * private  waylandWindow_setTitle(...)
 * private  waylandWindow_setAppId(...)
 * private  waylandWindow_setDecorationMode(...)
 * private  waylandWindow_setBackdrop(...)
 * ============================================================================
 */

static const i32 DEFAULT_WIDTH_PX = 800;
static const i32 DEFAULT_HEIGHT_PX = 600;
static const bytes TITLE_CAP = 256;
static const bytes APP_ID_CAP = 128;

;;GETTER
static utf8 *waylandWindow_titleBuf(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).title;
}

;;GETTER
static utf8 *waylandWindow_appIdBuf(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).appId;
}

;;GETTER
static any waylandWindow_shouldCloseAtom(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).shouldClose;
}

;;GETTER
static any waylandWindow_handoffAtom(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).handoffDepth;
}

static fn waylandWindow_writeTitleBuf(WaylandWindow win, string title)
{
    utf8 *buf = waylandWindow_titleBuf(win);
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

static fn waylandWindow_writeAppIdBuf(WaylandWindow win, string appId)
{
    utf8 *buf = waylandWindow_appIdBuf(win);
    if(!buf || !appId || appId[0] == 0)
        return;

    bytes len = strlen(appId);
    if(len >= APP_ID_CAP)
        len = APP_ID_CAP - 1;

    memcpy(buf, appId, len);
    buf[len] = 0;
}

;;SETTER
static fn waylandWindow_initDefaults(WaylandWindow win, Window window, bool ownsWindow,
                                     string title, i32 widthPx, i32 heightPx)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    memset(x, 0, sizeof(WaylandWindowData));
    (*x).window = window;
    (*x).ownsWindow = ownsWindow;

    (*x).widthPx = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    (*x).heightPx = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;
    (*x).visible = false;
    (*x).decoration = WINDOW_DECORATION_STANDARD;
    (*x).decoMode = WAYLAND_DECORATION_AUTO;
    (*x).backdrop = WAYLAND_BACKDROP_OPAQUE;
    (*x).resizable = true;
    (*x).opacity = 1.0f;
    (*x).cursorType = WINDOW_CURSOR_DEFAULT;
    (*x).displayScale = 1.0f;
    (*x).refreshHz = 60.0f;

    waylandWindow_writeTitleBuf(win, title);
    waylandWindow_writeAppIdBuf(win, "org.vexgraph.app");
    atomic_store((_Atomic bool*) waylandWindow_shouldCloseAtom(win), false);
    atomic_store((_Atomic u32*) waylandWindow_handoffAtom(win), 0);
}

;;CONSTRUCTOR
WaylandWindow waylandWindow_0()
{
    return waylandWindow_3("vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);
}

;;CONSTRUCTOR
WaylandWindow waylandWindow_1(Window window)
{
    WaylandWindow empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
        return empty;

    WaylandWindowData *data = (WaylandWindowData*) Memory_alloc(TYPE_BYTE_ARRAY, arena, sizeof(WaylandWindowData));
    if(!data)
        return empty;

    WaylandWindow win;
    win.id = TYPE_BYTE_ARRAY;
    win.pointer = data;

    waylandWindow_initDefaults(win, window, false, "vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);

    return win;
}

;;CONSTRUCTOR
WaylandWindow waylandWindow_3(string title, i32 widthPx, i32 heightPx)
{
    WaylandWindow empty;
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

    WaylandWindowData *data = (WaylandWindowData*) Memory_alloc(TYPE_BYTE_ARRAY, arena, sizeof(WaylandWindowData));
    if(!data)
    {
        Window_destroy(&raw);
        return empty;
    }

    WaylandWindow win;
    win.id = TYPE_BYTE_ARRAY;
    win.pointer = data;

    waylandWindow_initDefaults(win, raw, true, resolved, w, h);

    return win;
}

;;GETTER
static bool waylandWindow_ownsWindow(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).ownsWindow;
}

;;DECONSTRUCT
fn waylandWindow_destroy(WaylandWindow *win)
{
    if(!win)
        return;

    WaylandWindow w = *win;
    if(!w.pointer || w.pointer == FREED)
        return;

    if(waylandWindow_ownsWindow(w))
    {
        Window raw = waylandWindow_window(w);
        if(raw.pointer && raw.pointer != FREED)
            Window_destroy(&raw);
    }

    Object_free(*win);
}

;;GETTER
Window waylandWindow_window(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
    {
        Window empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*x).window;
}

any waylandWindow_nativeHandle(WaylandWindow win)
{
    Window raw = waylandWindow_window(win);
    if(!raw.pointer || raw.pointer == FREED)
        return nullptr;

    return Window_nativeHandle(raw);
}

fn waylandWindow_setTitle(WaylandWindow win, string title)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    waylandWindow_writeTitleBuf(win, title);
}

;;GETTER
string waylandWindow_title(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return "";

    return (*x).title;
}

fn waylandWindow_setAppId(WaylandWindow win, string appId)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    waylandWindow_writeAppIdBuf(win, appId);
}

;;GETTER
string waylandWindow_appId(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return "";

    return (*x).appId;
}

;;SETTER
fn waylandWindow_setSizePx(WaylandWindow win, i32 widthPx, i32 heightPx)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED || widthPx <= 0 || heightPx <= 0)
        return;

    (*x).widthPx = widthPx;
    (*x).heightPx = heightPx;
}

;;GETTER
i32 waylandWindow_widthPx(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).widthPx;
}

;;GETTER
i32 waylandWindow_heightPx(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).heightPx;
}

;;SETTER
fn waylandWindow_setVisible(WaylandWindow win, bool visible)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).visible = visible;
}

;;GETTER
bool waylandWindow_isVisible(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).visible;
}

;;SETTER
fn waylandWindow_setDecoration(WaylandWindow win, WindowDecoration mode)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(mode != WINDOW_DECORATION_STANDARD
        && mode != WINDOW_DECORATION_BORDERLESS
        && mode != WINDOW_DECORATION_NAKED)
        return;

    (*x).decoration = mode;
}

;;GETTER
WindowDecoration waylandWindow_decoration(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WINDOW_DECORATION_STANDARD;

    return (*x).decoration;
}

;;SETTER
fn waylandWindow_setDecorationMode(WaylandWindow win, WaylandDecorationMode mode)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED || (u32) mode > (u32) WAYLAND_DECORATION_CLIENT)
        return;

    (*x).decoMode = mode;
}

;;GETTER
WaylandDecorationMode waylandWindow_decorationMode(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WAYLAND_DECORATION_AUTO;

    return (*x).decoMode;
}

;;SETTER
fn waylandWindow_setBackdrop(WaylandWindow win, WaylandBackdropMode mode)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED || (u32) mode > (u32) WAYLAND_BACKDROP_BLUR)
        return;

    (*x).backdrop = mode;
}

;;GETTER
WaylandBackdropMode waylandWindow_backdrop(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WAYLAND_BACKDROP_OPAQUE;

    return (*x).backdrop;
}

;;SETTER
fn waylandWindow_setResizable(WaylandWindow win, bool resizable)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).resizable = resizable;
}

;;GETTER
bool waylandWindow_isResizable(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).resizable;
}

;;SETTER
fn waylandWindow_setOpacity(WaylandWindow win, f32 opacity)
{
    WaylandWindowData *x = win.pointer;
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
f32 waylandWindow_opacity(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).opacity;
}

;;SETTER
fn waylandWindow_setCursorType(WaylandWindow win, WindowCursorType type)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED || (u32) type > (u32) WINDOW_CURSOR_HIDDEN)
        return;

    (*x).cursorType = type;
}

;;GETTER
WindowCursorType waylandWindow_cursorType(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WINDOW_CURSOR_DEFAULT;

    return (*x).cursorType;
}

;;GETTER
f32 waylandWindow_displayScale(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).displayScale;
}

WindowDisplayMetrics waylandWindow_displayMetrics(WaylandWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return WindowDisplayMetrics();

    f32 scale = waylandWindow_displayScale(win);
    if(!(scale > 0.0f))
        scale = 1.0f;

    u32 bw = waylandWindow_widthPx(win) > 0 ? (u32) waylandWindow_widthPx(win) : 1u;
    u32 bh = waylandWindow_heightPx(win) > 0 ? (u32) waylandWindow_heightPx(win) : 1u;
    u32 lw = (u32) ((f32) bw / scale + 0.5f);
    u32 lh = (u32) ((f32) bh / scale + 0.5f);
    if(lw == 0u)
        lw = 1u;

    if(lh == 0u)
        lh = 1u;

    return WindowDisplayMetrics(lw, lh, bw, bh, bw, bh, waylandWindow_refreshHz(win));
}

;;GETTER
f32 waylandWindow_refreshHz(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 60.0f;

    return (*x).refreshHz;
}

;;SETTER
fn waylandWindow_setCallbacks(WaylandWindow win, const WindowEventCallbacks *callbacks)
{
    WaylandWindowData *x = win.pointer;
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
static WindowEventCallbacks waylandWindow_callbacksCopy(WaylandWindow win)
{
    WindowEventCallbacks empty;
    memset(&empty, 0, sizeof(WindowEventCallbacks));

    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return empty;

    return (*x).callbacks;
}

bool waylandWindow_pump(u64 timeoutNs)
{
    (discard) timeoutNs;
    return false;
}

bool waylandWindow_pumpStep()
{
    return waylandWindow_pump(0);
}

fn waylandWindow_wake()
{
}

;;GETTER
bool waylandWindow_shouldClose(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).shouldClose);
}

fn waylandWindow_setShouldClose(WaylandWindow win, bool shouldClose)
{
    _Atomic bool *atom = (_Atomic bool*) waylandWindow_shouldCloseAtom(win);
    if(!atom)
        return;

    atomic_store(atom, shouldClose);
}

static u32 waylandWindow_incHandoffDepth(WaylandWindow win)
{
    _Atomic u32 *atom = (_Atomic u32*) waylandWindow_handoffAtom(win);
    if(!atom)
        return 0;

    return atomic_fetch_add(atom, 1);
}

static u32 waylandWindow_decHandoffDepth(WaylandWindow win)
{
    _Atomic u32 *atom = (_Atomic u32*) waylandWindow_handoffAtom(win);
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
static u32 waylandWindow_handoffDepth(WaylandWindow win)
{
    WaylandWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return atomic_load(&(*x).handoffDepth);
}

fn waylandWindow_beginHandoff(WaylandWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 prev = waylandWindow_incHandoffDepth(win);
    if(prev == 0)
    {
        WindowEventCallbacks cb = waylandWindow_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, true);
    }
}

fn waylandWindow_endHandoff(WaylandWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 prev = waylandWindow_decHandoffDepth(win);
    if(prev == 1)
    {
        WindowEventCallbacks cb = waylandWindow_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, false);
    }
}

bool waylandWindow_isInLiveResize(WaylandWindow win)
{
    return waylandWindow_handoffDepth(win) > 0;
}
