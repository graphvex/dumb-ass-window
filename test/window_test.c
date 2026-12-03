#include "vex.h"
#include "window_test.h"
#include "graphvex/window/macos/macos.h"
#include "graphvex/window/win32/win32.h"
#include "graphvex/window/wayland/wayland.h"
#include "lifetime/nio/lifetime_memory.h"
#include "re/primitive/vex-string.h"

#include <math.h>
#include <string.h>

;;TEST
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: window_test (graphvex/window/test/window_test.c)
 * ============================================================================
 * Automated headless test suite for graphvex/window verifying the separated
 * platform window architecture: MacOSWindow (live AppKit config, traffic-light
 * per-button enable/disable, visibility, manual ordering, position, reset,
 * pre-mounted blur/liquid-glass effects, surface layer, event pump, and
 * balanced handoff), Win32Window (headless state contract), WaylandWindow
 * (headless state contract), and zero-leak teardown on both DumbWindow_arena()
 * and Lifetime_arena().
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * TEST SUITE: window_test (test/window_test.c)
 * ============================================================================
 * Single-file automated verification suite for graphvex/window.
 *
 * --FUNCTIONS----------------------------
 * private  checkTrue(...)              assertion counter helper
 * private  testMacOSWindowCore()       config, decoration, metrics, opacity
 * private  testMacOSTrafficLights()    enable/disable, visible, order, position
 * private  testMacOSEffects()          blur, liquid glass, surface CALayer
 * private  testMacOSEvents()           callbacks, balanced handoff, wake/pump
 * private  testWin32WindowContract()   Win32Window DWM/caption state contract
 * private  testWaylandWindowContract() WaylandWindow SSD/CSD/appId contract
 * public   main()                      runs all cases and checks arena leaks
 * ============================================================================
 */

static u32 s_failures = 0;

static fn checkTrue(bool cond, string label)
{
    if(!cond)
    {
        s_failures = s_failures + 1;
        fprint(stderr, "FAIL: ", label);
    }
}

;;GETTER
static bool counters_vetoClose(const WindowTestCounters *c)
{
    if(!c)
        return false;

    return (*c).vetoClose;
}

;;GETTER
static u32 counters_liveResizeOn(const WindowTestCounters *c)
{
    if(!c)
        return 0;

    return (*c).liveResizeOn;
}

;;GETTER
static u32 counters_liveResizeOff(const WindowTestCounters *c)
{
    if(!c)
        return 0;

    return (*c).liveResizeOff;
}

;;GETTER
static u32 counters_closeRequested(const WindowTestCounters *c)
{
    if(!c)
        return 0;

    return (*c).closeRequested;
}

;;GETTER
static u32 counters_closed(const WindowTestCounters *c)
{
    if(!c)
        return 0;

    return (*c).closed;
}

;;GETTER
static u32 counters_resized(const WindowTestCounters *c)
{
    if(!c)
        return 0;

    return (*c).resized;
}

;;SETTER
static fn counters_setCloseRequested(WindowTestCounters *c, u32 value)
{
    if(!c)
        return;

    (*c).closeRequested = value;
}

;;SETTER
static fn counters_setClosed(WindowTestCounters *c, u32 value)
{
    if(!c)
        return;

    (*c).closed = value;
}

;;SETTER
static fn counters_setResized(WindowTestCounters *c, u32 value)
{
    if(!c)
        return;

    (*c).resized = value;
}

;;SETTER
static fn counters_setLiveResizeOn(WindowTestCounters *c, u32 value)
{
    if(!c)
        return;

    (*c).liveResizeOn = value;
}

;;SETTER
static fn counters_setLiveResizeOff(WindowTestCounters *c, u32 value)
{
    if(!c)
        return;

    (*c).liveResizeOff = value;
}

static bool onTestCloseRequested(any userdata)
{
    WindowTestCounters *c = (WindowTestCounters*) userdata;
    counters_setCloseRequested(c, counters_closeRequested(c) + 1);
    return !counters_vetoClose(c);
}

static fn onTestClosed(any userdata)
{
    WindowTestCounters *c = (WindowTestCounters*) userdata;
    counters_setClosed(c, counters_closed(c) + 1);
}

static fn onTestResize(any userdata, u32 widthPx, u32 heightPx, f32 scale)
{
    (discard) widthPx;
    (discard) heightPx;
    (discard) scale;
    WindowTestCounters *c = (WindowTestCounters*) userdata;
    counters_setResized(c, counters_resized(c) + 1);
}

