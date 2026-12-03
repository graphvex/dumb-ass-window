#ifndef WINDOW_COMMON_COMMON_H
#define WINDOW_COMMON_COMMON_H

/**
 * common/common.h -- shared cross-platform value types, 3-layer display
 * scaling metrics, and callback contracts for graphvex/window platform
 * implementations (MacOSWindow, Win32Window, WaylandWindow) and darling/frame.
 *
 * Contains zero OS handles and zero platform-specific features (no macOS
 * traffic lights, no Win32 DWM, no Wayland XDG).
 */

#include "vex.h"
#include "lang/annotation.h"

;;CLASSNAME("WindowDecoration")

/**
 * Window chrome decoration mode shared across OS window backends.
 *
 * WINDOW_DECORATION_STANDARD   - standard OS title bar and native chrome
 * WINDOW_DECORATION_BORDERLESS - no OS title bar and no native chrome buttons
 * WINDOW_DECORATION_NAKED      - transparent full-size content keeping OS chrome
 */
typedef enum WindowDecoration {
    WINDOW_DECORATION_STANDARD   = 0,
    WINDOW_DECORATION_BORDERLESS = 1,
    WINDOW_DECORATION_NAKED      = 2
} WindowDecoration;

;;CLASSNAME("WindowCursorType")

/**
 * OS pointer cursor shapes shared across OS window backends.
 *
 * WINDOW_CURSOR_DEFAULT       - standard arrow pointer
 * WINDOW_CURSOR_IBEAM         - text selection I-beam
 * WINDOW_CURSOR_POINTING_HAND - interactive link/button hand
 * WINDOW_CURSOR_CROSSHAIR     - precision crosshair
 * WINDOW_CURSOR_RESIZE_EW     - horizontal resize arrows
 * WINDOW_CURSOR_RESIZE_NS     - vertical resize arrows
 * WINDOW_CURSOR_NOT_ALLOWED   - forbidden/no-drop indicator
 * WINDOW_CURSOR_HIDDEN        - hidden cursor
 */
typedef enum WindowCursorType {
    WINDOW_CURSOR_DEFAULT       = 0,
    WINDOW_CURSOR_IBEAM         = 1,
    WINDOW_CURSOR_POINTING_HAND = 2,
    WINDOW_CURSOR_CROSSHAIR     = 3,
    WINDOW_CURSOR_RESIZE_EW     = 4,
    WINDOW_CURSOR_RESIZE_NS     = 5,
    WINDOW_CURSOR_NOT_ALLOWED   = 6,
    WINDOW_CURSOR_HIDDEN        = 7
} WindowCursorType;

;;CLASSNAME("WindowDisplayMetrics")

/**
 * Three-layer display scaling snapshot describing the active monitor:
 * Layer 1 (software/OS logical space), Layer 2 (physical LCD glass panel),
 * and Layer 3 (backing IOSurface / framebuffer pixels), plus live EDR/HDR
 * headroom reported by the active display.
 *
 * u32 logicalWidth    - Layer 1 OS settings logical width (e.g. 1637 in More Space)
 * u32 logicalHeight   - Layer 1 OS settings logical height (e.g. 1024 in More Space)
 * u32 glassWidth      - Layer 2 physical LCD glass pixel width (e.g. 2408)
 * u32 glassHeight     - Layer 2 physical LCD glass pixel height (e.g. 1506)
 * u32 backingWidth    - Layer 3 backing IOSurface pixel width (e.g. 3274)
 * u32 backingHeight   - Layer 3 backing IOSurface pixel height (e.g. 2048)
 * f32 osScale         - backingWidth / logicalWidth (software OS scale)
 * f32 glassScale      - backingWidth / glassWidth (glass-to-backing ratio)
 * f32 refreshHz       - active monitor refresh rate in Hz
 * f32 edrMaxPotential - maximum potential EDR headroom (>= 1.0; > 1.0 means HDR capable)
 * f32 edrHeadroom     - current live EDR headroom (>= 1.0)
 */
typedef struct WindowDisplayMetrics {
    u32 logicalWidth;
    u32 logicalHeight;
    u32 glassWidth;
    u32 glassHeight;
    u32 backingWidth;
    u32 backingHeight;
    f32 osScale;
    f32 glassScale;
    f32 refreshHz;
    f32 edrMaxPotential;
    f32 edrHeadroom;
} WindowDisplayMetrics;

_Static_assert(sizeof(WindowDisplayMetrics) == 44, "WindowDisplayMetrics must hold all 3 layers and EDR headroom tightly packed");
_Static_assert(_Alignof(WindowDisplayMetrics) == 4, "WindowDisplayMetrics must stay 4-byte aligned");

