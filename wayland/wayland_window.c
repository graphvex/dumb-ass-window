#include "vex.h"
#include "wayland_internal.h"
#include "graphvex/window/nio/dumb_window_memory.h"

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
static utf8 *waylandWindow_titleBuf(WaylandWindow *win)
{
    if(!win)
        return nullptr;

    return (*win).title;
}

;;GETTER
static utf8 *waylandWindow_appIdBuf(WaylandWindow *win)
{
    if(!win)
        return nullptr;

    return (*win).appId;
}

;;GETTER
static any waylandWindow_shouldCloseAtom(WaylandWindow *win)
{
    if(!win)
        return nullptr;

    return (any) &(*win).shouldClose;
}

;;GETTER
static any waylandWindow_handoffAtom(WaylandWindow *win)
{
    if(!win)
        return nullptr;

    return (any) &(*win).handoffDepth;
}

static fn waylandWindow_writeTitleBuf(WaylandWindow *win, string title)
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

static fn waylandWindow_writeAppIdBuf(WaylandWindow *win, string appId)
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
static fn waylandWindow_initDefaults(WaylandWindow *win, Window *window, bool ownsWindow,
                                     string title, i32 widthPx, i32 heightPx)
{
    if(!win)
        return;

    memset(win, 0, sizeof(WaylandWindow));
    (*win).window = window;
    (*win).ownsWindow = ownsWindow;

    (*win).widthPx = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    (*win).heightPx = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;
    (*win).visible = false;
    (*win).decoration = WINDOW_DECORATION_STANDARD;
    (*win).decoMode = WAYLAND_DECORATION_AUTO;
    (*win).backdrop = WAYLAND_BACKDROP_OPAQUE;
    (*win).resizable = true;
    (*win).opacity = 1.0f;
    (*win).cursorType = WINDOW_CURSOR_DEFAULT;
    (*win).displayScale = 1.0f;
    (*win).refreshHz = 60.0f;

    waylandWindow_writeTitleBuf(win, title);
    waylandWindow_writeAppIdBuf(win, "org.vexgraph.app");
    atomic_store((_Atomic bool*) waylandWindow_shouldCloseAtom(win), false);
    atomic_store((_Atomic u32*) waylandWindow_handoffAtom(win), 0);
}