static fn onTestLiveResizeChanged(any userdata, bool inLiveResize)
{
    WindowTestCounters *c = (WindowTestCounters*) userdata;
    if(inLiveResize)
    {
        counters_setLiveResizeOn(c, counters_liveResizeOn(c) + 1);
    }
    else
    {
        counters_setLiveResizeOff(c, counters_liveResizeOff(c) + 1);
    }
}

static fn testMacOSWindowCore()
{
    Window emptyWin;
    emptyWin.id = 0u;
    emptyWin.pointer = nullptr;
    MacOSWindow headless = macOSWindow(emptyWin);
    checkTrue(headless.pointer != nullptr && headless.pointer != FREED, "macOSWindow(empty) constructs headless state");
    checkTrue(macOSWindow_window(headless).pointer == nullptr, "headless window handle is nullptr");
    checkTrue(macOSWindow_nativeHandle(headless) == nullptr, "headless native handle is nullptr");
    macOSWindow_destroy(&headless);

    MacOSWindow win = macOSWindow("MacOS Core Test", 960, 640);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "macOSWindow(title, w, h) constructed");
    checkTrue(macOSWindow_window(win).pointer != nullptr, "owns lifetime Window");
    checkTrue(string_equals(macOSWindow_title(win), "MacOS Core Test"), "initial title matches");
    checkTrue(macOSWindow_widthPx(win) == 960, "initial width matches");
    checkTrue(macOSWindow_heightPx(win) == 640, "initial height matches");

    macOSWindow_setTitle(win, "Updated Title");
    checkTrue(string_equals(macOSWindow_title(win), "Updated Title"), "title updated");

    macOSWindow_setSizePx(win, 1024, 720);
    checkTrue(macOSWindow_widthPx(win) == 1024, "width updated");
    checkTrue(macOSWindow_heightPx(win) == 720, "height updated");

    macOSWindow_setOpacity(win, 0.75f);
    checkTrue(fabsf(macOSWindow_opacity(win) - 0.75f) < 0.001f, "opacity updated");

    macOSWindow_setOpacity(win, 5.0f);
    checkTrue(fabsf(macOSWindow_opacity(win) - 1.0f) < 0.001f, "opacity clamped to 1.0");

    macOSWindow_setOpacity(win, -2.0f);
    checkTrue(fabsf(macOSWindow_opacity(win) - 0.0f) < 0.001f, "opacity clamped to 0.0");

    macOSWindow_setOpacity(win, NAN);
    checkTrue(fabsf(macOSWindow_opacity(win) - 0.0f) < 0.001f, "NaN opacity rejected");

    macOSWindow_setDecoration(win, WINDOW_DECORATION_NAKED);
    checkTrue(macOSWindow_decoration(win) == WINDOW_DECORATION_NAKED, "naked decoration applied");

    macOSWindow_setDecoration(win, WINDOW_DECORATION_BORDERLESS);
    checkTrue(macOSWindow_decoration(win) == WINDOW_DECORATION_BORDERLESS, "borderless applied");

    macOSWindow_setDecoration(win, WINDOW_DECORATION_STANDARD);
    checkTrue(macOSWindow_decoration(win) == WINDOW_DECORATION_STANDARD, "standard restored");

    macOSWindow_setAlwaysOnTop(win, true);
    checkTrue(macOSWindow_isAlwaysOnTop(win), "alwaysOnTop enabled");

    macOSWindow_setMovableByBackground(win, true);
    checkTrue(macOSWindow_isMovableByBackground(win), "movableByBackground enabled");

    macOSWindow_setClickThrough(win, true);
    checkTrue(macOSWindow_isClickThrough(win), "clickThrough enabled");

    macOSWindow_setSharingAllowed(win, false);
    checkTrue(!macOSWindow_isSharingAllowed(win), "sharingAllowed disabled");

    macOSWindow_setCursorType(win, WINDOW_CURSOR_POINTING_HAND);
    checkTrue(macOSWindow_cursorType(win) == WINDOW_CURSOR_POINTING_HAND, "cursorType updated");

    macOSWindow_refreshDisplayMetrics(win);
    checkTrue(macOSWindow_displayScale(win) > 0.0f, "displayScale positive");
    checkTrue(macOSWindow_physicalScale(win) > 0.0f, "physicalScale positive");
    checkTrue(macOSWindow_refreshHz(win) > 0.0f, "refreshHz positive");
    checkTrue(macOSWindow_screenMaxWidthPx(win) > 0, "screenMaxWidthPx positive");
    checkTrue(macOSWindow_screenMaxHeightPx(win) > 0, "screenMaxHeightPx positive");

    macOSWindow_destroy(&win);
}

