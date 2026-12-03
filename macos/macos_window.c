#include "vex.h"
#include "macos_internal.h"
#include "graphvex/window/nio/dumb_window_memory.h"
#include "re/type/re_type.h"
#include "vexspoke/time/nanotime.h"

#include <math.h>
#include <string.h>

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: MacOSWindow (graphvex/window/macos/macos_window.c)
 * ============================================================================
 * Platform-agnostic state, lifecycle, traffic-light model, balanced resize /
 * fullscreen handoff, and Thread-0 callback dispatch core for MacOSWindow.
 * Allocates MacOSWindow from DumbWindow_arena(), optionally owns a lifetime
 * Window handle (when constructed via macOSWindow_0/3), and delegates AppKit
 * mutations to macos_window_cocoa.m, macos_traffic_light.m, macos_effect.m,
 * and macos_event.m.
 *
 * Follows the Public vs Private Visibility Law: all functions use the private
 * `macOSWindow_*` prefix because they are internal engine plumbing consumed
 * by darling's Frame behind `#if defined(VEX_PLATFORM_APPLE)`.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: MacOSWindow (macos/macos_window.c)
 * ============================================================================
 * Unified private macOS window controller owning configuration, traffic-light
 * buttons (enabled, visible, custom order, position), backdrop effects, and
 * single-pass event pump hooks.
 *
 * --CONSTANTS----------------------------
 * private  const i32 DEFAULT_WIDTH_PX     default initial content width (800)
 * private  const i32 DEFAULT_HEIGHT_PX    default initial content height (600)
 * private  const u32 TRAFFIC_LIGHT_COUNT  number of macOS standard buttons (3)
 *
 * --FIELDS-------------------------------
 * private  Window     *window             owns or borrows lifetime Window, 1:1
 * private  bool        ownsWindow         true when Window_destroy runs on teardown
 * private  utf8        title[256]         stored UTF-8 title string
 * private  bool        trafficLightEnabled[3]  per-button enabled flags
 * private  bool        trafficLightVisible[3]  per-button visible flags
 * private  u32         trafficLightOrder[3]    left-to-right slot order (0..2)
 * private  MacOSBackdropMode backdrop     active backdrop mode
 * private  WindowEventCallbacks callbacks copied caller callback table
 * private  _Atomic u32 handoffDepth       balanced resize/fullscreen handoff depth
 *
 * --CONSTRUCTORS-------------------------
 * private  macOSWindow_0()                default 800x600 owned Window
 * private  macOSWindow_1(Window*)         borrowed Window (or nullptr headless)
 * private  macOSWindow_3(title, w, h)     owned Window with title and pixel size
 *
 * --FUNCTIONS----------------------------
 * private  macOSWindow_destroy(...)       detaches bridges, destroys owned Window
 * private  macOSWindow_fire*(...)         Thread-0 callback dispatchers
 * private  macOSWindow_beginHandoff(...)  increments refcounted handoffDepth
 * private  macOSWindow_endHandoff(...)    decrements refcounted handoffDepth
 *
 * --GETTERS------------------------------
 * private  macOSWindow_window(...)        returns bound lifetime Window
 * private  macOSWindow_title(...)         returns stored title
 * private  macOSWindow_isTrafficLightEnabled(...)
 * private  macOSWindow_isTrafficLightVisible(...)
 * private  macOSWindow_trafficLightIndex(...)
 *
 * --SETTERS------------------------------
 * private  macOSWindow_setTitle(...)
 * private  macOSWindow_setTrafficLightEnabled(...)
 * private  macOSWindow_setTrafficLightVisible(...)
 * private  macOSWindow_setTrafficLightOrder(...)
 * private  macOSWindow_setTrafficLightIndex(...)
 * private  macOSWindow_setTrafficLightPosition(...)
 * private  macOSWindow_resetTrafficLights(...)
 * private  macOSWindow_setBackdrop(...)
 * private  macOSWindow_setCallbacks(...)
 * ============================================================================
 */

static const i32 DEFAULT_WIDTH_PX = 800;
static const i32 DEFAULT_HEIGHT_PX = 600;
static const u32 TRAFFIC_LIGHT_COUNT = 3;
static const bytes TITLE_CAP = 256;

;;GETTER
static utf8 *macOSWindow_titleBuf(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).title;
}

;;GETTER
static any macOSWindow_shouldCloseAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).shouldClose;
}

;;GETTER
static any macOSWindow_inputEnabledAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).inputEnabled;
}

;;GETTER
static any macOSWindow_occludedAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).occluded;
}

;;GETTER
static any macOSWindow_eventFocusedAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).eventFocused;
}

;;GETTER
static any macOSWindow_eventMinimizedAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).eventMinimized;
}

;;GETTER
static any macOSWindow_eventFullscreenAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).eventFullscreen;
}

;;GETTER
static any macOSWindow_fullscreenTransitionAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).fullscreenTransition;
}

;;GETTER
static any macOSWindow_handoffAtom(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (any) &(*x).handoffDepth;
}

