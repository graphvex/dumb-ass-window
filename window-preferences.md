# dumb-ass-window (graphvex/window), Repo-Local Living Preferences

## Constitution Link

gist.md (`../../../../metadata/gists/preferences/gist.md`) is the compressed law list; all universal laws bind this repository. Read one on demand: `./tools/prefs law "<title>"`. Universal laws are inherited, never restated.

## Tier and Ownership

**Tier:** `core` (Windowing and Presentation Host).
**Sits between:** `lifetime` (dumb `Window`: constructor, destroyer, native handle) and `graphvex/api` (`Surface`, `Graphics`) below; `darling` (`Frame`, `Dialog`, and every darling dialog) and app shells above.
**Owns:**
* `DumbWindow_arena()`, the one CPU `MemoryArena` for this repo.
* `common/` (`WindowDecoration`, `WindowCursorType`, `WindowEventCallbacks`): shared value vocabulary with zero OS handles and zero platform-specific leaks.
* **Separated platform window classes** (consumed by `darling` `Frame` via `#if defined(VEX_PLATFORM_*)`):
  * `MacOSWindow` (`macos/`): private `macOSWindow_*` API owning a `lifetime` `Window` (`macOSWindow_0/1/3`, `macOSWindow_destroy`), AppKit config, dedicated traffic-light controller (`setTrafficLightEnabled`, `setTrafficLightVisible`, `setTrafficLightOrder`, `setTrafficLightIndex`, `setTrafficLightPosition`, `resetTrafficLights`), pre-mounted hidden `NSVisualEffectView` (blur) + macOS 26+ `NSGlassEffectView` (liquid glass) + flipped surface `CALayer`, cold screen max pixel queries (`screenMaxWidthPx` / `screenMaxHeightPx`), and Thread-0 blocking wait/pump + synchronous lock-step resize callbacks.
  * `Win32Window` (`win32/`): private `win32Window_*` API owning a `lifetime` `Window` (`HWND`), DWM system backdrop (Mica/Acrylic/Tabbed), immersive dark titlebar, Win11 corner preference, Win32 caption boxes, and Win32 message pump.
  * `WaylandWindow` (`wayland/`): private `waylandWindow_*` API owning a `lifetime` `Window` (`wl_surface` / `xdg_toplevel`), `xdg-decoration` SSD/CSD negotiation, `app_id`, compositor blur, and Wayland event dispatch.
* **Visibility naming:** Internal engine plumbing uses lowercase-leading private names (`macOSWindow_*`, `win32Window_*`, `waylandWindow_*`); `CapitalCase_` names are reserved for developer-facing public APIs only (e.g. apps above `darling`).
**Does not own:** `Panel`, layout, hit-testing, widgets, shaders, GPU memory pools, or the OS memory pool.
Borrows: lib (`vex.h`), re (`Memory_*`), lifetime (`Window`), vexspoke, graphvex/api (`Surface`, `Graphics`). Includes point down only; darling includes window, never the reverse.

## Header Naming

* Never create `window.h` in this repo: `"window/window.h"` belongs to lifetime. The root header is `dumb_window.h`; each directory ships one header named after the directory (`common/common.h`, `macos/macos.h`, `win32/win32.h`, `wayland/wayland.h`, `nio/dumb_window_memory.h`).

## Exclusive Laws

| Law Title | Scope | Enforcement |
| --- | --- | --- |
| **Platform Window Separation Law** | `macos/`, `win32/`, `wayland/` | Mandatory for `graphvex/window` |
| **Thread-0 On-Demand Presentation Law** | `macos/`, `win32/`, `wayland/` | Mandatory for `graphvex/window` |
| **Lock-Step Resize & Screen-Sized `contentsRect` Law** | `macos/`, `graphvex/api` | Mandatory for `graphvex/window` |
| **Zero Timers, Zero Flush Law** | `macos/`, `win32/`, `wayland/` | Mandatory for `graphvex/window` |

### Platform Window Separation Law

* Never bolt macOS-only concepts (traffic lights, `NSVisualEffectView`, `NSGlassEffectView`), Win32-only concepts (DWM Mica/Acrylic, `DWMWA_USE_IMMERSIVE_DARK_MODE`), or Wayland-only concepts (`xdg-decoration` SSD/CSD, `app_id`) into a fake-generic window class as no-ops on other platforms.
* Keep `MacOSWindow`, `Win32Window`, and `WaylandWindow` as separate OS-specific classes in their own directories so `darling`'s `Frame` selects the active platform window via `#if defined(VEX_PLATFORM_*)`.

### Thread-0 On-Demand Presentation Law

* Thread 0 owns OS events, UI compositing (`collage`), and screen presentation -- and nothing else.
* Heavy producers (`datamosh` video decode, `meld` 3D scenes, file IO, networking) run off Thread 0 and publish retained `Image` / `IOSurface` snapshots, waking Thread 0 via `macOSWindow_wake()` when a new frame is ready.
* When idle (no events, no dirty producers), Thread 0 parks inside `macOSWindow_waitEvents()` at 0% CPU. When minimized or occluded, backing surfaces are marked purgeable until visible again.

### Lock-Step Resize & Screen-Sized `contentsRect` Law

* Every resize step (live drag, macOS Fill, Zoom, Tile, Fullscreen) fires `onResizePaint` synchronously on Thread 0 inside AppKit's open `CATransaction`. Thread 0 pauses inside that callback, paints the exact `(widthPx, heightPx)` viewport on the GPU, binds the finished `IOSurface` + top-left `CALayer.contentsRect` inline, and returns so WindowServer commits frame geometry and matching pixels atomically.
* Main resizable windows allocate screen-sized `IOSurface` backings once (`screenMaxWidthPx` x `screenMaxHeightPx`) and crop them top-left via `CALayer.contentsRect` with `masksToBounds = NO` so resize never reallocates GPU surfaces or triggers dynamic clip masks.
* While AppKit holds Thread 0 inside its modal `NSEventTrackingRunLoopMode` / `NSModalPanelRunLoopMode` loop (live resize stationary frames, trackpad tap-to-drag / drag-lock release, titlebar dragging, native menus), a `CFRunLoopObserver` unpauses a per-window `CADisplayLink` scheduled exclusively on those modal tracking modes and re-pauses it the instant control returns to `NSDefaultRunLoopMode` (`pumpWithUntilDate`). It strictly yields whenever `setFrameSize:` already painted that vsync or a resize step is pending, firing `onLiveResizeTick` only on stationary vsyncs so animations, videos, and 3D scenes stay seamless across drag and release without racing AppKit's resize `CATransaction`.

### Zero Timers, Zero Flush Law

* No `NSTimer`, `CFRunLoopTimer`, watchdog, or poll in this repo. Present-on-demand: work happens because something changed (with the sole display-synced exception of the `NSEventTrackingRunLoopMode`-only `CADisplayLink` during active live resize, which does zero GPU work when nothing is animating).
* No `[CATransaction flush]` inside `setFrameSize:` or resize steps. Off Thread 0, no AppKit calls at all.
* Teardown waits are bounded (250 ms); never an unbounded `pthread_join`.

## Repo-Local Extensions

* `MacOSWindow`, `Win32Window`, and `WaylandWindow` are distinct OS-specific classes rather than platform-twin files of one class.

## Readiness Cross-Reference

* Feature readiness: graphvex readiness gist.
* Open blockers: ecosystem blockers gist.
* Proof: `test/window_test.c` (automated, headless) and `test/window_manual_test.c` (interactive lock-step resize + collage + traffic-light lab).