static fn testMacOSTrafficLights()
{
    MacOSWindow win = macOSWindow("Traffic Light Test", 800, 500);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "traffic light test window constructed");

    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE), "close enabled by default");
    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_MINIMIZE), "minimize enabled by default");
    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_ZOOM), "zoom enabled by default");

    checkTrue(macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_CLOSE), "close visible by default");
    checkTrue(macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE), "minimize visible by default");
    checkTrue(macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_ZOOM), "zoom visible by default");

    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_CLOSE) == 0, "close default slot 0");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_MINIMIZE) == 1, "minimize default slot 1");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_ZOOM) == 2, "zoom default slot 2");

    macOSWindow_setTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE, false);
    checkTrue(!macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE), "close disabled");
    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_MINIMIZE), "minimize still enabled");
    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_ZOOM), "zoom still enabled");

    macOSWindow_setTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE, true);
    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE), "close re-enabled");

    macOSWindow_setTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE, false);
    checkTrue(!macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE), "minimize hidden");
    checkTrue(macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_CLOSE), "close still visible");
    checkTrue(macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_ZOOM), "zoom still visible");

    macOSWindow_setTrafficLightOrder(win,
                                     MACOS_TRAFFIC_LIGHT_MINIMIZE,
                                     MACOS_TRAFFIC_LIGHT_ZOOM,
                                     MACOS_TRAFFIC_LIGHT_CLOSE);
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_MINIMIZE) == 0, "yellow at slot 0");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_ZOOM) == 1, "green at slot 1");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_CLOSE) == 2, "red at slot 2");

    macOSWindow_setTrafficLightOrder(win,
                                     MACOS_TRAFFIC_LIGHT_CLOSE,
                                     MACOS_TRAFFIC_LIGHT_CLOSE,
                                     MACOS_TRAFFIC_LIGHT_ZOOM);
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_MINIMIZE) == 0, "duplicate order rejected");

    macOSWindow_setTrafficLightIndex(win, MACOS_TRAFFIC_LIGHT_CLOSE, 0);
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_CLOSE) == 0, "red swapped to slot 0");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_MINIMIZE) == 2, "yellow displaced to slot 2");

    macOSWindow_setTrafficLightPosition(win, 24.0f, 18.0f);
    f32 tx = 0.0f;
    f32 ty = 0.0f;
    macOSWindow_trafficLightPosition(win, &tx, &ty);
    checkTrue(fabsf(tx - 24.0f) < 0.001f && fabsf(ty - 18.0f) < 0.001f, "custom origin stored");

    macOSWindow_setTrafficLightPosition(win, NAN, 10.0f);
    macOSWindow_trafficLightPosition(win, &tx, &ty);
    checkTrue(fabsf(tx - 24.0f) < 0.001f && fabsf(ty - 18.0f) < 0.001f, "NaN origin rejected");

    macOSWindow_setDecoration(win, WINDOW_DECORATION_NAKED);
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_CLOSE) == 0, "order preserved across naked");

    macOSWindow_resetTrafficLights(win);
    checkTrue(macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE), "reset restores close enabled");
    checkTrue(macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE), "reset restores minimize visible");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_CLOSE) == 0, "reset restores close slot 0");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_MINIMIZE) == 1, "reset restores minimize slot 1");
    checkTrue(macOSWindow_trafficLightIndex(win, MACOS_TRAFFIC_LIGHT_ZOOM) == 2, "reset restores zoom slot 2");

    macOSWindow_destroy(&win);
}

static fn testMacOSEffects()
{
    MacOSWindow win = macOSWindow("Effect Test", 720, 480);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "effect test window constructed");

#if defined(VEX_PLATFORM_APPLE)
    checkTrue(macOSWindow_surfaceView(win) != nullptr, "surface view attached");
    checkTrue(macOSWindow_surfaceLayer(win) != nullptr, "surface CALayer attached");