static fn macOSWindow_writeTitleBuf(MacOSWindow win, string title)
{
    utf8 *buf = macOSWindow_titleBuf(win);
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

;;SETTER
static fn macOSWindow_initDefaults(MacOSWindow win, Window window, bool ownsWindow,
                                   string title, i32 widthPx, i32 heightPx)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    memset(x, 0, sizeof(MacOSWindowData));

    (*x).window = window;
    (*x).ownsWindow = ownsWindow;

    if(window.pointer && window.pointer != FREED)
        (*x).windowId = Window_id(window);

    (*x).widthPx = widthPx > 0 ? widthPx : DEFAULT_WIDTH_PX;
    (*x).heightPx = heightPx > 0 ? heightPx : DEFAULT_HEIGHT_PX;
    (*x).visible = false;
    (*x).acceptsKey = true;
    (*x).decoration = WINDOW_DECORATION_STANDARD;
    (*x).resizable = true;
    (*x).opacity = 1.0f;
    (*x).opaque = true;
    (*x).shadow = true;
    (*x).alwaysOnTop = false;
    (*x).movableByBackground = false;
    (*x).clickThrough = false;
    (*x).sharingAllowed = true;
    (*x).fullscreen = false;
    (*x).minimized = false;
    (*x).cursorType = WINDOW_CURSOR_DEFAULT;
    (*x).cursorLocked = false;
    (*x).displayScale = 1.0f;
    (*x).physicalScale = 1.0f;
    (*x).refreshHz = 60.0f;
    (*x).displayMetrics = WindowDisplayMetrics();
    (*x).screenMaxWidthPx = 1920;
    (*x).screenMaxHeightPx = 1080;

    (*x).trafficLightEnabled[0] = true;
    (*x).trafficLightEnabled[1] = true;
    (*x).trafficLightEnabled[2] = true;
    (*x).trafficLightVisible[0] = true;
    (*x).trafficLightVisible[1] = true;
    (*x).trafficLightVisible[2] = true;
    (*x).trafficLightOrder[0] = MACOS_TRAFFIC_LIGHT_CLOSE;
    (*x).trafficLightOrder[1] = MACOS_TRAFFIC_LIGHT_MINIMIZE;
    (*x).trafficLightOrder[2] = MACOS_TRAFFIC_LIGHT_ZOOM;
    (*x).trafficLightHasCustomOrigin = false;
    (*x).trafficLightOriginX = 0.0f;
    (*x).trafficLightOriginY = 0.0f;
    (*x).trafficLightHasBaseline = false;
    (*x).trafficLightDefaultOriginX = 0.0f;
    (*x).trafficLightDefaultOriginY = 0.0f;
    (*x).trafficLightDefaultStride = 20.0f;

    (*x).backdrop = MACOS_BACKDROP_OPAQUE;
    (*x).blurMaterial = MACOS_BLUR_MATERIAL_HUD;
    (*x).blurRadius = 20.0f;
    (*x).glassStyle = MACOS_GLASS_STYLE_REGULAR;
    (*x).glassCornerRadius = 0.0f;
    (*x).glassTintRgba = 0;

    macOSWindow_writeTitleBuf(win, title);
    atomic_store((_Atomic bool*) macOSWindow_shouldCloseAtom(win), false);
    atomic_store((_Atomic bool*) macOSWindow_inputEnabledAtom(win), true);
    atomic_store((_Atomic bool*) macOSWindow_occludedAtom(win), false);
    atomic_store((_Atomic bool*) macOSWindow_eventFocusedAtom(win), false);
    atomic_store((_Atomic bool*) macOSWindow_eventMinimizedAtom(win), false);
    atomic_store((_Atomic bool*) macOSWindow_eventFullscreenAtom(win), false);
    atomic_store((_Atomic bool*) macOSWindow_fullscreenTransitionAtom(win), false);
    atomic_store((_Atomic u32*) macOSWindow_handoffAtom(win), 0);
}

static fn macOSWindow_attachPlatform(MacOSWindow win, Window window)
{
    if(!win.pointer || win.pointer == FREED || !window.pointer || window.pointer == FREED)
        return;

    (discard) macOSWindow_cocoaRefreshDisplayMetrics(win);
    macOSWindow_cocoaEventAttach(win);
    macOSWindow_cocoaEffectAttach(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;CONSTRUCTOR
MacOSWindow macOSWindow_0()
{
    return macOSWindow_3("vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);
}

;;CONSTRUCTOR
MacOSWindow macOSWindow_1(Window window)
{
    MacOSWindow empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    MemoryArena *arena = DumbWindow_arena();
    if(!arena)
        return empty;

    MacOSWindowData *data = (MacOSWindowData*) Memory_alloc(TYPE_BYTE_ARRAY, arena, sizeof(MacOSWindowData));
    if(!data)
        return empty;

    MacOSWindow win;
    win.id = TYPE_BYTE_ARRAY;
    win.pointer = data;

    macOSWindow_initDefaults(win, window, false, "vex", DEFAULT_WIDTH_PX, DEFAULT_HEIGHT_PX);
    macOSWindow_attachPlatform(win, window);

    return win;
}

;;CONSTRUCTOR
MacOSWindow macOSWindow_3(string title, i32 widthPx, i32 heightPx)
{
    MacOSWindow empty;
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

    MacOSWindowData *data = (MacOSWindowData*) Memory_alloc(TYPE_BYTE_ARRAY, arena, sizeof(MacOSWindowData));
    if(!data)
    {
        Window_destroy(&raw);
        return empty;
    }

    MacOSWindow win;
    win.id = TYPE_BYTE_ARRAY;
    win.pointer = data;

    macOSWindow_initDefaults(win, raw, true, resolved, w, h);
    macOSWindow_attachPlatform(win, raw);

    return win;
}

;;DECONSTRUCT
fn macOSWindow_destroy(MacOSWindow *win)
{
    if(!win)
        return;

    MacOSWindow w = *win;
    if(!w.pointer || w.pointer == FREED)
        return;

    macOSWindow_cocoaDetachCursorLock(w);
    macOSWindow_cocoaEffectDetach(w);
    macOSWindow_cocoaEventDetach(w);

    if(macOSWindow_ownsWindow(w))
    {
        Window raw = macOSWindow_window(w);
        if(raw.pointer && raw.pointer != FREED)
            Window_destroy(&raw);
    }

    Object_free(*win);
}

;;GETTER
Window macOSWindow_window(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
    {
        Window empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*x).window;
}

any macOSWindow_nativeHandle(MacOSWindow win)
{
    Window raw = macOSWindow_window(win);
    if(!raw.pointer || raw.pointer == FREED)
        return nullptr;

    return Window_nativeHandle(raw);
}

;;GETTER
u32 macOSWindow_windowId(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).windowId;
}

;;GETTER
bool macOSWindow_ownsWindow(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).ownsWindow;
}

fn macOSWindow_setTitle(MacOSWindow win, string title)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_writeTitleBuf(win, title);
    macOSWindow_cocoaApplyTitle(win);
}

;;GETTER
string macOSWindow_title(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return "";

    return (*x).title;
}

;;SETTER
fn macOSWindow_storeSizePx(MacOSWindow win, i32 widthPx, i32 heightPx)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(widthPx > 0)
        (*x).widthPx = widthPx;

    if(heightPx > 0)
        (*x).heightPx = heightPx;
}

fn macOSWindow_setSizePx(MacOSWindow win, i32 widthPx, i32 heightPx)
{
    if(!win.pointer || win.pointer == FREED || widthPx <= 0 || heightPx <= 0)
        return;

    macOSWindow_storeSizePx(win, widthPx, heightPx);
    macOSWindow_cocoaApplySizePx(win);
}

