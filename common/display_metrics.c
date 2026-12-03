#include "vex.h"
#include "common.h"

#include <math.h>
#include <string.h>

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: WindowDisplayMetrics (graphvex/window/common/display_metrics.c)
 * ============================================================================
 * Pure 3-layer display scaling model shared across MacOSWindow, Win32Window,
 * WaylandWindow, and darling Frame. Captures Layer 1 (software/OS logical
 * dimensions), Layer 2 (physical LCD glass panel dimensions), and Layer 3
 * (backing IOSurface / framebuffer pixel dimensions) together with cold
 * invariant validation and exact UI-to-backing-to-glass conversions.
 *
 * Owns zero heap memory, zero OS handles, and zero platform macros.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: WindowDisplayMetrics (common/display_metrics.c)
 * ============================================================================
 * Value type representing one monitor's 3-layer coordinate relationship.
 *
 * --CONSTANTS----------------------------
 * private  const f32 METRICS_EPSILON     float tolerance for ratio validation
 *
 * --FIELDS-------------------------------
 * public   u32 logicalWidth              Layer 1 OS logical width
 * public   u32 logicalHeight             Layer 1 OS logical height
 * public   u32 glassWidth                Layer 2 physical LCD glass width
 * public   u32 glassHeight               Layer 2 physical LCD glass height
 * public   u32 backingWidth              Layer 3 backing framebuffer width
 * public   u32 backingHeight             Layer 3 backing framebuffer height
 * public   f32 osScale                   backingWidth / logicalWidth
 * public   f32 glassScale                backingWidth / glassWidth
 * public   f32 refreshHz                 monitor refresh rate in Hz
 *
 * --CONSTRUCTORS-------------------------
 * public   WindowDisplayMetrics_0(...)   zero-alloc default 1x 60 Hz metrics
 * public   WindowDisplayMetrics_7(...)   3-layer constructor deriving scales
 *
 * --FUNCTIONS----------------------------
 * public   WindowDisplayMetrics_validate(...)       3-layer invariant validator
 * public   WindowDisplayMetrics_equals(...)         snapshot equality test
 * public   WindowDisplayMetrics_effectiveScale(...) mode-selected scale factor
 * public   WindowDisplayMetrics_uiToBacking(...)    UI units to backing px
 * public   WindowDisplayMetrics_backingToGlass(...) backing px to LCD glass px
 * public   WindowDisplayMetrics_uiToGlass(...)      3-layer round-trip to glass
 * private  floatNear(...)                           epsilon comparison helper
 *
 * --GETTERS------------------------------
 * public   WindowDisplayMetrics_logicalWidth(...)
 * public   WindowDisplayMetrics_logicalHeight(...)
 * public   WindowDisplayMetrics_glassWidth(...)
 * public   WindowDisplayMetrics_glassHeight(...)
 * public   WindowDisplayMetrics_backingWidth(...)
 * public   WindowDisplayMetrics_backingHeight(...)
 * public   WindowDisplayMetrics_osScale(...)
 * public   WindowDisplayMetrics_glassScale(...)
 * public   WindowDisplayMetrics_refreshHz(...)
 *
 * --SETTERS------------------------------
 * private  displayMetrics_setLayers(...)            populates all struct fields
 * ============================================================================
 */

static const f32 METRICS_EPSILON = 0.01f;

static bool floatNear(f32 a, f32 b, f32 eps)
{
    f32 d = fabsf(a - b);
    return d <= eps;
}

;;SETTER
static fn displayMetrics_setLayers(WindowDisplayMetrics *m,
                                   u32 logicalW, u32 logicalH,
                                   u32 glassW, u32 glassH,
                                   u32 backingW, u32 backingH,
                                   f32 osScale, f32 glassScale,
                                   f32 refreshHz)
{
    if(!m)
        return;

    (*m).logicalWidth = logicalW;
    (*m).logicalHeight = logicalH;
    (*m).glassWidth = glassW;
    (*m).glassHeight = glassH;
    (*m).backingWidth = backingW;
    (*m).backingHeight = backingH;
    (*m).osScale = osScale;
    (*m).glassScale = glassScale;
    (*m).refreshHz = refreshHz;
    (*m).edrMaxPotential = 1.0f;
    (*m).edrHeadroom = 1.0f;
}