#endif

    macOSWindow_setBackdrop(win, MACOS_BACKDROP_TRANSPARENT);
    checkTrue(macOSWindow_backdrop(win) == MACOS_BACKDROP_TRANSPARENT, "transparent backdrop set");

    macOSWindow_setBackdrop(win, MACOS_BACKDROP_BLUR);
    checkTrue(macOSWindow_backdrop(win) == MACOS_BACKDROP_BLUR, "blur backdrop set");

    macOSWindow_setBlurMaterial(win, MACOS_BLUR_MATERIAL_SIDEBAR);
    checkTrue(macOSWindow_blurMaterial(win) == MACOS_BLUR_MATERIAL_SIDEBAR, "blur material updated");

    macOSWindow_setBlurRadius(win, 32.0f);
    checkTrue(fabsf(macOSWindow_blurRadius(win) - 32.0f) < 0.001f, "blur radius updated");

    macOSWindow_setBlurRadius(win, -5.0f);
    checkTrue(fabsf(macOSWindow_blurRadius(win) - 32.0f) < 0.001f, "negative blur radius rejected");

    macOSWindow_setBackdrop(win, MACOS_BACKDROP_LIQUID_GLASS);
    checkTrue(macOSWindow_backdrop(win) == MACOS_BACKDROP_LIQUID_GLASS, "liquid glass backdrop set");

    macOSWindow_setGlassStyle(win, MACOS_GLASS_STYLE_CLEAR);
    checkTrue(macOSWindow_glassStyle(win) == MACOS_GLASS_STYLE_CLEAR, "glass style updated");

    macOSWindow_setGlassCornerRadius(win, 16.0f);
    checkTrue(fabsf(macOSWindow_glassCornerRadius(win) - 16.0f) < 0.001f, "glass corner radius updated");

    macOSWindow_setGlassTint(win, 0x33669980U);
    checkTrue(macOSWindow_glassTint(win) == 0x33669980U, "glass tint updated");

    macOSWindow_updateSurfaceLayer(win, nullptr, 720, 480, 2.0f);
    macOSWindow_setBackdrop(win, MACOS_BACKDROP_OPAQUE);
    checkTrue(macOSWindow_backdrop(win) == MACOS_BACKDROP_OPAQUE, "opaque backdrop restored");

    macOSWindow_destroy(&win);
}

static fn testMacOSEvents()
{
    MacOSWindow win = macOSWindow("Event Test", 640, 480);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "event test window constructed");

    WindowTestCounters counters;
    memset(&counters, 0, sizeof(counters));

    WindowEventCallbacks cb;
    memset(&cb, 0, sizeof(cb));
    cb.userdata = &counters;
    cb.onCloseRequested = onTestCloseRequested;
    cb.onClosed = onTestClosed;
    cb.onResize = onTestResize;
    cb.onLiveResizeChanged = onTestLiveResizeChanged;

    macOSWindow_setCallbacks(win, &cb);
    checkTrue(!macOSWindow_isInLiveResize(win), "initially not in live resize");

    macOSWindow_beginHandoff(win);
    checkTrue(macOSWindow_isInLiveResize(win), "handoff depth 1 active");
    checkTrue(counters_liveResizeOn(&counters) == 1, "onLiveResizeChanged(true) fired once");

    macOSWindow_beginHandoff(win);
    checkTrue(counters_liveResizeOn(&counters) == 1, "nested begin does not double-fire");

    macOSWindow_endHandoff(win);
    checkTrue(macOSWindow_isInLiveResize(win), "handoff still active at depth 1");
    checkTrue(counters_liveResizeOff(&counters) == 0, "not yet exited live resize");

    macOSWindow_endHandoff(win);
    checkTrue(!macOSWindow_isInLiveResize(win), "handoff exited at depth 0");
    checkTrue(counters_liveResizeOff(&counters) == 1, "onLiveResizeChanged(false) fired once");

    macOSWindow_endHandoff(win);
    checkTrue(!macOSWindow_isInLiveResize(win), "underflow clamped at 0");
    checkTrue(counters_liveResizeOff(&counters) == 1, "underflow does not double-fire");

    macOSWindow_setInputEnabled(win, false);
    checkTrue(!macOSWindow_isInputEnabled(win), "input muted");
    macOSWindow_setInputEnabled(win, true);
    checkTrue(macOSWindow_isInputEnabled(win), "input unmuted");

    macOSWindow_setShouldClose(win, true);
    checkTrue(macOSWindow_shouldClose(win), "shouldClose latched");
    macOSWindow_setShouldClose(win, false);
    checkTrue(!macOSWindow_shouldClose(win), "shouldClose cleared");

    macOSWindow_wake();
    macOSWindow_pumpStep();

    macOSWindow_destroy(&win);
}