;;GETTER
i32 macOSWindow_widthPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).widthPx;
}

;;GETTER
i32 macOSWindow_heightPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).heightPx;
}

;;SETTER
static fn macOSWindow_storeMinSizePx(MacOSWindow win, i32 widthPx, i32 heightPx)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).minWidthPx = widthPx > 0 ? widthPx : 0;
    (*x).minHeightPx = heightPx > 0 ? heightPx : 0;
}

fn macOSWindow_setMinSizePx(MacOSWindow win, i32 widthPx, i32 heightPx)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeMinSizePx(win, widthPx, heightPx);
    macOSWindow_cocoaApplyMinSizePx(win);
}

;;GETTER
i32 macOSWindow_minWidthPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).minWidthPx;
}

;;GETTER
i32 macOSWindow_minHeightPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).minHeightPx;
}

;;SETTER
static fn macOSWindow_storeMaxSizePx(MacOSWindow win, i32 widthPx, i32 heightPx)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).maxWidthPx = widthPx > 0 ? widthPx : 0;
    (*x).maxHeightPx = heightPx > 0 ? heightPx : 0;
}

fn macOSWindow_setMaxSizePx(MacOSWindow win, i32 widthPx, i32 heightPx)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeMaxSizePx(win, widthPx, heightPx);
    macOSWindow_cocoaApplyMaxSizePx(win);
}

;;GETTER
i32 macOSWindow_maxWidthPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).maxWidthPx;
}

;;GETTER
i32 macOSWindow_maxHeightPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).maxHeightPx;
}

;;SETTER
fn macOSWindow_storeOrigin(MacOSWindow win, i32 xPx, i32 yPx)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).originX = xPx;
    (*x).originY = yPx;
}

fn macOSWindow_setOrigin(MacOSWindow win, i32 xPx, i32 yPx)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeOrigin(win, xPx, yPx);
    macOSWindow_cocoaApplyOrigin(win);
}

;;GETTER
i32 macOSWindow_originX(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).originX;
}

;;GETTER
i32 macOSWindow_originY(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).originY;
}

;;SETTER
static fn macOSWindow_storeVisible(MacOSWindow win, bool visible)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).visible = visible;
}

fn macOSWindow_setVisible(MacOSWindow win, bool visible)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeVisible(win, visible);
    macOSWindow_cocoaApplyVisible(win);

    if(visible)
        macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
bool macOSWindow_isVisible(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).visible;
}

fn macOSWindow_focus(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_cocoaFocus(win);
}

bool macOSWindow_isFocused(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return false;

    return macOSWindow_cocoaIsFocused(win);
}

;;SETTER
fn macOSWindow_setAcceptsKey(MacOSWindow win, bool acceptsKey)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).acceptsKey = acceptsKey;
}

;;GETTER
bool macOSWindow_acceptsKey(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).acceptsKey;
}

;;SETTER
static fn macOSWindow_storeDecoration(MacOSWindow win, WindowDecoration mode)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).decoration = mode;
}

fn macOSWindow_setDecoration(MacOSWindow win, WindowDecoration mode)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    if(mode != WINDOW_DECORATION_STANDARD
        && mode != WINDOW_DECORATION_BORDERLESS
        && mode != WINDOW_DECORATION_NAKED)
        return;

    macOSWindow_storeDecoration(win, mode);
    macOSWindow_cocoaApplyDecoration(win);
    macOSWindow_cocoaEffectSync(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
WindowDecoration macOSWindow_decoration(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WINDOW_DECORATION_STANDARD;

    return (*x).decoration;
}

;;SETTER
static fn macOSWindow_storeResizable(MacOSWindow win, bool resizable)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).resizable = resizable;
}

fn macOSWindow_setResizable(MacOSWindow win, bool resizable)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeResizable(win, resizable);
    macOSWindow_cocoaApplyResizable(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
bool macOSWindow_isResizable(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).resizable;
}

;;SETTER
static fn macOSWindow_storeOpacity(MacOSWindow win, f32 opacity)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).opacity = opacity;
}

fn macOSWindow_setOpacity(MacOSWindow win, f32 opacity)
{
    if(!win.pointer || win.pointer == FREED || isnan(opacity) || isinf(opacity))
        return;

    f32 clamped = opacity;
    if(clamped < 0.0f)
        clamped = 0.0f;

    if(clamped > 1.0f)
        clamped = 1.0f;

    macOSWindow_storeOpacity(win, clamped);
    macOSWindow_cocoaApplyOpacity(win);
}

;;GETTER
f32 macOSWindow_opacity(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).opacity;
}

;;SETTER
static fn macOSWindow_storeOpaque(MacOSWindow win, bool opaque)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).opaque = opaque;
}

fn macOSWindow_setOpaque(MacOSWindow win, bool opaque)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeOpaque(win, opaque);
    macOSWindow_cocoaApplyOpaque(win);
}

;;GETTER
bool macOSWindow_isOpaque(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return true;

    return (*x).opaque;
}

;;SETTER
static fn macOSWindow_storeShadow(MacOSWindow win, bool shadow)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).shadow = shadow;
}

fn macOSWindow_setShadow(MacOSWindow win, bool shadow)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeShadow(win, shadow);
    macOSWindow_cocoaApplyShadow(win);
}

;;GETTER
bool macOSWindow_hasShadow(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).shadow;
}

;;SETTER
static fn macOSWindow_storeAlwaysOnTop(MacOSWindow win, bool onTop)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).alwaysOnTop = onTop;
}

fn macOSWindow_setAlwaysOnTop(MacOSWindow win, bool onTop)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeAlwaysOnTop(win, onTop);
    macOSWindow_cocoaApplyAlwaysOnTop(win);
}

;;GETTER
bool macOSWindow_isAlwaysOnTop(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).alwaysOnTop;
}

;;SETTER
static fn macOSWindow_storeMovableByBackground(MacOSWindow win, bool movable)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).movableByBackground = movable;
}

fn macOSWindow_setMovableByBackground(MacOSWindow win, bool movable)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeMovableByBackground(win, movable);
    macOSWindow_cocoaApplyMovableByBackground(win);
}

;;GETTER
bool macOSWindow_isMovableByBackground(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).movableByBackground;
}

;;SETTER
static fn macOSWindow_storeClickThrough(MacOSWindow win, bool clickThrough)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).clickThrough = clickThrough;
}

