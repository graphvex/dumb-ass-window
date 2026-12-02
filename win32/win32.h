#ifndef WINDOW_WIN32_WIN32_H
#define WINDOW_WIN32_WIN32_H

/**
 * win32/win32.h -- private Windows Win32/DWM window controller (Win32Window)
 * built over lifetime's bare Window handle (HWND).
 *
 * Follows the Public vs Private Visibility Law: every function carries the
 * private `win32Window_*` prefix because it is engine plumbing consumed by
 * darling's Frame behind `#if defined(VEX_PLATFORM_WINDOWS)`.
 *
 * Exposes Win32-native capabilities (DWM Mica/Acrylic/Tabbed backdrop,
 * immersive dark titlebar, Win11 corner preference, Win32 caption boxes)
 * rather than leaking macOS traffic-light or NSGlassEffect concepts.
 */

#include "vex.h"
#include "lang/annotation.h"
#include "lifetime/window/window.h"
#include "graphvex/window/common/common.h"

;;CLASSNAME("Win32BackdropMode")

/**
 * Windows DWM system backdrop modes (DWMWA_SYSTEMBACKDROP_TYPE).
 *
 * WIN32_BACKDROP_NONE        - solid opaque Win32 window
 * WIN32_BACKDROP_TRANSPARENT - per-pixel alpha transparent window
 * WIN32_BACKDROP_MICA        - Windows 11 Mica material
 * WIN32_BACKDROP_ACRYLIC     - Windows 11 Acrylic blur material
 * WIN32_BACKDROP_TABBED      - Windows 11 Mica Alt / Tabbed material
 */
typedef enum Win32BackdropMode {
    WIN32_BACKDROP_NONE        = 0,
    WIN32_BACKDROP_TRANSPARENT = 1,
    WIN32_BACKDROP_MICA        = 2,
    WIN32_BACKDROP_ACRYLIC     = 3,
    WIN32_BACKDROP_TABBED      = 4
} Win32BackdropMode;

;;CLASSNAME("Win32CornerPreference")

/**
 * Windows 11 DWM rounded corner preference (DWMWA_WINDOW_CORNER_PREFERENCE).
 *
 * WIN32_CORNER_DEFAULT     - system default
 * WIN32_CORNER_SQUARE      - sharp square corners
 * WIN32_CORNER_ROUND       - standard rounded corners
 * WIN32_CORNER_ROUND_SMALL - small radius rounded corners
 */
typedef enum Win32CornerPreference {
    WIN32_CORNER_DEFAULT     = 0,
    WIN32_CORNER_SQUARE      = 1,
    WIN32_CORNER_ROUND       = 2,
    WIN32_CORNER_ROUND_SMALL = 3
} Win32CornerPreference;

;;CLASSNAME("Win32Window")
typedef struct Win32Window Win32Window;

/**
 * Constructs a Win32Window owning a default hidden lifetime Window (800x600).
 * @return allocated Win32Window from DumbWindow_arena(), or nullptr on failure
 */
Win32Window *win32Window_0();

/**
 * Constructs a Win32Window wrapping a borrowed lifetime Window (or nullptr).
 * @param window borrowed lifetime Window handle (nullable)
 * @return allocated Win32Window from DumbWindow_arena(), or nullptr on failure
 */
Win32Window *win32Window_1(Window *window);

/**
 * Constructs a Win32Window owning a newly created lifetime Window.
 * @param title    UTF-8 window title (nullptr falls back to "vex")
 * @param widthPx  initial width in physical pixels (<= 0 falls back to 800)
 * @param heightPx initial height in physical pixels (<= 0 falls back to 600)
 * @return allocated Win32Window from DumbWindow_arena(), or nullptr on failure
 */
Win32Window *win32Window_3(string title, i32 widthPx, i32 heightPx);

#define win32Window(...) CONSTRUCTOR_DISPATCH(win32Window, __VA_ARGS__)

/**
 * Destroys the owned lifetime Window (if owned) and frees Win32Window.
 * @param win target Win32Window (nullable)
 */
fn win32Window_destroy(Win32Window *win);

Window *win32Window_window(const Win32Window *win);
any win32Window_nativeHandle(const Win32Window *win);

fn win32Window_setTitle(Win32Window *win, string title);
string win32Window_title(const Win32Window *win);

fn win32Window_setSizePx(Win32Window *win, i32 widthPx, i32 heightPx);
i32 win32Window_widthPx(const Win32Window *win);
i32 win32Window_heightPx(const Win32Window *win);

fn win32Window_setVisible(Win32Window *win, bool visible);
bool win32Window_isVisible(const Win32Window *win);

fn win32Window_setDecoration(Win32Window *win, WindowDecoration mode);
WindowDecoration win32Window_decoration(const Win32Window *win);

fn win32Window_setResizable(Win32Window *win, bool resizable);
bool win32Window_isResizable(const Win32Window *win);

fn win32Window_setOpacity(Win32Window *win, f32 opacity);
f32 win32Window_opacity(const Win32Window *win);

fn win32Window_setAlwaysOnTop(Win32Window *win, bool onTop);
bool win32Window_isAlwaysOnTop(const Win32Window *win);

fn win32Window_setCursorType(Win32Window *win, WindowCursorType type);
WindowCursorType win32Window_cursorType(const Win32Window *win);

fn win32Window_setBackdrop(Win32Window *win, Win32BackdropMode mode);
Win32BackdropMode win32Window_backdrop(const Win32Window *win);

fn win32Window_setDarkTitleBar(Win32Window *win, bool dark);
bool win32Window_isDarkTitleBar(const Win32Window *win);

fn win32Window_setCornerPreference(Win32Window *win, Win32CornerPreference pref);
Win32CornerPreference win32Window_cornerPreference(const Win32Window *win);

fn win32Window_setCaptionButtons(Win32Window *win, bool minimize, bool maximize, bool closeBtn);
bool win32Window_hasMinimizeButton(const Win32Window *win);
bool win32Window_hasMaximizeButton(const Win32Window *win);
bool win32Window_hasCloseButton(const Win32Window *win);

f32 win32Window_displayScale(const Win32Window *win);
WindowDisplayMetrics win32Window_displayMetrics(const Win32Window *win);
f32 win32Window_refreshHz(const Win32Window *win);

fn win32Window_setCallbacks(Win32Window *win, const WindowEventCallbacks *callbacks);
bool win32Window_pump(u64 timeoutNs);
bool win32Window_pumpStep();
fn win32Window_wake();
bool win32Window_shouldClose(const Win32Window *win);
fn win32Window_setShouldClose(Win32Window *win, bool shouldClose);
fn win32Window_beginHandoff(Win32Window *win);
fn win32Window_endHandoff(Win32Window *win);
bool win32Window_isInLiveResize(const Win32Window *win);

#endif