/**
 * Constructs a zero-initialized default 1x WindowDisplayMetrics (60 Hz, SDR).
 * @return safe default WindowDisplayMetrics value
 */
WindowDisplayMetrics WindowDisplayMetrics_0();

/**
 * Constructs a 3-layer WindowDisplayMetrics snapshot from the three monitor
 * coordinate layers and computes osScale and glassScale automatically.
 * @param logicalW  Layer 1 OS logical width
 * @param logicalH  Layer 1 OS logical height
 * @param glassW    Layer 2 physical LCD glass pixel width
 * @param glassH    Layer 2 physical LCD glass pixel height
 * @param backingW  Layer 3 backing framebuffer pixel width
 * @param backingH  Layer 3 backing framebuffer pixel height
 * @param refreshHz active monitor refresh rate in Hz
 * @return populated WindowDisplayMetrics value
 */
WindowDisplayMetrics WindowDisplayMetrics_7(u32 logicalW, u32 logicalH,
                                            u32 glassW, u32 glassH,
                                            u32 backingW, u32 backingH,
                                            f32 refreshHz);

#define WindowDisplayMetrics(...) CONSTRUCTOR_DISPATCH(WindowDisplayMetrics, __VA_ARGS__)

/**
 * Stores live and maximum potential EDR/HDR headroom on a metrics snapshot.
 * Values below 1.0 are clamped to 1.0 (SDR reference white).
 * @param metrics      target display metrics snapshot
 * @param maxPotential maximum potential EDR component headroom
 * @param headroom     current live EDR component headroom
 */
fn WindowDisplayMetrics_setEDR(WindowDisplayMetrics *metrics,
                               f32 maxPotential, f32 headroom);

/**
 * Validates all 3-layer display scaling invariants (positive dimensions,
 * positive scales, osScale == backingW/logicalW, glassScale == backingW/glassW,
 * glass round-trip identity, and EDR headroom >= 1.0).
 * @param metrics display metrics snapshot to validate
 * @return true when all 3-layer invariants hold
 */
bool WindowDisplayMetrics_validate(const WindowDisplayMetrics *metrics);

/**
 * Returns true when two display metrics snapshots carry identical layer sizes,
 * scales, refresh rate, and EDR headroom within float epsilon.
 * @param a first display metrics snapshot
 * @param b second display metrics snapshot
 * @return true when snapshots are equal
 */
bool WindowDisplayMetrics_equals(const WindowDisplayMetrics *a,
                                 const WindowDisplayMetrics *b);

/**
 * Returns the effective UI-to-backing multiplier for the chosen mode:
 * glassScale when scaleAgnostic is true (UI units == physical LCD glass),
 * or osScale when scaleAgnostic is false (UI units == OS software scaling).
 * @param metrics       display metrics snapshot
 * @param scaleAgnostic true for physical LCD glass units, false for OS scaling
 * @return positive UI-to-backing scale factor
 */
f32 WindowDisplayMetrics_effectiveScale(const WindowDisplayMetrics *metrics,
                                        bool scaleAgnostic);

/**
 * Pass 1+2 conversion from UI units to Layer 3 backing IOSurface pixels.
 * @param metrics       display metrics snapshot
 * @param uiUnits       length in UI layout units
 * @param scaleAgnostic true for physical LCD glass units, false for OS scaling
 * @return length in backing IOSurface pixels
 */
f32 WindowDisplayMetrics_uiToBacking(const WindowDisplayMetrics *metrics,
                                     f32 uiUnits, bool scaleAgnostic);

/**
 * Pass 3 conversion from Layer 3 backing IOSurface pixels onto Layer 2
 * physical LCD glass pixels (matching the OS display hardware scaler).
 * @param metrics   display metrics snapshot
 * @param backingPx length in backing IOSurface pixels
 * @return length in physical LCD glass pixels
 */
f32 WindowDisplayMetrics_backingToGlass(const WindowDisplayMetrics *metrics,
                                        f32 backingPx);

/**
 * Full 3-layer round-trip from UI units through backing pixels onto physical
 * LCD glass pixels. When scaleAgnostic is true, uiToGlass(m, x, true) == x.
 * @param metrics       display metrics snapshot
 * @param uiUnits       length in UI layout units
 * @param scaleAgnostic true for physical LCD glass units, false for OS scaling
 * @return length in physical LCD glass pixels
 */
f32 WindowDisplayMetrics_uiToGlass(const WindowDisplayMetrics *metrics,
                                   f32 uiUnits, bool scaleAgnostic);

/**
 * Returns true when the display reports HDR/EDR capability (edrMaxPotential > 1.01).
 * @param metrics display metrics snapshot
 * @return true when HDR/EDR is supported
 */
bool WindowDisplayMetrics_supportsHDR(const WindowDisplayMetrics *metrics);