fn macOSWindow_setClickThrough(MacOSWindow win, bool clickThrough)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeClickThrough(win, clickThrough);
    macOSWindow_cocoaApplyClickThrough(win);
}

;;GETTER
bool macOSWindow_isClickThrough(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).clickThrough;
}

;;SETTER
static fn macOSWindow_storeSharingAllowed(MacOSWindow win, bool allowed)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).sharingAllowed = allowed;
}

fn macOSWindow_setSharingAllowed(MacOSWindow win, bool allowed)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeSharingAllowed(win, allowed);
    macOSWindow_cocoaApplySharingAllowed(win);
}

;;GETTER
bool macOSWindow_isSharingAllowed(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return true;

    return (*x).sharingAllowed;
}

;;SETTER
fn macOSWindow_storeFullscreen(MacOSWindow win, bool fullscreen)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).fullscreen = fullscreen;
    atomic_store((_Atomic bool*) macOSWindow_eventFullscreenAtom(win), fullscreen);
}

fn macOSWindow_setFullscreen(MacOSWindow win, bool fullscreen)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreen(win, fullscreen);
    macOSWindow_cocoaApplyFullscreen(win, fullscreen);
}

fn macOSWindow_toggleFullscreen(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_cocoaToggleFullscreen(win);
}

bool macOSWindow_isFullscreen(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return false;

    if(macOSWindow_nativeHandle(win))
        return macOSWindow_cocoaIsFullscreen(win);

    return macOSWindow_isEventFullscreen(win);
}

;;SETTER
fn macOSWindow_storeMinimized(MacOSWindow win, bool minimized)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).minimized = minimized;
    atomic_store((_Atomic bool*) macOSWindow_eventMinimizedAtom(win), minimized);
}

fn macOSWindow_minimize(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeMinimized(win, true);
    macOSWindow_cocoaMinimize(win);
}

fn macOSWindow_restore(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeMinimized(win, false);
    macOSWindow_cocoaRestore(win);
}

bool macOSWindow_isMinimized(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return false;

    if(macOSWindow_nativeHandle(win))
        return macOSWindow_cocoaIsMinimized(win);

    return macOSWindow_isEventMinimized(win);
}

fn macOSWindow_attachChild(MacOSWindow parent, MacOSWindow child)
{
    if(!parent.pointer || parent.pointer == FREED || !child.pointer || child.pointer == FREED || parent.pointer == child.pointer)
        return;

    macOSWindow_cocoaAttachChild(parent, child);
}

fn macOSWindow_detachChild(MacOSWindow parent, MacOSWindow child)
{
    if(!parent.pointer || parent.pointer == FREED || !child.pointer || child.pointer == FREED || parent.pointer == child.pointer)
        return;

    macOSWindow_cocoaDetachChild(parent, child);
}

;;SETTER
static fn macOSWindow_storeCursorType(MacOSWindow win, WindowCursorType type)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).cursorType = type;
}

fn macOSWindow_setCursorType(MacOSWindow win, WindowCursorType type)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    if((u32) type > (u32) WINDOW_CURSOR_HIDDEN)
        return;

    macOSWindow_storeCursorType(win, type);
    macOSWindow_cocoaApplyCursorType(win);
}

;;GETTER
WindowCursorType macOSWindow_cursorType(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WINDOW_CURSOR_DEFAULT;

    return (*x).cursorType;
}

;;SETTER
static fn macOSWindow_storeCursorLocked(MacOSWindow win, bool locked)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).cursorLocked = locked;
}

fn macOSWindow_setCursorLocked(MacOSWindow win, bool locked)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeCursorLocked(win, locked);
    macOSWindow_cocoaApplyCursorLocked(win);
}

;;GETTER
bool macOSWindow_isCursorLocked(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).cursorLocked;
}

;;SETTER
fn macOSWindow_setDisplayMetrics(MacOSWindow win, f32 scale, f32 refreshHz)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(!isnan(scale) && !isinf(scale) && scale > 0.0f)
        (*x).displayScale = scale;

    if(!isnan(refreshHz) && !isinf(refreshHz) && refreshHz > 0.0f)
        (*x).refreshHz = refreshHz;
}

fn macOSWindow_refreshDisplayMetrics(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    if(macOSWindow_cocoaRefreshDisplayMetrics(win))
    {
        WindowDisplayMetrics snap = macOSWindow_displayMetrics(win);
        macOSWindow_fireScaleChanged(win, &snap);
    }
}

;;SETTER
bool macOSWindow_setDisplayMetricsSnapshot(MacOSWindow win, const WindowDisplayMetrics *metrics)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED || !metrics)
        return false;

    if(!WindowDisplayMetrics_validate(metrics))
        return false;

    WindowDisplayMetrics prev = macOSWindow_displayMetrics(win);
    bool changed = !WindowDisplayMetrics_equals(&prev, metrics);
    (*x).displayMetrics = *metrics;
    (*x).displayScale = WindowDisplayMetrics_osScale(metrics);
    (*x).physicalScale = WindowDisplayMetrics_glassScale(metrics);
    (*x).refreshHz = WindowDisplayMetrics_refreshHz(metrics);
    return changed;
}

;;GETTER
WindowDisplayMetrics macOSWindow_displayMetrics(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return WindowDisplayMetrics();

    return (*x).displayMetrics;
}

;;GETTER
f32 macOSWindow_displayScale(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).displayScale;
}

;;SETTER
fn macOSWindow_setPhysicalScale(MacOSWindow win, f32 physicalScale)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(!isnan(physicalScale) && !isinf(physicalScale) && physicalScale > 0.0f)
        (*x).physicalScale = physicalScale;
}

;;GETTER
f32 macOSWindow_physicalScale(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1.0f;

    return (*x).physicalScale;
}

;;GETTER
f32 macOSWindow_refreshHz(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 60.0f;

    return (*x).refreshHz;
}

;;SETTER
fn macOSWindow_setScreenMaxPx(MacOSWindow win, u32 maxW, u32 maxH)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    if(maxW > 0)
        (*x).screenMaxWidthPx = maxW;

    if(maxH > 0)
        (*x).screenMaxHeightPx = maxH;
}

;;GETTER
u32 macOSWindow_screenMaxWidthPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1920;

    return (*x).screenMaxWidthPx;
}

;;GETTER
u32 macOSWindow_screenMaxHeightPx(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 1080;

    return (*x).screenMaxHeightPx;
}