static fn testDisplayMetricsThreeLayerPass()
{
    WindowDisplayMetrics moreSpace = WindowDisplayMetrics(1637u, 1024u, 2408u, 1506u, 3274u, 2048u, 60.0f);
    checkTrue(WindowDisplayMetrics_validate(&moreSpace), "More Space 3-layer metrics valid");
    checkTrue(fabsf(WindowDisplayMetrics_osScale(&moreSpace) - 2.0f) < 0.005f, "More Space osScale is 2.0");
    checkTrue(fabsf(WindowDisplayMetrics_glassScale(&moreSpace) - (3274.0f / 2408.0f)) < 0.001f,
              "More Space glassScale matches backing/glass");
    checkTrue(fabsf(WindowDisplayMetrics_uiToGlass(&moreSpace, 20.0f, true) - 20.0f) < 0.001f,
              "More Space agnostic 20 UI units maps to 20.0 physical LCD glass px");
    checkTrue(fabsf(WindowDisplayMetrics_uiToBacking(&moreSpace, 20.0f, false) - 40.0f) < 0.005f,
              "More Space OS-scaled 20 UI units maps to 40.0 backing px");
    checkTrue(fabsf(WindowDisplayMetrics_uiToGlass(&moreSpace, 20.0f, false) - (20.0f * 2408.0f / 1637.0f)) < 0.02f,
              "More Space OS-scaled 20 UI units maps to OS-scaled glass px");

    WindowDisplayMetrics defPreset = WindowDisplayMetrics(1408u, 881u, 2408u, 1506u, 2816u, 1762u, 60.0f);
    checkTrue(WindowDisplayMetrics_validate(&defPreset), "Default preset 3-layer metrics valid");
    checkTrue(fabsf(WindowDisplayMetrics_uiToGlass(&defPreset, 20.0f, true) - 20.0f) < 0.001f,
              "Default preset agnostic 20 UI units still maps to 20.0 physical LCD glass px");
    checkTrue(!WindowDisplayMetrics_equals(&moreSpace, &defPreset), "More Space and Default metrics differ");

    WindowDisplayMetrics win125 = WindowDisplayMetrics(1536u, 864u, 1920u, 1080u, 1920u, 1080u, 60.0f);
    checkTrue(WindowDisplayMetrics_validate(&win125), "Windows 1080p@125% 3-layer metrics valid");
    checkTrue(fabsf(WindowDisplayMetrics_effectiveScale(&win125, true) - 1.0f) < 0.001f,
              "Windows 1080p@125% agnostic scale is 1.0");
    checkTrue(fabsf(WindowDisplayMetrics_effectiveScale(&win125, false) - 1.25f) < 0.001f,
              "Windows 1080p@125% OS scale is 1.25");
    checkTrue(fabsf(WindowDisplayMetrics_uiToGlass(&win125, 20.0f, true) - 20.0f) < 0.001f,
              "Windows agnostic 20 UI units maps to 20.0 glass px");
    checkTrue(fabsf(WindowDisplayMetrics_uiToGlass(&win125, 20.0f, false) - 25.0f) < 0.001f,
              "Windows 125% OS-scaled 20 UI units maps to 25.0 glass px");

    WindowDisplayMetrics fourK = WindowDisplayMetrics(1920u, 1080u, 3840u, 2160u, 3840u, 2160u, 60.0f);
    checkTrue(WindowDisplayMetrics_validate(&fourK), "4K@200% 3-layer metrics valid");
    checkTrue(fabsf(WindowDisplayMetrics_effectiveScale(&fourK, true) - 1.0f) < 0.001f,
              "4K agnostic uses raw 3840x2160 glass (1.0x)");
    checkTrue(fabsf(WindowDisplayMetrics_effectiveScale(&fourK, false) - 2.0f) < 0.001f,
              "4K OS-scaled uses 2.0x HiDPI");

    WindowDisplayMetrics zeroBad = WindowDisplayMetrics(0u, 1024u, 2408u, 1506u, 3274u, 2048u, 60.0f);
    checkTrue(!WindowDisplayMetrics_validate(&zeroBad), "zero logicalWidth rejected by validator");
    checkTrue(!WindowDisplayMetrics_validate(nullptr), "nullptr rejected by validator");

    MacOSWindow win = macOSWindow("Display Metrics Live", 640, 480);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "display metrics live window constructed");
    WindowDisplayMetrics live = macOSWindow_displayMetrics(win);
    checkTrue(WindowDisplayMetrics_validate(&live), "live MacOSWindow displayMetrics valid");
    checkTrue(fabsf(WindowDisplayMetrics_uiToGlass(&live, 20.0f, true) - 20.0f) < 0.001f,
              "live MacOSWindow agnostic 20 UI units maps to 20.0 glass px");
    macOSWindow_destroy(&win);
}

