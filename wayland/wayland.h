#ifndef WINDOW_WAYLAND_WAYLAND_H
#define WINDOW_WAYLAND_WAYLAND_H

/**
 * wayland/wayland.h -- private Linux Wayland window controller (WaylandWindow)
 * built over lifetime's bare Window handle (wl_surface / xdg_toplevel).
 *
 * Follows the Public vs Private Visibility Law: every function carries the
 * private `waylandWindow_*` prefix because it is engine plumbing consumed by
 * darling's Frame behind `#if defined(VEX_PLATFORM_LINUX)`.
 *
 * Exposes Wayland-native capabilities (xdg-decoration SSD/CSD negotiation,
 * compositor blur backdrop, xdg_toplevel app_id) rather than macOS traffic
 * lights or Win32 DWM attributes.
 */

#include "vex.h"
#include "lang/annotation.h"
#include "lifetime/window/window.h"
#include "graphvex/window/common/common.h"

;;CLASSNAME("WaylandDecorationMode")

/**
 * Wayland xdg-decoration-unstable-v1 negotiation mode.
 *
 * WAYLAND_DECORATION_AUTO   - let compositor negotiate SSD vs CSD
 * WAYLAND_DECORATION_SERVER - request server-side compositor decorations (SSD)
 * WAYLAND_DECORATION_CLIENT - client-side decorations drawn by darling (CSD)
 */
typedef enum WaylandDecorationMode {
    WAYLAND_DECORATION_AUTO   = 0,
    WAYLAND_DECORATION_SERVER = 1,
    WAYLAND_DECORATION_CLIENT = 2
} WaylandDecorationMode;

;;CLASSNAME("WaylandBackdropMode")

/**
 * Wayland surface composition backdrop mode.
 *
 * WAYLAND_BACKDROP_OPAQUE      - opaque wl_region surface
 * WAYLAND_BACKDROP_TRANSPARENT - transparent surface without compositor blur
 * WAYLAND_BACKDROP_BLUR        - compositor background blur (ext-background-effect-v1)
 */
typedef enum WaylandBackdropMode {
    WAYLAND_BACKDROP_OPAQUE      = 0,
    WAYLAND_BACKDROP_TRANSPARENT = 1,
    WAYLAND_BACKDROP_BLUR        = 2
} WaylandBackdropMode;

;;CLASSNAME("WaylandWindow")
typedef struct WaylandWindow WaylandWindow;

/**
 * Constructs a WaylandWindow owning a default hidden lifetime Window (800x600).
 * @return allocated WaylandWindow from DumbWindow_arena(), or nullptr on failure
 */
WaylandWindow *waylandWindow_0();

/**
 * Constructs a WaylandWindow wrapping a borrowed lifetime Window (or nullptr).
 * @param window borrowed lifetime Window handle (nullable)
 * @return allocated WaylandWindow from DumbWindow_arena(), or nullptr on failure
 */
WaylandWindow *waylandWindow_1(Window *window);

/**
 * Constructs a WaylandWindow owning a newly created lifetime Window.
 * @param title    UTF-8 window title (nullptr falls back to "vex")
 * @param widthPx  initial width in physical pixels (<= 0 falls back to 800)
 * @param heightPx initial height in physical pixels (<= 0 falls back to 600)
 * @return allocated WaylandWindow from DumbWindow_arena(), or nullptr on failure
 */
WaylandWindow *waylandWindow_3(string title, i32 widthPx, i32 heightPx);

#define waylandWindow(...) CONSTRUCTOR_DISPATCH(waylandWindow, __VA_ARGS__)

/**
 * Destroys the owned lifetime Window (if owned) and frees WaylandWindow.
 * @param win target WaylandWindow (nullable)
 */
fn waylandWindow_destroy(WaylandWindow *win);

Window *waylandWindow_window(const WaylandWindow *win);
any waylandWindow_nativeHandle(const WaylandWindow *win);

fn waylandWindow_setTitle(WaylandWindow *win, string title);
string waylandWindow_title(const WaylandWindow *win);

fn waylandWindow_setAppId(WaylandWindow *win, string appId);
string waylandWindow_appId(const WaylandWindow *win);

fn waylandWindow_setSizePx(WaylandWindow *win, i32 widthPx, i32 heightPx);
i32 waylandWindow_widthPx(const WaylandWindow *win);
i32 waylandWindow_heightPx(const WaylandWindow *win);

fn waylandWindow_setVisible(WaylandWindow *win, bool visible);
bool waylandWindow_isVisible(const WaylandWindow *win);

fn waylandWindow_setDecoration(WaylandWindow *win, WindowDecoration mode);
WindowDecoration waylandWindow_decoration(const WaylandWindow *win);

fn waylandWindow_setDecorationMode(WaylandWindow *win, WaylandDecorationMode mode);
WaylandDecorationMode waylandWindow_decorationMode(const WaylandWindow *win);

fn waylandWindow_setBackdrop(WaylandWindow *win, WaylandBackdropMode mode);
WaylandBackdropMode waylandWindow_backdrop(const WaylandWindow *win);

fn waylandWindow_setResizable(WaylandWindow *win, bool resizable);
bool waylandWindow_isResizable(const WaylandWindow *win);

fn waylandWindow_setOpacity(WaylandWindow *win, f32 opacity);
f32 waylandWindow_opacity(const WaylandWindow *win);

fn waylandWindow_setCursorType(WaylandWindow *win, WindowCursorType type);
WindowCursorType waylandWindow_cursorType(const WaylandWindow *win);

f32 waylandWindow_displayScale(const WaylandWindow *win);
WindowDisplayMetrics waylandWindow_displayMetrics(const WaylandWindow *win);
f32 waylandWindow_refreshHz(const WaylandWindow *win);

fn waylandWindow_setCallbacks(WaylandWindow *win, const WindowEventCallbacks *callbacks);
bool waylandWindow_pump(u64 timeoutNs);
bool waylandWindow_pumpStep();
fn waylandWindow_wake();
bool waylandWindow_shouldClose(const WaylandWindow *win);
fn waylandWindow_setShouldClose(WaylandWindow *win, bool shouldClose);
fn waylandWindow_beginHandoff(WaylandWindow *win);
fn waylandWindow_endHandoff(WaylandWindow *win);
bool waylandWindow_isInLiveResize(const WaylandWindow *win);

#endif