;;SETTER
static fn macOSWindow_storeTrafficLightEnabled(MacOSWindow win, u32 idx, bool enabled)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED || idx >= TRAFFIC_LIGHT_COUNT)
        return;

    (*x).trafficLightEnabled[idx] = enabled;
}

fn macOSWindow_setTrafficLightEnabled(MacOSWindow win, MacOSTrafficLight light, bool enabled)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 idx = (u32) light;
    if(idx >= TRAFFIC_LIGHT_COUNT)
        return;

    macOSWindow_storeTrafficLightEnabled(win, idx, enabled);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
bool macOSWindow_isTrafficLightEnabled(MacOSWindow win, MacOSTrafficLight light)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    u32 idx = (u32) light;
    if(idx >= TRAFFIC_LIGHT_COUNT)
        return false;

    return (*x).trafficLightEnabled[idx];
}

;;SETTER
static fn macOSWindow_storeTrafficLightVisible(MacOSWindow win, u32 idx, bool visible)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED || idx >= TRAFFIC_LIGHT_COUNT)
        return;

    (*x).trafficLightVisible[idx] = visible;
}

fn macOSWindow_setTrafficLightVisible(MacOSWindow win, MacOSTrafficLight light, bool visible)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 idx = (u32) light;
    if(idx >= TRAFFIC_LIGHT_COUNT)
        return;

    macOSWindow_storeTrafficLightVisible(win, idx, visible);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
bool macOSWindow_isTrafficLightVisible(MacOSWindow win, MacOSTrafficLight light)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    u32 idx = (u32) light;
    if(idx >= TRAFFIC_LIGHT_COUNT)
        return false;

    return (*x).trafficLightVisible[idx];
}

;;SETTER
static fn macOSWindow_storeTrafficLightOrder(MacOSWindow win, u32 s0, u32 s1, u32 s2)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).trafficLightOrder[0] = s0;
    (*x).trafficLightOrder[1] = s1;
    (*x).trafficLightOrder[2] = s2;
}

fn macOSWindow_setTrafficLightOrder(MacOSWindow win, MacOSTrafficLight first,
                                    MacOSTrafficLight second, MacOSTrafficLight third)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 a = (u32) first;
    u32 b = (u32) second;
    u32 c = (u32) third;

    if(a >= TRAFFIC_LIGHT_COUNT || b >= TRAFFIC_LIGHT_COUNT || c >= TRAFFIC_LIGHT_COUNT)
        return;

    if(a == b || a == c || b == c)
        return;

    macOSWindow_storeTrafficLightOrder(win, a, b, c);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
u32 macOSWindow_trafficLightAtSlot(MacOSWindow win, u32 slot)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED || slot >= TRAFFIC_LIGHT_COUNT)
        return 0;

    return (*x).trafficLightOrder[slot];
}

fn macOSWindow_setTrafficLightIndex(MacOSWindow win, MacOSTrafficLight light, u32 slotIndex)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 target = (u32) light;
    if(target >= TRAFFIC_LIGHT_COUNT || slotIndex >= TRAFFIC_LIGHT_COUNT)
        return;

    u32 order[3];
    order[0] = macOSWindow_trafficLightAtSlot(win, 0);
    order[1] = macOSWindow_trafficLightAtSlot(win, 1);
    order[2] = macOSWindow_trafficLightAtSlot(win, 2);

    u32 curSlot = 0;
    for(u32 i = 0; i < TRAFFIC_LIGHT_COUNT; i++)
    {
        if(order[i] == target)
        {
            curSlot = i;
            break;
        }
    }

    if(curSlot == slotIndex)
        return;

    u32 displaced = order[slotIndex];
    order[slotIndex] = target;
    order[curSlot] = displaced;

    macOSWindow_storeTrafficLightOrder(win, order[0], order[1], order[2]);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

u32 macOSWindow_trafficLightIndex(MacOSWindow win, MacOSTrafficLight light)
{
    if(!win.pointer || win.pointer == FREED)
        return 0;

    u32 target = (u32) light;
    if(target >= TRAFFIC_LIGHT_COUNT)
        return 0;

    for(u32 i = 0; i < TRAFFIC_LIGHT_COUNT; i++)
    {
        if(macOSWindow_trafficLightAtSlot(win, i) == target)
            return i;
    }

    return 0;
}

;;SETTER
static fn macOSWindow_storeTrafficLightPosition(MacOSWindow win, f32 x, f32 y, bool custom)
{
    MacOSWindowData *d = win.pointer;
    if(!d || d == FREED)
        return;

    (*d).trafficLightHasCustomOrigin = custom;
    (*d).trafficLightOriginX = x;
    (*d).trafficLightOriginY = y;
}

fn macOSWindow_setTrafficLightPosition(MacOSWindow win, f32 x, f32 y)
{
    if(!win.pointer || win.pointer == FREED || isnan(x) || isinf(x) || isnan(y) || isinf(y))
        return;

    macOSWindow_storeTrafficLightPosition(win, x, y, true);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

;;GETTER
static f32 macOSWindow_trafficLightOriginX(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0.0f;

    return (*x).trafficLightOriginX;
}

;;GETTER
static f32 macOSWindow_trafficLightOriginY(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0.0f;

    return (*x).trafficLightOriginY;
}

fn macOSWindow_trafficLightPosition(MacOSWindow win, f32 *outX, f32 *outY)
{
    if(outX)
        *outX = macOSWindow_trafficLightOriginX(win);

    if(outY)
        *outY = macOSWindow_trafficLightOriginY(win);
}

;;GETTER
bool macOSWindow_trafficLightHasCustomOrigin(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).trafficLightHasCustomOrigin;
}

;;GETTER
bool macOSWindow_trafficLightHasBaseline(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).trafficLightHasBaseline;
}

;;GETTER
f32 macOSWindow_trafficLightDefaultOriginX(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0.0f;

    return (*x).trafficLightDefaultOriginX;
}

;;GETTER
f32 macOSWindow_trafficLightDefaultOriginY(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0.0f;

    return (*x).trafficLightDefaultOriginY;
}

;;GETTER
f32 macOSWindow_trafficLightDefaultStride(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 20.0f;

    return (*x).trafficLightDefaultStride;
}

