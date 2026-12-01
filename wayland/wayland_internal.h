#ifndef WINDOW_WAYLAND_WAYLAND_INTERNAL_H
#define WINDOW_WAYLAND_WAYLAND_INTERNAL_H

#include "vex.h"
#include "wayland.h"

/**
 * Private internal state for WaylandWindow allocated from DumbWindow_arena().
 *
 * Window *window                     - bound lifetime Window handle (nullable)
 * bool ownsWindow                    - true when constructed via waylandWindow_0/3
 * utf8 title[256]                    - stored UTF-8 xdg_toplevel title
 * utf8 appId[128]                    - stored xdg_toplevel app_id
 * i32 widthPx                        - configured surface width in pixels
 * i32 heightPx                       - configured surface height in pixels
 * bool visible                       - mapped visibility flag
 * WindowDecoration decoration        - standard / borderless / naked hint
 * WaylandDecorationMode decoMode     - xdg-decoration SSD/CSD preference
 * WaylandBackdropMode backdrop       - opaque / transparent / compositor blur
 * bool resizable                     - user resize gate
 * f32 opacity                        - alpha in [0.0, 1.0]
 * WindowCursorType cursorType        - active pointer cursor shape
 * f32 displayScale                   - cached fractional/integer output scale
 * f32 refreshHz                      - cached wl_output refresh Hz
 * WindowEventCallbacks callbacks     - copied caller callback table
 * _Atomic bool shouldClose           - atomic close latch
 * _Atomic u32 handoffDepth           - balanced resize handoff counter
 */
typedef struct WaylandWindow {
    Window *window;
    bool ownsWindow;
    utf8 title[256];
    utf8 appId[128];
    i32 widthPx;
    i32 heightPx;
    bool visible;
    WindowDecoration decoration;
    WaylandDecorationMode decoMode;
    WaylandBackdropMode backdrop;
    bool resizable;
    f32 opacity;
    WindowCursorType cursorType;
    f32 displayScale;
    f32 refreshHz;
    WindowEventCallbacks callbacks;
    _Atomic bool shouldClose;
    _Atomic u32 handoffDepth;
} WaylandWindow;

#endif
