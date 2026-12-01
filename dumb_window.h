#ifndef DUMB_WINDOW_H
#define DUMB_WINDOW_H

/**
 * dumb_window.h -- umbrella header for graphvex/window (dumb-ass-window).
 *
 * Sits between lifetime/window (below) and darling Frame (above). Never
 * creates a window.h at repo root so "window/window.h" stays unambiguously
 * owned by lifetime.
 *
 * Platform separation:
 *   MacOSWindow   (macos/macos.h)     -- macOS AppKit (traffic lights, blur, liquid glass)
 *   Win32Window   (win32/win32.h)     -- Windows Win32/DWM (Mica, Acrylic, dark titlebar)
 *   WaylandWindow (wayland/wayland.h) -- Linux Wayland (xdg-decoration SSD/CSD, app_id)
 *
 * darling/frame selects the active platform window via #if defined(VEX_PLATFORM_*).
 */

#include "graphvex/window/nio/dumb_window_memory.h"
#include "graphvex/window/common/common.h"

#if defined(VEX_PLATFORM_APPLE)
#include "graphvex/window/macos/macos.h"
#elif defined(VEX_PLATFORM_WINDOWS)
#include "graphvex/window/win32/win32.h"
#elif defined(VEX_PLATFORM_LINUX)
#include "graphvex/window/wayland/wayland.h"
#endif

#endif