;;SETTER
fn macOSWindow_setTrafficLightBaseline(MacOSWindow win, f32 x, f32 y, f32 stride)
{
    MacOSWindowData *d = win.pointer;
    if(!d || d == FREED)
        return;

    (*d).trafficLightHasBaseline = true;
    (*d).trafficLightDefaultOriginX = x;
    (*d).trafficLightDefaultOriginY = y;
    (*d).trafficLightDefaultStride = stride > 1.0f ? stride : 20.0f;
}

fn macOSWindow_resetTrafficLights(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeTrafficLightEnabled(win, 0, true);
    macOSWindow_storeTrafficLightEnabled(win, 1, true);
    macOSWindow_storeTrafficLightEnabled(win, 2, true);
    macOSWindow_storeTrafficLightVisible(win, 0, true);
    macOSWindow_storeTrafficLightVisible(win, 1, true);
    macOSWindow_storeTrafficLightVisible(win, 2, true);
    macOSWindow_storeTrafficLightOrder(win, MACOS_TRAFFIC_LIGHT_CLOSE,
                                       MACOS_TRAFFIC_LIGHT_MINIMIZE,
                                       MACOS_TRAFFIC_LIGHT_ZOOM);
    macOSWindow_storeTrafficLightPosition(win, 0.0f, 0.0f, false);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

fn macOSWindow_refreshTrafficLights(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_cocoaRefreshTrafficLights(win);
}

bool macOSWindow_hasLiquidGlass()
{
    return macOSWindow_cocoaHasLiquidGlass();
}

;;SETTER
static fn macOSWindow_storeBackdrop(MacOSWindow win, MacOSBackdropMode mode)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).backdrop = mode;
}

fn macOSWindow_setBackdrop(MacOSWindow win, MacOSBackdropMode mode)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    if((u32) mode > (u32) MACOS_BACKDROP_LIQUID_GLASS)
        return;

    macOSWindow_storeBackdrop(win, mode);
    macOSWindow_cocoaEffectSync(win);
}

;;GETTER
MacOSBackdropMode macOSWindow_backdrop(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return MACOS_BACKDROP_OPAQUE;

    return (*x).backdrop;
}

;;SETTER
static fn macOSWindow_storeBlurMaterial(MacOSWindow win, MacOSBlurMaterial material)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).blurMaterial = material;
}

fn macOSWindow_setBlurMaterial(MacOSWindow win, MacOSBlurMaterial material)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    if((u32) material > (u32) MACOS_BLUR_MATERIAL_POPOVER)
        return;

    macOSWindow_storeBlurMaterial(win, material);
    macOSWindow_cocoaEffectSync(win);
}

;;GETTER
MacOSBlurMaterial macOSWindow_blurMaterial(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return MACOS_BLUR_MATERIAL_HUD;

    return (*x).blurMaterial;
}

;;SETTER
static fn macOSWindow_storeBlurRadius(MacOSWindow win, f32 radius)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).blurRadius = radius;
}

fn macOSWindow_setBlurRadius(MacOSWindow win, f32 radius)
{
    if(!win.pointer || win.pointer == FREED || isnan(radius) || isinf(radius) || radius < 0.0f)
        return;

    macOSWindow_storeBlurRadius(win, radius);
    macOSWindow_cocoaEffectSync(win);
}

;;GETTER
f32 macOSWindow_blurRadius(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0.0f;

    return (*x).blurRadius;
}

;;SETTER
static fn macOSWindow_storeGlassStyle(MacOSWindow win, MacOSGlassStyle style)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).glassStyle = style;
}

fn macOSWindow_setGlassStyle(MacOSWindow win, MacOSGlassStyle style)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    if((u32) style > (u32) MACOS_GLASS_STYLE_CLEAR)
        return;

    macOSWindow_storeGlassStyle(win, style);
    macOSWindow_cocoaEffectSync(win);
}

;;GETTER
MacOSGlassStyle macOSWindow_glassStyle(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return MACOS_GLASS_STYLE_REGULAR;

    return (*x).glassStyle;
}

;;SETTER
static fn macOSWindow_storeGlassCornerRadius(MacOSWindow win, f32 radius)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).glassCornerRadius = radius;
}

fn macOSWindow_setGlassCornerRadius(MacOSWindow win, f32 radius)
{
    if(!win.pointer || win.pointer == FREED || isnan(radius) || isinf(radius) || radius < 0.0f)
        return;

    macOSWindow_storeGlassCornerRadius(win, radius);
    macOSWindow_cocoaEffectSync(win);
}

;;GETTER
f32 macOSWindow_glassCornerRadius(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0.0f;

    return (*x).glassCornerRadius;
}

;;SETTER
static fn macOSWindow_storeGlassTint(MacOSWindow win, u32 rgba)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).glassTintRgba = rgba;
}

fn macOSWindow_setGlassTint(MacOSWindow win, u32 rgba)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeGlassTint(win, rgba);
    macOSWindow_cocoaEffectSync(win);
}

;;GETTER
u32 macOSWindow_glassTint(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return (*x).glassTintRgba;
}

;;GETTER
any macOSWindow_effectBridge(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).effectBridge;
}

;;SETTER
fn macOSWindow_setEffectBridge(MacOSWindow win, any bridge)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).effectBridge = bridge;
}

;;SETTER
fn macOSWindow_setSurfaceHandles(MacOSWindow win, any view, any layer)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).surfaceView = view;
    (*x).surfaceLayer = layer;
}

;;GETTER
any macOSWindow_surfaceLayer(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).surfaceLayer;
}

;;GETTER
any macOSWindow_surfaceView(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).surfaceView;
}

fn macOSWindow_updateSurfaceLayer(MacOSWindow win, any iosurface,
                                  u32 widthPx, u32 heightPx, f32 scale)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_cocoaUpdateSurfaceLayer(win, iosurface, widthPx, heightPx, scale);
}

;;GETTER
any macOSWindow_eventBridge(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).eventBridge;
}

;;SETTER
fn macOSWindow_setEventBridge(MacOSWindow win, any bridge)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).eventBridge = bridge;
}

;;GETTER
any macOSWindow_contentView(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return nullptr;

    return (*x).contentView;
}

;;SETTER
fn macOSWindow_setContentView(MacOSWindow win, any view)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).contentView = view;
}