;;CONSTRUCTOR
WindowDisplayMetrics WindowDisplayMetrics_0()
{
    WindowDisplayMetrics m;
    memset(&m, 0, sizeof(WindowDisplayMetrics));
    displayMetrics_setLayers(&m, 1u, 1u, 1u, 1u, 1u, 1u, 1.0f, 1.0f, 60.0f);
    return m;
}

;;CONSTRUCTOR
WindowDisplayMetrics WindowDisplayMetrics_7(u32 logicalW, u32 logicalH,
                                            u32 glassW, u32 glassH,
                                            u32 backingW, u32 backingH,
                                            f32 refreshHz)
{
    WindowDisplayMetrics m;
    memset(&m, 0, sizeof(WindowDisplayMetrics));

    f32 osScale = 1.0f;
    if(logicalW > 0u && backingW > 0u)
        osScale = (f32) backingW / (f32) logicalW;

    f32 glassScale = 1.0f;
    if(glassW > 0u && backingW > 0u)
        glassScale = (f32) backingW / (f32) glassW;

    f32 hz = refreshHz > 0.0f ? refreshHz : 60.0f;
    displayMetrics_setLayers(&m, logicalW, logicalH, glassW, glassH,
                             backingW, backingH, osScale, glassScale, hz);
    return m;
}

;;GETTER
u32 WindowDisplayMetrics_logicalWidth(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 0u;

    return (*metrics).logicalWidth;
}

;;GETTER
u32 WindowDisplayMetrics_logicalHeight(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 0u;

    return (*metrics).logicalHeight;
}

;;GETTER
u32 WindowDisplayMetrics_glassWidth(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 0u;

    return (*metrics).glassWidth;
}

;;GETTER
u32 WindowDisplayMetrics_glassHeight(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 0u;

    return (*metrics).glassHeight;
}

;;GETTER
u32 WindowDisplayMetrics_backingWidth(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 0u;

    return (*metrics).backingWidth;
}

;;GETTER
u32 WindowDisplayMetrics_backingHeight(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 0u;

    return (*metrics).backingHeight;
}

;;GETTER
f32 WindowDisplayMetrics_osScale(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 1.0f;

    return (*metrics).osScale;
}

;;GETTER
f32 WindowDisplayMetrics_glassScale(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 1.0f;

    return (*metrics).glassScale;
}

;;GETTER
f32 WindowDisplayMetrics_refreshHz(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 60.0f;

    return (*metrics).refreshHz;
}

;;GETTER
f32 WindowDisplayMetrics_edrMaxPotential(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 1.0f;

    return (*metrics).edrMaxPotential;
}

;;GETTER
f32 WindowDisplayMetrics_edrHeadroom(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return 1.0f;

    return (*metrics).edrHeadroom;
}

;;SETTER
fn WindowDisplayMetrics_setEDR(WindowDisplayMetrics *metrics,
                               f32 maxPotential, f32 headroom)
{
    if(!metrics)
        return;

    f32 safeMax = (isfinite(maxPotential) && maxPotential >= 1.0f) ? maxPotential : 1.0f;
    f32 safeCur = (isfinite(headroom) && headroom >= 1.0f) ? headroom : 1.0f;
    if(safeMax < safeCur)
        safeMax = safeCur;

    (*metrics).edrMaxPotential = safeMax;
    (*metrics).edrHeadroom = safeCur;
}

bool WindowDisplayMetrics_supportsHDR(const WindowDisplayMetrics *metrics)
{
    return WindowDisplayMetrics_edrMaxPotential(metrics) > 1.01f;
}

