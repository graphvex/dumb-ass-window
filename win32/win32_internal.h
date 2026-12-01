#ifndef WINDOW_WIN32_WIN32_INTERNAL_H
#define WINDOW_WIN32_WIN32_INTERNAL_H

#include "vex.h"
#include "win32.h"

/**
 * Private internal state for Win32Window allocated from DumbWindow_arena().
 *
 * Window *window                        - bound lifetime Window handle (nullable)
 * bool ownsWindow                       - true when constructed via win32Window_0/3
 * utf8 title[256]                       - stored UTF-8 title
 * i32 widthPx                           - configured content width in pixels
 * i32 heightPx                          - configured content height in pixels
 * bool visible                          - visibility flag
 * WindowDecoration decoration           - standard / borderless / naked mode
 * bool resizable                        - user resize gate
 * f32 opacity                           - alpha in [0.0, 1.0]
 * bool alwaysOnTop                      - topmost z-order flag
 * WindowCursorType cursorType           - active pointer cursor shape
 * Win32BackdropMode backdrop            - DWM system backdrop mode
 * bool darkTitleBar                     - DWMWA_USE_IMMERSIVE_DARK_MODE flag
 * Win32CornerPreference cornerPref      - DWMWA_WINDOW_CORNER_PREFERENCE value
 * bool hasMinimizeBtn                   - WS_MINIMIZEBOX enable flag
 * bool hasMaximizeBtn                   - WS_MAXIMIZEBOX enable flag
 * bool hasCloseBtn                      - SC_CLOSE enable flag
 * f32 displayScale                      - cached DPI scale factor
 * f32 refreshHz                         - cached monitor refresh Hz
 * WindowEventCallbacks callbacks        - copied caller callback table
 * _Atomic bool shouldClose              - atomic close latch
 * _Atomic u32 handoffDepth              - balanced live-resize handoff counter
 */
typedef struct Win32Window {
    Window *window;
    bool ownsWindow;
    utf8 title[256];
    i32 widthPx;
    i32 heightPx;
    bool visible;
    WindowDecoration decoration;
    bool resizable;
    f32 opacity;
    bool alwaysOnTop;
    WindowCursorType cursorType;
    Win32BackdropMode backdrop;
    bool darkTitleBar;
    Win32CornerPreference cornerPref;
    bool hasMinimizeBtn;
    bool hasMaximizeBtn;
    bool hasCloseBtn;
    f32 displayScale;
    f32 refreshHz;
    WindowEventCallbacks callbacks;
    _Atomic bool shouldClose;
    _Atomic u32 handoffDepth;
} Win32Window;

#endif