u32 WindowDisplayMetrics_logicalWidth(const WindowDisplayMetrics *metrics);
u32 WindowDisplayMetrics_logicalHeight(const WindowDisplayMetrics *metrics);
u32 WindowDisplayMetrics_glassWidth(const WindowDisplayMetrics *metrics);
u32 WindowDisplayMetrics_glassHeight(const WindowDisplayMetrics *metrics);
u32 WindowDisplayMetrics_backingWidth(const WindowDisplayMetrics *metrics);
u32 WindowDisplayMetrics_backingHeight(const WindowDisplayMetrics *metrics);
f32 WindowDisplayMetrics_osScale(const WindowDisplayMetrics *metrics);
f32 WindowDisplayMetrics_glassScale(const WindowDisplayMetrics *metrics);
f32 WindowDisplayMetrics_refreshHz(const WindowDisplayMetrics *metrics);
f32 WindowDisplayMetrics_edrMaxPotential(const WindowDisplayMetrics *metrics);
f32 WindowDisplayMetrics_edrHeadroom(const WindowDisplayMetrics *metrics);

;;CLASSNAME("WindowEventCallbacks")

/**
 * Caller-supplied Thread-0 callback table registered on an OS window.
 * Every callback pointer is optional (nullptr means ignored). Never invoked
 * while holding any render lock.
 *
 * any userdata           - opaque caller pointer forwarded to every callback
 * fn onCloseRequested    - return true to allow close, false to veto
 * fn onClosed            - window closed by OS or user
 * fn onResize            - content size changed in physical pixels and display scale
 * fn onResizePaint       - synchronous repaint hook during live resize
 * fn onLiveResizeTick    - vsync-paced stationary tick during live resize when size did not change
 * fn onVsyncTick         - display-vsync tick while interactive vsync demand is active
 * fn onMove              - window origin changed in physical pixels
 * fn onFocusChanged      - keyboard focus gained (true) or lost (false)
 * fn onOcclusionChanged  - window became visible (true) or occluded (false)
 * fn onMinimizedChanged  - window minimized (true) or restored (false)
 * fn onFullscreenChanged - window entered (true) or exited (false) fullscreen
 * fn onLiveResizeChanged - fired at handoffDepth 0 to 1 (true) and 1 to 0 (false)
 * fn onScreenChanged     - display scale or refresh Hz changed
 * fn onScaleChanged      - 3-layer display scaling metrics updated (OS preset, monitor, DPI)
 * fn onPointer           - pointer moved in top-left physical pixels + button mask
 * fn onMouseButton       - mouse button pressed/released at physical pixels
 * fn onScroll            - scroll delta in physical pixels + cursor position
 * fn onZoom              - trackpad pinch magnification delta
 * fn onKey               - keyboard key down/up with keyCode, modifiers, repeat
 * fn onText              - UTF-8 text input string
 * fn onTouch             - touch contact event (id, phase, normalized/pixel pos)
 */
typedef struct WindowEventCallbacks {
    any userdata;
    bool (*onCloseRequested)(any userdata);
    fn (*onClosed)(any userdata);
    fn (*onResize)(any userdata, u32 widthPx, u32 heightPx, f32 displayScale);
    fn (*onResizePaint)(any userdata, u32 widthPx, u32 heightPx, f32 displayScale);
    fn (*onLiveResizeTick)(any userdata);
    fn (*onVsyncTick)(any userdata);
    fn (*onMove)(any userdata, i32 x, i32 y);
    fn (*onFocusChanged)(any userdata, bool focused);
    fn (*onOcclusionChanged)(any userdata, bool visible);
    fn (*onMinimizedChanged)(any userdata, bool minimized);
    fn (*onFullscreenChanged)(any userdata, bool fullscreen);
    fn (*onLiveResizeChanged)(any userdata, bool inLiveResize);
    fn (*onScreenChanged)(any userdata, f32 displayScale, f32 refreshHz);
    fn (*onScaleChanged)(any userdata, const WindowDisplayMetrics *metrics);
    fn (*onPointer)(any userdata, f32 xPx, f32 yPx, u32 buttonMask);
    fn (*onMouseButton)(any userdata, i32 button, bool down, f32 xPx, f32 yPx, u32 modifiers);
    fn (*onScroll)(any userdata, f32 xPx, f32 yPx, f32 dxPx, f32 dyPx, u32 modifiers);
    fn (*onZoom)(any userdata, f32 magnification);
    fn (*onKey)(any userdata, i32 keyCode, u32 modifiers, bool down, bool isRepeat);
    fn (*onText)(any userdata, string utf8Text);
    fn (*onTouch)(any userdata, u64 touchId, u32 phase, f32 xPx, f32 yPx);
} WindowEventCallbacks;

#endif