;;VALIDATOR
bool WindowDisplayMetrics_validate(const WindowDisplayMetrics *metrics)
{
    if(!metrics)
        return false;

    u32 lw = WindowDisplayMetrics_logicalWidth(metrics);
    u32 lh = WindowDisplayMetrics_logicalHeight(metrics);
    u32 gw = WindowDisplayMetrics_glassWidth(metrics);
    u32 gh = WindowDisplayMetrics_glassHeight(metrics);
    u32 bw = WindowDisplayMetrics_backingWidth(metrics);
    u32 bh = WindowDisplayMetrics_backingHeight(metrics);
    if(lw == 0u || lh == 0u || gw == 0u || gh == 0u || bw == 0u || bh == 0u)
        return false;

    f32 osScale = WindowDisplayMetrics_osScale(metrics);
    f32 glassScale = WindowDisplayMetrics_glassScale(metrics);
    f32 hz = WindowDisplayMetrics_refreshHz(metrics);
    if(!(osScale > 0.0f) || !(glassScale > 0.0f) || !(hz > 0.0f))
        return false;

    f32 expectedOs = (f32) bw / (f32) lw;
    f32 expectedGlass = (f32) bw / (f32) gw;
    if(!floatNear(osScale, expectedOs, METRICS_EPSILON))
        return false;

    if(!floatNear(glassScale, expectedGlass, METRICS_EPSILON))
        return false;

    f32 roundTrip = WindowDisplayMetrics_uiToGlass(metrics, 20.0f, true);
    if(!floatNear(roundTrip, 20.0f, METRICS_EPSILON))
        return false;

    return true;
}

bool WindowDisplayMetrics_equals(const WindowDisplayMetrics *a,
                                 const WindowDisplayMetrics *b)
{
    if(!a || !b)
        return false;

    if(WindowDisplayMetrics_logicalWidth(a) != WindowDisplayMetrics_logicalWidth(b))
        return false;

    if(WindowDisplayMetrics_logicalHeight(a) != WindowDisplayMetrics_logicalHeight(b))
        return false;

    if(WindowDisplayMetrics_glassWidth(a) != WindowDisplayMetrics_glassWidth(b))
        return false;

    if(WindowDisplayMetrics_glassHeight(a) != WindowDisplayMetrics_glassHeight(b))
        return false;

    if(WindowDisplayMetrics_backingWidth(a) != WindowDisplayMetrics_backingWidth(b))
        return false;

    if(WindowDisplayMetrics_backingHeight(a) != WindowDisplayMetrics_backingHeight(b))
        return false;

    if(!floatNear(WindowDisplayMetrics_osScale(a), WindowDisplayMetrics_osScale(b), 0.0005f))
        return false;

    if(!floatNear(WindowDisplayMetrics_glassScale(a), WindowDisplayMetrics_glassScale(b), 0.0005f))
        return false;

    if(!floatNear(WindowDisplayMetrics_refreshHz(a), WindowDisplayMetrics_refreshHz(b), 0.1f))
        return false;

    if(!floatNear(WindowDisplayMetrics_edrMaxPotential(a), WindowDisplayMetrics_edrMaxPotential(b), 0.01f))
        return false;

    if(!floatNear(WindowDisplayMetrics_edrHeadroom(a), WindowDisplayMetrics_edrHeadroom(b), 0.01f))
        return false;

    return true;
}

f32 WindowDisplayMetrics_effectiveScale(const WindowDisplayMetrics *metrics,
                                        bool scaleAgnostic)
{
    if(!metrics)
        return 1.0f;

    f32 s = scaleAgnostic
        ? WindowDisplayMetrics_glassScale(metrics)
        : WindowDisplayMetrics_osScale(metrics);
    if(!(s > 0.0f))
        return 1.0f;

    return s;
}

f32 WindowDisplayMetrics_uiToBacking(const WindowDisplayMetrics *metrics,
                                     f32 uiUnits, bool scaleAgnostic)
{
    f32 s = WindowDisplayMetrics_effectiveScale(metrics, scaleAgnostic);
    return uiUnits * s;
}

f32 WindowDisplayMetrics_backingToGlass(const WindowDisplayMetrics *metrics,
                                        f32 backingPx)
{
    if(!metrics)
        return backingPx;

    f32 glassScale = WindowDisplayMetrics_glassScale(metrics);
    if(!(glassScale > 0.0f))
        return backingPx;

    return backingPx / glassScale;
}

f32 WindowDisplayMetrics_uiToGlass(const WindowDisplayMetrics *metrics,
                                   f32 uiUnits, bool scaleAgnostic)
{
    f32 backingPx = WindowDisplayMetrics_uiToBacking(metrics, uiUnits, scaleAgnostic);
    return WindowDisplayMetrics_backingToGlass(metrics, backingPx);
}
