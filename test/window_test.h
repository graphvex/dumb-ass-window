#ifndef WINDOW_TEST_WINDOW_TEST_H
#define WINDOW_TEST_WINDOW_TEST_H

#include "vex.h"
#include "lang/annotation.h"
#include "graphvex/window/dumb_window.h"

;;CLASSNAME("WindowTestCounters")

/**
 * Callback counters recorded during automated window_test verification.
 *
 * u32 closeRequested - number of onCloseRequested callbacks fired
 * u32 closed         - number of onClosed callbacks fired
 * u32 resized        - number of onResize callbacks fired
 * u32 liveResizeOn   - number of 0 to 1 live-resize handoffs
 * u32 liveResizeOff  - number of 1 to 0 live-resize handoffs
 * u32 scaleChanged   - number of onScaleChanged callbacks fired
 * f32 lastGlassScale - last glassScale delivered by onScaleChanged
 * bool vetoClose     - when true, onCloseRequested returns false
 */
typedef struct WindowTestCounters {
    u32 closeRequested;
    u32 closed;
    u32 resized;
    u32 liveResizeOn;
    u32 liveResizeOff;
    u32 scaleChanged;
    f32 lastGlassScale;
    bool vetoClose;
} WindowTestCounters;

;;CLASSNAME("TrafficLightLabState")

/**
 * Interactive state for window_manual_test (Lock-Step Resize + Traffic Light Lab).
 *
 * any win            - borrowed live MacOSWindow
 * any gfx            - borrowed Metal Graphics context
 * any frameArena     - borrowed per-frame CompositorArena
 * any cs             - borrowed CompositeSurface
 * u32 backingW       - pre-allocated screen-sized IOSurface width in pixels
 * u32 backingH       - pre-allocated screen-sized IOSurface height in pixels
 * u32 orderIndex     - active traffic-light permutation index (0..5)
 * bool customOrigin  - true when custom (24, 18) inset origin is active
 * u32 decoIndex      - active decoration index (0..2)
 * u32 backdropIndex  - active backdrop index (0..3)
 * u32 frameCount     - total presented frames
 * bool dirty         - true when an on-demand repaint is needed
 */
typedef struct TrafficLightLabState {
#if defined(VEX_PLATFORM_APPLE)
    MacOSWindow win;
#else
    any win;
#endif
    any gfx;
    any frameArena;
    any cs;
    u32 backingW;
    u32 backingH;
    u32 orderIndex;
    bool customOrigin;
    u32 decoIndex;
    u32 backdropIndex;
    u32 frameCount;
    bool dirty;
} TrafficLightLabState;

#endif