static fn testWin32WindowContract()
{
    Window emptyWin;
    emptyWin.id = 0u;
    emptyWin.pointer = nullptr;
    Win32Window win = win32Window(emptyWin);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "win32Window(empty) constructed");
    win32Window_setTitle(win, "Win32 Contract");
    checkTrue(string_equals(win32Window_title(win), "Win32 Contract"), "win32 title stored");

    win32Window_setBackdrop(win, WIN32_BACKDROP_MICA);
    checkTrue(win32Window_backdrop(win) == WIN32_BACKDROP_MICA, "win32 Mica backdrop stored");

    win32Window_setDarkTitleBar(win, true);
    checkTrue(win32Window_isDarkTitleBar(win), "win32 dark titlebar stored");

    win32Window_setCornerPreference(win, WIN32_CORNER_ROUND);
    checkTrue(win32Window_cornerPreference(win) == WIN32_CORNER_ROUND, "win32 rounded corners stored");

    win32Window_setCaptionButtons(win, true, false, true);
    checkTrue(win32Window_hasMinimizeButton(win), "win32 minimize box enabled");
    checkTrue(!win32Window_hasMaximizeButton(win), "win32 maximize box disabled");
    checkTrue(win32Window_hasCloseButton(win), "win32 close box enabled");

    win32Window_beginHandoff(win);
    checkTrue(win32Window_isInLiveResize(win), "win32 handoff active");
    win32Window_endHandoff(win);
    checkTrue(!win32Window_isInLiveResize(win), "win32 handoff ended");

    win32Window_destroy(&win);
}

static fn testWaylandWindowContract()
{
    Window emptyWin;
    emptyWin.id = 0u;
    emptyWin.pointer = nullptr;
    WaylandWindow win = waylandWindow(emptyWin);
    checkTrue(win.pointer != nullptr && win.pointer != FREED, "waylandWindow(empty) constructed");

    waylandWindow_setTitle(win, "Wayland Contract");
    checkTrue(string_equals(waylandWindow_title(win), "Wayland Contract"), "wayland title stored");

    waylandWindow_setAppId(win, "org.vexgraph.darling");
    checkTrue(string_equals(waylandWindow_appId(win), "org.vexgraph.darling"), "wayland appId stored");

    waylandWindow_setDecorationMode(win, WAYLAND_DECORATION_CLIENT);
    checkTrue(waylandWindow_decorationMode(win) == WAYLAND_DECORATION_CLIENT, "wayland CSD stored");

    waylandWindow_setBackdrop(win, WAYLAND_BACKDROP_BLUR);
    checkTrue(waylandWindow_backdrop(win) == WAYLAND_BACKDROP_BLUR, "wayland blur backdrop stored");

    waylandWindow_beginHandoff(win);
    checkTrue(waylandWindow_isInLiveResize(win), "wayland handoff active");
    waylandWindow_endHandoff(win);
    checkTrue(!waylandWindow_isInLiveResize(win), "wayland handoff ended");

    waylandWindow_destroy(&win);
}

i32 main()
{
    MemoryArena *winArena = DumbWindow_arena();
    MemoryArena *lifeArena = Lifetime_arena();

    bytes winBefore = MemoryArena_activeBytes(winArena);
    bytes lifeBefore = MemoryArena_activeBytes(lifeArena);

    testMacOSWindowCore();
    testMacOSTrafficLights();
    testMacOSEffects();
    testMacOSEvents();
    testDisplayMetricsThreeLayerPass();
    testWin32WindowContract();
    testWaylandWindowContract();

    bytes winAfter = MemoryArena_activeBytes(winArena);
    bytes lifeAfter = MemoryArena_activeBytes(lifeArena);

    checkTrue(winAfter == winBefore, "DumbWindow_arena has zero leaks");
    checkTrue(lifeAfter == lifeBefore, "Lifetime_arena has zero leaks");

    if(s_failures > 0)
    {
        fprint(stderr, "window_test FAILED with ", s_failures, " failure(s)");
        return 1;
    }

    print("window_test PASSED (liquidGlass=", macOSWindow_hasLiquidGlass(), ")");

    return 0;
}