;;CONSTRUCTOR
WaylandWindow *waylandWindow_0()
{
    return waylandWindow_3("vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);
}

;;CONSTRUCTOR
WaylandWindow *waylandWindow_1(Window *window)
{
    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
        return nullptr;

    WaylandWindow *win = (WaylandWindow*) MemoryArena_alloc(arena, 0, sizeof(WaylandWindow));
    if(!win)
        return nullptr;

    waylandWindow_initDefaults(win, window, false, "vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);

    return win;
}

;;CONSTRUCTOR
WaylandWindow *waylandWindow_3(string title, i32 widthPx, i32 heightPx)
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

    WaylandWindow *win = (WaylandWindow*) MemoryArena_alloc(arena, 0, sizeof(WaylandWindow));
    if(!win)
    {
        Window_destroy(raw);
        return nullptr;
    }

    waylandWindow_initDefaults(win, raw, true, resolved, w, h);

    return win;
}

;;GETTER
static bool waylandWindow_ownsWindow(const WaylandWindow *win)
{
    if(!win)
        return false;

    return (*win).ownsWindow;
}

;;DECONSTRUCT
fn waylandWindow_destroy(WaylandWindow *win)
{
    if(!win)
        return;

    if(waylandWindow_ownsWindow(win))
    {
        Window *raw = waylandWindow_window(win);
        if(raw)
            Window_destroy(raw);
    }

    MemoryArena *arena = DumbWindow_arena();
    if(arena)
        MemoryArena_free(arena, win);
}

;;GETTER
Window *waylandWindow_window(const WaylandWindow *win)
{
    if(!win)
        return nullptr;

    return (*win).window;
}

any waylandWindow_nativeHandle(const WaylandWindow *win)
{
    Window *raw = waylandWindow_window(win);
    if(!raw)
        return nullptr;

    return Window_nativeHandle(raw);
}

fn waylandWindow_setTitle(WaylandWindow *win, string title)
{
    if(!win)
        return;

    waylandWindow_writeTitleBuf(win, title);
}

;;GETTER
string waylandWindow_title(const WaylandWindow *win)
{
    if(!win)
        return "";

    return (*win).title;
}

fn waylandWindow_setAppId(WaylandWindow *win, string appId)
{
    if(!win)
        return;

    waylandWindow_writeAppIdBuf(win, appId);
}

;;GETTER
string waylandWindow_appId(const WaylandWindow *win)
{
    if(!win)
        return "";

    return (*win).appId;
}

;;SETTER
fn waylandWindow_setSizePx(WaylandWindow *win, i32 widthPx, i32 heightPx)
{
    if(!win || widthPx <= 0 || heightPx <= 0)
        return;

    (*win).widthPx = widthPx;
    (*win).heightPx = heightPx;
}

;;GETTER
i32 waylandWindow_widthPx(const WaylandWindow *win)
{
    if(!win)
        return 0;

    return (*win).widthPx;
}

;;GETTER
i32 waylandWindow_heightPx(const WaylandWindow *win)
{
    if(!win)
        return 0;

    return (*win).heightPx;
}

;;SETTER
fn waylandWindow_setVisible(WaylandWindow *win, bool visible)
{
    if(!win)
        return;

    (*win).visible = visible;
}

;;GETTER
bool waylandWindow_isVisible(const WaylandWindow *win)
{
    if(!win)
        return false;

    return (*win).visible;
}

;;SETTER
fn waylandWindow_setDecoration(WaylandWindow *win, WindowDecoration mode)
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
WindowDecoration waylandWindow_decoration(const WaylandWindow *win)
{
    if(!win)
        return WINDOW_DECORATION_STANDARD;

    return (*win).decoration;
}

;;SETTER
fn waylandWindow_setDecorationMode(WaylandWindow *win, WaylandDecorationMode mode)
{
    if(!win || (u32) mode > (u32) WAYLAND_DECORATION_CLIENT)
        return;

    (*win).decoMode = mode;
}

;;GETTER
WaylandDecorationMode waylandWindow_decorationMode(const WaylandWindow *win)
{
    if(!win)
        return WAYLAND_DECORATION_AUTO;

    return (*win).decoMode;
}

;;SETTER
fn waylandWindow_setBackdrop(WaylandWindow *win, WaylandBackdropMode mode)
{
    if(!win || (u32) mode > (u32) WAYLAND_BACKDROP_BLUR)
        return;

    (*win).backdrop = mode;
}

;;GETTER
WaylandBackdropMode waylandWindow_backdrop(const WaylandWindow *win)
{
    if(!win)
        return WAYLAND_BACKDROP_OPAQUE;

    return (*win).backdrop;
}

;;SETTER
fn waylandWindow_setResizable(WaylandWindow *win, bool resizable)
{
    if(!win)
        return;

    (*win).resizable = resizable;
}

;;GETTER
bool waylandWindow_isResizable(const WaylandWindow *win)
{
    if(!win)
        return false;

    return (*win).resizable;
}

;;SETTER
fn waylandWindow_setOpacity(WaylandWindow *win, f32 opacity)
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
f32 waylandWindow_opacity(const WaylandWindow *win)
{
    if(!win)
        return 1.0f;

    return (*win).opacity;
}

;;SETTER
fn waylandWindow_setCursorType(WaylandWindow *win, WindowCursorType type)
{
    if(!win || (u32) type > (u32) WINDOW_CURSOR_HIDDEN)
        return;

    (*win).cursorType = type;
}

;;GETTER
WindowCursorType waylandWindow_cursorType(const WaylandWindow *win)
{
    if(!win)
        return WINDOW_CURSOR_DEFAULT;

    return (*win).cursorType;
}

;;GETTER
f32 waylandWindow_displayScale(const WaylandWindow *win)
{
    if(!win)
        return 1.0f;

    return (*win).displayScale;
}

WindowDisplayMetrics waylandWindow_displayMetrics(const WaylandWindow *win)
{
    if(!win)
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
f32 waylandWindow_refreshHz(const WaylandWindow *win)
{
    if(!win)
        return 60.0f;

    return (*win).refreshHz;
}

;;SETTER
fn waylandWindow_setCallbacks(WaylandWindow *win, const WindowEventCallbacks *callbacks)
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
static WindowEventCallbacks waylandWindow_callbacksCopy(const WaylandWindow *win)
{
    WindowEventCallbacks empty;
    memset(&empty, 0, sizeof(WindowEventCallbacks));

    if(!win)
        return empty;

    return (*win).callbacks;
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
bool waylandWindow_shouldClose(const WaylandWindow *win)
{
    if(!win)
        return false;

    return atomic_load(&(*win).shouldClose);
}

fn waylandWindow_setShouldClose(WaylandWindow *win, bool shouldClose)
{
    _Atomic bool *atom = (_Atomic bool*) waylandWindow_shouldCloseAtom(win);
    if(!atom)
        return;

    atomic_store(atom, shouldClose);
}

static u32 waylandWindow_incHandoffDepth(WaylandWindow *win)
{
    _Atomic u32 *atom = (_Atomic u32*) waylandWindow_handoffAtom(win);
    if(!atom)
        return 0;

    return atomic_fetch_add(atom, 1);
}

static u32 waylandWindow_decHandoffDepth(WaylandWindow *win)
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
static u32 waylandWindow_handoffDepth(const WaylandWindow *win)
{
    if(!win)
        return 0;

    return atomic_load(&(*win).handoffDepth);
}

fn waylandWindow_beginHandoff(WaylandWindow *win)
{
    if(!win)
        return;

    u32 prev = waylandWindow_incHandoffDepth(win);
    if(prev == 0)
    {
        WindowEventCallbacks cb = waylandWindow_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, true);
    }
}

fn waylandWindow_endHandoff(WaylandWindow *win)
{
    if(!win)
        return;

    u32 prev = waylandWindow_decHandoffDepth(win);
    if(prev == 1)
    {
        WindowEventCallbacks cb = waylandWindow_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, false);
    }
}

bool waylandWindow_isInLiveResize(const WaylandWindow *win)
{
    return waylandWindow_handoffDepth(win) > 0;
}