;;SETTER
fn macOSWindow_setCallbacks(MacOSWindow win, const WindowEventCallbacks *callbacks)
{
    MacOSWindowData *x = win.pointer;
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
static WindowEventCallbacks macOSWindow_callbacksCopy(MacOSWindow win)
{
    WindowEventCallbacks empty;
    memset(&empty, 0, sizeof(WindowEventCallbacks));

    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return empty;

    return (*x).callbacks;
}

bool macOSWindow_waitEvents()
{
    return macOSWindow_cocoaWaitEvents();
}

bool macOSWindow_pump(u64 timeoutNs)
{
    return macOSWindow_cocoaPump(timeoutNs);
}

bool macOSWindow_pumpStep()
{
    return macOSWindow_cocoaPumpStep();
}

fn macOSWindow_wake()
{
    macOSWindow_cocoaWake();
}

;;SETTER
static fn macOSWindow_storeVsyncActive(MacOSWindow win, bool active)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).vsyncActive = active;
}

bool macOSWindow_setVsyncActive(MacOSWindow win, bool active)
{
    if(!win.pointer || win.pointer == FREED)
        return false;

    bool live = macOSWindow_cocoaSetVsyncActive(win, active);
    macOSWindow_storeVsyncActive(win, live);
    return live;
}

;;GETTER
bool macOSWindow_isVsyncActive(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return (*x).vsyncActive;
}

;;GETTER
bool macOSWindow_shouldClose(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).shouldClose);
}

fn macOSWindow_setShouldClose(MacOSWindow win, bool shouldClose)
{
    _Atomic bool *atom = (_Atomic bool*) macOSWindow_shouldCloseAtom(win);
    if(!atom)
        return;

    atomic_store(atom, shouldClose);
}

fn macOSWindow_setInputEnabled(MacOSWindow win, bool enabled)
{
    _Atomic bool *atom = (_Atomic bool*) macOSWindow_inputEnabledAtom(win);
    if(!atom)
        return;

    atomic_store(atom, enabled);
}

;;GETTER
bool macOSWindow_isInputEnabled(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).inputEnabled);
}

static u32 macOSWindow_incHandoffDepth(MacOSWindow win)
{
    _Atomic u32 *atom = (_Atomic u32*) macOSWindow_handoffAtom(win);
    if(!atom)
        return 0;

    return atomic_fetch_add(atom, 1);
}

static u32 macOSWindow_decHandoffDepth(MacOSWindow win)
{
    _Atomic u32 *atom = (_Atomic u32*) macOSWindow_handoffAtom(win);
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
static u32 macOSWindow_handoffDepthValue(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0;

    return atomic_load(&(*x).handoffDepth);
}

fn macOSWindow_beginHandoff(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 prev = macOSWindow_incHandoffDepth(win);
    if(prev == 0)
    {
        WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, true);
    }
}

fn macOSWindow_endHandoff(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 prev = macOSWindow_decHandoffDepth(win);
    if(prev == 1)
    {
        WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
        if(cb.onLiveResizeChanged)
            cb.onLiveResizeChanged(cb.userdata, false);
    }
}

bool macOSWindow_isInLiveResize(MacOSWindow win)
{
    return macOSWindow_handoffDepthValue(win) > 0;
}

fn macOSWindow_storeOccluded(MacOSWindow win, bool occluded)
{
    _Atomic bool *atom = (_Atomic bool*) macOSWindow_occludedAtom(win);
    if(!atom)
        return;

    atomic_store(atom, occluded);
}

;;GETTER
bool macOSWindow_isOccluded(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).occluded);
}

fn macOSWindow_storeEventFocused(MacOSWindow win, bool focused)
{
    _Atomic bool *atom = (_Atomic bool*) macOSWindow_eventFocusedAtom(win);
    if(!atom)
        return;

    atomic_store(atom, focused);
}

;;GETTER
bool macOSWindow_isEventFocused(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).eventFocused);
}

;;GETTER
bool macOSWindow_isEventMinimized(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).eventMinimized);
}

;;GETTER
bool macOSWindow_isEventFullscreen(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).eventFullscreen);
}

fn macOSWindow_storeFullscreenTransition(MacOSWindow win, bool inTransition)
{
    _Atomic bool *atom = (_Atomic bool*) macOSWindow_fullscreenTransitionAtom(win);
    if(!atom)
        return;

    atomic_store(atom, inTransition);
}

;;GETTER
bool macOSWindow_isInFullscreenTransition(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return false;

    return atomic_load(&(*x).fullscreenTransition);
}

bool macOSWindow_fireCloseRequested(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return true;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onCloseRequested)
    {
        bool allow = cb.onCloseRequested(cb.userdata);
        if(!allow)
            return false;
    }

    macOSWindow_setShouldClose(win, true);

    return true;
}

fn macOSWindow_fireClosed(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_setShouldClose(win, true);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onClosed)
        cb.onClosed(cb.userdata);
}

fn macOSWindow_fireResize(MacOSWindow win, u32 widthPx, u32 heightPx, f32 displayScale)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeSizePx(win, (i32) widthPx, (i32) heightPx);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onResize)
        cb.onResize(cb.userdata, widthPx, heightPx, displayScale);
}

;;GETTER
u64 macOSWindow_lastResizePaintNs(MacOSWindow win)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return 0ULL;

    return (*x).lastResizePaintNs;
}

;;SETTER
fn macOSWindow_setLastResizePaintNs(MacOSWindow win, u64 ns)
{
    MacOSWindowData *x = win.pointer;
    if(!x || x == FREED)
        return;

    (*x).lastResizePaintNs = ns;
}

fn macOSWindow_fireResizePaint(MacOSWindow win, u32 widthPx, u32 heightPx, f32 displayScale)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_setLastResizePaintNs(win, NanoTime_now());
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onResizePaint)
        cb.onResizePaint(cb.userdata, widthPx, heightPx, displayScale);
}

fn macOSWindow_fireLiveResizeTick(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onLiveResizeTick)
        cb.onLiveResizeTick(cb.userdata);
}

fn macOSWindow_fireVsyncTick(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onVsyncTick)
        cb.onVsyncTick(cb.userdata);
}

fn macOSWindow_fireMove(MacOSWindow win, i32 x, i32 y)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeOrigin(win, x, y);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onMove)
        cb.onMove(cb.userdata, x, y);
}

fn macOSWindow_fireFocusChanged(MacOSWindow win, bool focused)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeEventFocused(win, focused);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onFocusChanged)
        cb.onFocusChanged(cb.userdata, focused);
}

fn macOSWindow_fireOcclusionChanged(MacOSWindow win, bool visible)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeOccluded(win, !visible);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onOcclusionChanged)
        cb.onOcclusionChanged(cb.userdata, visible);
}

fn macOSWindow_fireMinimizedChanged(MacOSWindow win, bool minimized)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeMinimized(win, minimized);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onMinimizedChanged)
        cb.onMinimizedChanged(cb.userdata, minimized);
}

fn macOSWindow_fireFullscreenChanged(MacOSWindow win, bool fullscreen)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreen(win, fullscreen);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onFullscreenChanged)
        cb.onFullscreenChanged(cb.userdata, fullscreen);
}

fn macOSWindow_fireScreenChanged(MacOSWindow win, f32 displayScale, f32 refreshHz)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_setDisplayMetrics(win, displayScale, refreshHz);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onScreenChanged)
        cb.onScreenChanged(cb.userdata, displayScale, refreshHz);
}

fn macOSWindow_fireScaleChanged(MacOSWindow win, const WindowDisplayMetrics *metrics)
{
    if(!win.pointer || win.pointer == FREED || !metrics)
        return;

    if(!WindowDisplayMetrics_validate(metrics))
        return;

    (discard) macOSWindow_setDisplayMetricsSnapshot(win, metrics);
    WindowDisplayMetrics snap = macOSWindow_displayMetrics(win);
    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onScaleChanged)
        cb.onScaleChanged(cb.userdata, &snap);
}

fn macOSWindow_firePointer(MacOSWindow win, f32 xPx, f32 yPx, u32 buttonMask)
{
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onPointer)
        cb.onPointer(cb.userdata, xPx, yPx, buttonMask);
}

fn macOSWindow_fireMouseButton(MacOSWindow win, i32 button, bool down,
                               f32 xPx, f32 yPx, u32 modifiers)
{
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onMouseButton)
        cb.onMouseButton(cb.userdata, button, down, xPx, yPx, modifiers);
}

fn macOSWindow_fireScroll(MacOSWindow win, f32 xPx, f32 yPx,
                          f32 dxPx, f32 dyPx, u32 modifiers)
{
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onScroll)
        cb.onScroll(cb.userdata, xPx, yPx, dxPx, dyPx, modifiers);
}

fn macOSWindow_fireZoom(MacOSWindow win, f32 magnification)
{
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onZoom)
        cb.onZoom(cb.userdata, magnification);
}

fn macOSWindow_fireKey(MacOSWindow win, i32 keyCode, u32 modifiers, bool down, bool isRepeat)
{
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onKey)
        cb.onKey(cb.userdata, keyCode, modifiers, down, isRepeat);
}

fn macOSWindow_fireText(MacOSWindow win, string utf8Text)
{
    if(!win.pointer || win.pointer == FREED || !utf8Text || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onText)
        cb.onText(cb.userdata, utf8Text);
}

fn macOSWindow_fireTouch(MacOSWindow win, u64 touchId, u32 phase, f32 xPx, f32 yPx)
{
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    WindowEventCallbacks cb = macOSWindow_callbacksCopy(win);
    if(cb.onTouch)
        cb.onTouch(cb.userdata, touchId, phase, xPx, yPx);
}

#if !defined(VEX_PLATFORM_APPLE)

fn macOSWindow_cocoaApplyTitle(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplySizePx(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyMinSizePx(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyMaxSizePx(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyOrigin(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyVisible(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaFocus(MacOSWindow win)
{
    (discard) win;
}

bool macOSWindow_cocoaIsFocused(MacOSWindow win)
{
    return macOSWindow_isEventFocused(win);
}

fn macOSWindow_cocoaApplyDecoration(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyResizable(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyOpacity(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyOpaque(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyShadow(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyAlwaysOnTop(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyMovableByBackground(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyClickThrough(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplySharingAllowed(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyFullscreen(MacOSWindow win, bool fullscreen)
{
    (discard) win;
    (discard) fullscreen;
}

fn macOSWindow_cocoaToggleFullscreen(MacOSWindow win)
{
    (discard) win;
}

bool macOSWindow_cocoaIsFullscreen(MacOSWindow win)
{
    return macOSWindow_isEventFullscreen(win);
}

fn macOSWindow_cocoaMinimize(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaRestore(MacOSWindow win)
{
    (discard) win;
}

bool macOSWindow_cocoaIsMinimized(MacOSWindow win)
{
    return macOSWindow_isEventMinimized(win);
}

fn macOSWindow_cocoaAttachChild(MacOSWindow parent, MacOSWindow child)
{
    (discard) parent;
    (discard) child;
}

fn macOSWindow_cocoaDetachChild(MacOSWindow parent, MacOSWindow child)
{
    (discard) parent;
    (discard) child;
}

fn macOSWindow_cocoaApplyCursorType(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaApplyCursorLocked(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaDetachCursorLock(MacOSWindow win)
{
    (discard) win;
}

bool macOSWindow_cocoaRefreshDisplayMetrics(MacOSWindow win)
{
    (discard) win;
    return false;
}

fn macOSWindow_cocoaRefreshTrafficLights(MacOSWindow win)
{
    (discard) win;
}

bool macOSWindow_cocoaHasLiquidGlass()
{
    return false;
}

fn macOSWindow_cocoaEffectAttach(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaEffectDetach(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaEffectSync(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaUpdateSurfaceLayer(MacOSWindow win, any iosurface,
                                       u32 widthPx, u32 heightPx, f32 scale)
{
    (discard) win;
    (discard) iosurface;
    (discard) widthPx;
    (discard) heightPx;
    (discard) scale;
}

fn macOSWindow_cocoaEventAttach(MacOSWindow win)
{
    (discard) win;
}

fn macOSWindow_cocoaEventDetach(MacOSWindow win)
{
    (discard) win;
}

bool macOSWindow_cocoaWaitEvents()
{
    return false;
}

bool macOSWindow_cocoaPump(u64 timeoutNs)
{
    (discard) timeoutNs;
    return false;
}

bool macOSWindow_cocoaPumpStep()
{
    return false;
}

fn macOSWindow_cocoaWake()
{
}

bool macOSWindow_cocoaSetVsyncActive(MacOSWindow win, bool active)
{
    (discard) win;
    (discard) active;
    return false;
}

fn macOSWindow_syncLiveKeyHid()
{
}

#endif
