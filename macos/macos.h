#ifndef WINDOW_MACOS_MACOS_H
#define WINDOW_MACOS_MACOS_H

/**
 * macos/macos.h -- private macOS AppKit window controller (MacOSWindow)
 * built over lifetime's bare Window handle.
 *
 * Follows the Public vs Private Visibility Law: every function carries the
 * private `macOSWindow_*` prefix because it is engine plumbing consumed by
 * darling's Frame via `#if defined(VEX_PLATFORM_APPLE)` and never directly
 * by end app developers.
 *
 * Owns:
 * - lifetime Window handle (when constructed via macOSWindow_0/3)
 * - AppKit NSWindow configuration (title, size, constraints, decoration,
 *   opacity, shadow, always-on-top, DRM, fullscreen, minimize, child stacking,
 *   cursor shapes/lock, cold display metrics)
 * - macOS traffic-light buttons (per-button enable/disable, per-button
 *   visibility with compact layout, full custom left-to-right ordering,
 *   custom top-left position, reset)
 * - Pre-mounted hidden NSVisualEffectView (blur), macOS 26+ NSGlassEffectView
 *   (liquid glass), flipped surface view, and dedicated CALayer
 * - Single-pass Thread-0 AppKit event pump, coalesced wakeups, vexspoke input
 *   ring routing, WindowEventCallbacks, and balanced live-resize/fullscreen
 *   handoffs
 */

#include "vex.h"
#include "lang/annotation.h"
#include "lifetime/window/window.h"
#include "graphvex/window/common/common.h"

;;CLASSNAME("MacOSTrafficLight")

/**
 * macOS standard window traffic-light buttons.
 *
 * MACOS_TRAFFIC_LIGHT_CLOSE    - red close button
 * MACOS_TRAFFIC_LIGHT_MINIMIZE - yellow miniaturize button
 * MACOS_TRAFFIC_LIGHT_ZOOM     - green zoom/fullscreen button
 */
typedef enum MacOSTrafficLight {
    MACOS_TRAFFIC_LIGHT_CLOSE    = 0,
    MACOS_TRAFFIC_LIGHT_MINIMIZE = 1,
    MACOS_TRAFFIC_LIGHT_ZOOM     = 2
} MacOSTrafficLight;

;;CLASSNAME("MacOSBackdropMode")

/**
 * macOS window backdrop composition mode.
 *
 * MACOS_BACKDROP_OPAQUE       - solid opaque window surface
 * MACOS_BACKDROP_TRANSPARENT  - clear transparent window with no backdrop view
 * MACOS_BACKDROP_BLUR         - NSVisualEffectView behind-window frosted blur
 * MACOS_BACKDROP_LIQUID_GLASS - macOS 26+ NSGlassEffectView (falls back to blur)
 */
typedef enum MacOSBackdropMode {
    MACOS_BACKDROP_OPAQUE       = 0,
    MACOS_BACKDROP_TRANSPARENT  = 1,
    MACOS_BACKDROP_BLUR         = 2,
    MACOS_BACKDROP_LIQUID_GLASS = 3
} MacOSBackdropMode;

;;CLASSNAME("MacOSBlurMaterial")

/**
 * macOS NSVisualEffectMaterial presets for MACOS_BACKDROP_BLUR.
 *
 * MACOS_BLUR_MATERIAL_HUD          - dark translucent HUD surface
 * MACOS_BLUR_MATERIAL_SIDEBAR      - standard sidebar vibrancy
 * MACOS_BLUR_MATERIAL_UNDER_WINDOW - under-window background vibrancy
 * MACOS_BLUR_MATERIAL_HEADER       - header view vibrancy
 * MACOS_BLUR_MATERIAL_POPOVER      - popover vibrancy
 */
typedef enum MacOSBlurMaterial {
    MACOS_BLUR_MATERIAL_HUD          = 0,
    MACOS_BLUR_MATERIAL_SIDEBAR      = 1,
    MACOS_BLUR_MATERIAL_UNDER_WINDOW = 2,
    MACOS_BLUR_MATERIAL_HEADER       = 3,
    MACOS_BLUR_MATERIAL_POPOVER      = 4
} MacOSBlurMaterial;

;;CLASSNAME("MacOSGlassStyle")

/**
 * macOS 26+ NSGlassEffectView style variants.
 *
 * MACOS_GLASS_STYLE_REGULAR - regular adaptive liquid glass
 * MACOS_GLASS_STYLE_CLEAR   - clear minimal liquid glass
 */
typedef enum MacOSGlassStyle {
    MACOS_GLASS_STYLE_REGULAR = 0,
    MACOS_GLASS_STYLE_CLEAR   = 1
} MacOSGlassStyle;

;;CLASSNAME("MacOSWindow")
CLASS(MacOSWindow);

/**
 * Constructs a MacOSWindow owning a default hidden lifetime Window (800x600).
 * @return allocated MacOSWindow handle from DumbWindow_arena(), or zeroed handle on failure
 */
MacOSWindow macOSWindow_0();

/**
 * Constructs a MacOSWindow wrapping a borrowed lifetime Window (or zeroed handle for
 * headless state-only usage). Does not destroy the borrowed Window.
 * @param window borrowed lifetime Window handle
 * @return allocated MacOSWindow handle from DumbWindow_arena(), or zeroed handle on failure
 */
MacOSWindow macOSWindow_1(Window window);

/**
 * Constructs a MacOSWindow owning a newly created lifetime Window.
 * @param title    UTF-8 window title (nullptr falls back to "vex")
 * @param widthPx  initial content width in physical pixels (<= 0 falls back to 800)
 * @param heightPx initial content height in physical pixels (<= 0 falls back to 600)
 * @return allocated MacOSWindow handle from DumbWindow_arena(), or zeroed handle on failure
 */
MacOSWindow macOSWindow_3(string title, i32 widthPx, i32 heightPx);

#define macOSWindow(...) CONSTRUCTOR_DISPATCH(macOSWindow, __VA_ARGS__)

/**
 * Detaches delegate, views, effects, and cursor lock, destroys the owned
 * lifetime Window (if owned), and frees MacOSWindow back to DumbWindow_arena().
 * @param win target MacOSWindow handle pointer (nullable)
 */
fn macOSWindow_destroy(MacOSWindow *win);

/**
 * Returns the bound lifetime Window handle, or zeroed handle.
 * @param win target MacOSWindow
 * @return borrowed lifetime Window
 */
Window macOSWindow_window(MacOSWindow win);

/**
 * Returns the underlying NSWindow pointer as any, or nullptr.
 * @param win target MacOSWindow
 * @return borrowed NSWindow pointer
 */
any macOSWindow_nativeHandle(MacOSWindow win);

/**
 * Sets the UTF-8 window title.
 * @param win   target MacOSWindow
 * @param title UTF-8 title string
 */
fn macOSWindow_setTitle(MacOSWindow win, string title);

/**
 * Returns the configured window title.
 * @param win target MacOSWindow
 * @return stored title string
 */
string macOSWindow_title(MacOSWindow win);

/**
 * Resizes the content area in physical pixels.
 * @param win      target MacOSWindow
 * @param widthPx  width in physical pixels (> 0)
 * @param heightPx height in physical pixels (> 0)
 */
fn macOSWindow_setSizePx(MacOSWindow win, i32 widthPx, i32 heightPx);

/**
 * Returns the configured content width in physical pixels.
 * @param win target MacOSWindow
 * @return width in pixels
 */
i32 macOSWindow_widthPx(MacOSWindow win);

/**
 * Returns the configured content height in physical pixels.
 * @param win target MacOSWindow
 * @return height in pixels
 */
i32 macOSWindow_heightPx(MacOSWindow win);

/**
 * Sets minimum content bounds in physical pixels (<= 0 clears).
 * @param win      target MacOSWindow
 * @param widthPx  minimum width in pixels
 * @param heightPx minimum height in pixels
 */
fn macOSWindow_setMinSizePx(MacOSWindow win, i32 widthPx, i32 heightPx);

/**
 * Sets maximum content bounds in physical pixels (<= 0 clears).
 * @param win      target MacOSWindow
 * @param widthPx  maximum width in pixels
 * @param heightPx maximum height in pixels
 */
fn macOSWindow_setMaxSizePx(MacOSWindow win, i32 widthPx, i32 heightPx);

/**
 * Sets the global window origin in physical pixels.
 * @param win target MacOSWindow
 * @param xPx global X origin
 * @param yPx global Y origin
 */
fn macOSWindow_setOrigin(MacOSWindow win, i32 xPx, i32 yPx);

/**
 * Returns the stored global X origin in physical pixels.
 * @param win target MacOSWindow
 * @return X origin
 */
i32 macOSWindow_originX(MacOSWindow win);

/**
 * Returns the stored global Y origin in physical pixels.
 * @param win target MacOSWindow
 * @return Y origin
 */
i32 macOSWindow_originY(MacOSWindow win);

/**
 * Shows or hides the window.
 * @param win     target MacOSWindow
 * @param visible true to show, false to hide
 */
fn macOSWindow_setVisible(MacOSWindow win, bool visible);

/**
 * Returns whether the window is marked visible.
 * @param win target MacOSWindow
 * @return true when visible
 */
bool macOSWindow_isVisible(MacOSWindow win);

/**
 * Brings the window to front and focuses it if acceptsKey is enabled.
 * @param win target MacOSWindow
 */
fn macOSWindow_focus(MacOSWindow win);

/**
 * Returns whether the window is currently the key/focused OS window.
 * @param win target MacOSWindow
 * @return true when focused
 */
bool macOSWindow_isFocused(MacOSWindow win);

/**
 * Controls whether the window may become the key window.
 * @param win        target MacOSWindow
 * @param acceptsKey true to allow key focus
 */
fn macOSWindow_setAcceptsKey(MacOSWindow win, bool acceptsKey);

/**
 * Returns whether the window accepts key focus.
 * @param win target MacOSWindow
 * @return true when key focus is allowed
 */
bool macOSWindow_acceptsKey(MacOSWindow win);

/**
 * Sets the window decoration mode (STANDARD, BORDERLESS, or NAKED) and
 * reapplies configured traffic-light state immediately afterward.
 * @param win  target MacOSWindow
 * @param mode requested WindowDecoration
 */
fn macOSWindow_setDecoration(MacOSWindow win, WindowDecoration mode);

/**
 * Returns the configured WindowDecoration mode.
 * @param win target MacOSWindow
 * @return active decoration mode
 */
WindowDecoration macOSWindow_decoration(MacOSWindow win);

/**
 * Enables or disables user resizing.
 * @param win       target MacOSWindow
 * @param resizable true to allow resizing
 */
fn macOSWindow_setResizable(MacOSWindow win, bool resizable);

/**
 * Returns whether user resizing is enabled.
 * @param win target MacOSWindow
 * @return true when resizable
 */
bool macOSWindow_isResizable(MacOSWindow win);

/**
 * Sets window alpha opacity clamped to [0.0, 1.0].
 * @param win     target MacOSWindow
 * @param opacity target alpha
 */
fn macOSWindow_setOpacity(MacOSWindow win, f32 opacity);

/**
 * Returns the configured opacity in [0.0, 1.0].
 * @param win target MacOSWindow
 * @return stored opacity
 */
f32 macOSWindow_opacity(MacOSWindow win);

/**
 * Sets whether the OS window surface is opaque.
 * @param win    target MacOSWindow
 * @param opaque true for opaque, false for compositor transparency
 */
fn macOSWindow_setOpaque(MacOSWindow win, bool opaque);

/**
 * Returns whether the window is configured opaque.
 * @param win target MacOSWindow
 * @return true when opaque
 */
bool macOSWindow_isOpaque(MacOSWindow win);

/**
 * Enables or disables the native OS drop shadow.
 * @param win    target MacOSWindow
 * @param shadow true to show shadow
 */
fn macOSWindow_setShadow(MacOSWindow win, bool shadow);

/**
 * Returns whether the native OS drop shadow is enabled.
 * @param win target MacOSWindow
 * @return true when shadow is enabled
 */
bool macOSWindow_hasShadow(MacOSWindow win);

/**
 * Keeps the window floating above normal windows when true.
 * @param win   target MacOSWindow
 * @param onTop true for floating level
 */
fn macOSWindow_setAlwaysOnTop(MacOSWindow win, bool onTop);

/**
 * Returns whether the window is floating always-on-top.
 * @param win target MacOSWindow
 * @return true when floating
 */
bool macOSWindow_isAlwaysOnTop(MacOSWindow win);

/**
 * Allows dragging the window by its background when true.
 * @param win     target MacOSWindow
 * @param movable true to enable background dragging
 */
fn macOSWindow_setMovableByBackground(MacOSWindow win, bool movable);

/**
 * Returns whether background dragging is enabled.
 * @param win target MacOSWindow
 * @return true when enabled
 */
bool macOSWindow_isMovableByBackground(MacOSWindow win);

/**
 * Enables or disables click-through (ignores mouse events when true).
 * @param win          target MacOSWindow
 * @param clickThrough true to pass clicks through
 */
fn macOSWindow_setClickThrough(MacOSWindow win, bool clickThrough);

/**
 * Returns whether click-through is enabled.
 * @param win target MacOSWindow
 * @return true when click-through is active
 */
bool macOSWindow_isClickThrough(MacOSWindow win);

/**
 * Controls screen-capture / sharing permission (DRM protection when false).
 * @param win     target MacOSWindow
 * @param allowed true to allow capture, false to block capture
 */
fn macOSWindow_setSharingAllowed(MacOSWindow win, bool allowed);

/**
 * Returns whether window capture sharing is allowed.
 * @param win target MacOSWindow
 * @return true when allowed
 */
bool macOSWindow_isSharingAllowed(MacOSWindow win);

/**
 * Enters or exits native macOS fullscreen.
 * @param win        target MacOSWindow
 * @param fullscreen true to enter, false to exit
 */
fn macOSWindow_setFullscreen(MacOSWindow win, bool fullscreen);

/**
 * Toggles native macOS fullscreen.
 * @param win target MacOSWindow
 */
fn macOSWindow_toggleFullscreen(MacOSWindow win);

/**
 * Returns whether the window is currently fullscreen.
 * @param win target MacOSWindow
 * @return true when fullscreen
 */
bool macOSWindow_isFullscreen(MacOSWindow win);

/**
 * Miniaturizes the window to the Dock.
 * @param win target MacOSWindow
 */
fn macOSWindow_minimize(MacOSWindow win);

/**
 * Restores a miniaturized window from the Dock.
 * @param win target MacOSWindow
 */
fn macOSWindow_restore(MacOSWindow win);

/**
 * Returns whether the window is currently miniaturized.
 * @param win target MacOSWindow
 * @return true when minimized
 */
bool macOSWindow_isMinimized(MacOSWindow win);

/**
 * Attaches a child MacOSWindow ordered above the parent.
 * @param parent parent MacOSWindow
 * @param child  child MacOSWindow
 */
fn macOSWindow_attachChild(MacOSWindow parent, MacOSWindow child);

/**
 * Detaches a previously attached child MacOSWindow from its parent.
 * @param parent parent MacOSWindow
 * @param child  child MacOSWindow
 */
fn macOSWindow_detachChild(MacOSWindow parent, MacOSWindow child);

/**
 * Sets the active OS pointer cursor shape.
 * @param win  target MacOSWindow
 * @param type requested WindowCursorType
 */
fn macOSWindow_setCursorType(MacOSWindow win, WindowCursorType type);

/**
 * Returns the configured WindowCursorType.
 * @param win target MacOSWindow
 * @return active cursor type
 */
WindowCursorType macOSWindow_cursorType(MacOSWindow win);

/**
 * Enables or disables FPS-style relative pointer lock.
 * @param win    target MacOSWindow
 * @param locked true to hide and lock pointer
 */
fn macOSWindow_setCursorLocked(MacOSWindow win, bool locked);

/**
 * Returns whether relative pointer lock is active.
 * @param win target MacOSWindow
 * @return true when locked
 */
bool macOSWindow_isCursorLocked(MacOSWindow win);

/**
 * Cold-refreshes cached backing scale factor and display refresh Hz from
 * NSScreen. Never called per-event on hot paths.
 * @param win target MacOSWindow
 */
fn macOSWindow_refreshDisplayMetrics(MacOSWindow win);

/**
 * Returns the cached Retina backing scale factor (e.g. 2.0f).
 * @param win target MacOSWindow
 * @return display scale factor
 */
f32 macOSWindow_displayScale(MacOSWindow win);

/**
 * Returns the cold-cached physical panel scale (currentBackingWidth /
 * nativePanelPixelWidth), compensating for macOS scaled Display presets
 * (e.g. More Space / Larger Text) so UI stays anchored to true physical LEDs.
 * @param win target MacOSWindow
 * @return physical scale multiplier (> 0.0f)
 */
f32 macOSWindow_physicalScale(MacOSWindow win);

/**
 * Returns the cold-cached 3-layer display scaling snapshot (Layer 1 OS
 * logical, Layer 2 physical LCD glass, Layer 3 backing IOSurface pixels).
 * @param win target MacOSWindow
 * @return cached WindowDisplayMetrics snapshot
 */
WindowDisplayMetrics macOSWindow_displayMetrics(MacOSWindow win);

/**
 * Returns the cached display refresh rate in Hz (e.g. 60.0f or 120.0f).
 * @param win target MacOSWindow
 * @return display refresh Hz
 */
f32 macOSWindow_refreshHz(MacOSWindow win);

/**
 * Returns the cold-cached maximum connected screen width in physical pixels
 * (used to pre-allocate a screen-sized IOSurface once with zero resize churn).
 * @param win target MacOSWindow
 * @return maximum screen width in pixels
 */
u32 macOSWindow_screenMaxWidthPx(MacOSWindow win);

/**
 * Returns the cold-cached maximum connected screen height in physical pixels
 * (used to pre-allocate a screen-sized IOSurface once with zero resize churn).
 * @param win target MacOSWindow
 * @return maximum screen height in pixels
 */
u32 macOSWindow_screenMaxHeightPx(MacOSWindow win);

/**
 * Enables or disables clicking a single macOS traffic-light button
 * (MACOS_TRAFFIC_LIGHT_CLOSE, MINIMIZE, or ZOOM). Disabled buttons remain
 * visible in greyed-out state unless also hidden via setTrafficLightVisible.
 * @param win     target MacOSWindow
 * @param light   traffic-light button selector
 * @param enabled true to enable interaction, false to disable
 */
fn macOSWindow_setTrafficLightEnabled(MacOSWindow win, MacOSTrafficLight light, bool enabled);

/**
 * Returns whether the given traffic-light button is enabled.
 * @param win   target MacOSWindow
 * @param light traffic-light button selector
 * @return true when enabled (false on null win or invalid light)
 */
bool macOSWindow_isTrafficLightEnabled(MacOSWindow win, MacOSTrafficLight light);

/**
 * Shows or hides a single macOS traffic-light button. Hidden buttons are
 * collapsed out of the horizontal run so remaining visible buttons stay
 * cleanly spaced in their configured left-to-right order.
 * @param win     target MacOSWindow
 * @param light   traffic-light button selector
 * @param visible true to show, false to hide
 */
fn macOSWindow_setTrafficLightVisible(MacOSWindow win, MacOSTrafficLight light, bool visible);

/**
 * Returns whether the given traffic-light button is visible.
 * @param win   target MacOSWindow
 * @param light traffic-light button selector
 * @return true when visible (false on null win or invalid light)
 */
bool macOSWindow_isTrafficLightVisible(MacOSWindow win, MacOSTrafficLight light);

/**
 * Sets the complete left-to-right order of all three traffic-light buttons
 * (for example: MINIMIZE, ZOOM, CLOSE for yellow-green-red). Rejects
 * duplicate or out-of-range button values without mutating state.
 * @param win    target MacOSWindow
 * @param first  button in leftmost slot 0
 * @param second button in middle slot 1
 * @param third  button in rightmost slot 2
 */
fn macOSWindow_setTrafficLightOrder(MacOSWindow win, MacOSTrafficLight first,
                                    MacOSTrafficLight second, MacOSTrafficLight third);

/**
 * Moves a single traffic-light button to slot index 0, 1, or 2 (left-to-right),
 * swapping with whichever button currently occupies that slot.
 * @param win       target MacOSWindow
 * @param light     button to move
 * @param slotIndex destination slot in 0..2
 */
fn macOSWindow_setTrafficLightIndex(MacOSWindow win, MacOSTrafficLight light, u32 slotIndex);

/**
 * Returns the left-to-right slot index (0..2) currently assigned to a button.
 * @param win   target MacOSWindow
 * @param light button to query
 * @return slot index in 0..2 (0 on null win or invalid light)
 */
u32 macOSWindow_trafficLightIndex(MacOSWindow win, MacOSTrafficLight light);

/**
 * Sets a custom top-left origin (in points from titlebar/content top-left)
 * for the traffic-light cluster. Rejects NaN/Inf.
 * @param win target MacOSWindow
 * @param x   custom X offset in points
 * @param y   custom Y offset in points
 */
fn macOSWindow_setTrafficLightPosition(MacOSWindow win, f32 x, f32 y);

/**
 * Reads the configured custom traffic-light cluster origin in points.
 * @param win  target MacOSWindow
 * @param outX receives X (optional)
 * @param outY receives Y (optional)
 */
fn macOSWindow_trafficLightPosition(MacOSWindow win, f32 *outX, f32 *outY);

/**
 * Resets all traffic-light buttons to system defaults: all enabled, all
 * visible, standard macOS order (CLOSE, MINIMIZE, ZOOM), and default origin.
 * @param win target MacOSWindow
 */
fn macOSWindow_resetTrafficLights(MacOSWindow win);

/**
 * Re-applies traffic-light enabled, visible, order, and position state onto
 * the live NSWindow buttons (called automatically after style/resize/fullscreen).
 * @param win target MacOSWindow
 */
fn macOSWindow_refreshTrafficLights(MacOSWindow win);

/**
 * Cold runtime probe: returns true when macOS 26+ NSGlassEffectView is present.
 * @return true when native Liquid Glass is available
 */
bool macOSWindow_hasLiquidGlass();

/**
 * Switches the window backdrop mode (zero subview add/remove churn; toggles
 * pre-mounted hidden NSVisualEffectView / NSGlassEffectView).
 * @param win  target MacOSWindow
 * @param mode requested MacOSBackdropMode
 */
fn macOSWindow_setBackdrop(MacOSWindow win, MacOSBackdropMode mode);

/**
 * Returns the configured MacOSBackdropMode.
 * @param win target MacOSWindow
 * @return active backdrop mode
 */
MacOSBackdropMode macOSWindow_backdrop(MacOSWindow win);

/**
 * Sets the NSVisualEffectMaterial preset for blur mode.
 * @param win      target MacOSWindow
 * @param material requested MacOSBlurMaterial
 */
fn macOSWindow_setBlurMaterial(MacOSWindow win, MacOSBlurMaterial material);

/**
 * Returns the configured MacOSBlurMaterial.
 * @param win target MacOSWindow
 * @return active blur material
 */
MacOSBlurMaterial macOSWindow_blurMaterial(MacOSWindow win);

/**
 * Sets the logical blur intensity radius hint (>= 0, rejects NaN/Inf).
 * @param win    target MacOSWindow
 * @param radius blur radius hint
 */
fn macOSWindow_setBlurRadius(MacOSWindow win, f32 radius);

/**
 * Returns the configured blur radius hint.
 * @param win target MacOSWindow
 * @return blur radius
 */
f32 macOSWindow_blurRadius(MacOSWindow win);

/**
 * Sets the macOS 26+ NSGlassEffectView style variant.
 * @param win   target MacOSWindow
 * @param style requested MacOSGlassStyle
 */
fn macOSWindow_setGlassStyle(MacOSWindow win, MacOSGlassStyle style);

/**
 * Returns the configured MacOSGlassStyle.
 * @param win target MacOSWindow
 * @return active glass style
 */
MacOSGlassStyle macOSWindow_glassStyle(MacOSWindow win);

/**
 * Sets the Liquid Glass corner radius in points (>= 0, rejects NaN/Inf).
 * @param win    target MacOSWindow
 * @param radius corner radius in points
 */
fn macOSWindow_setGlassCornerRadius(MacOSWindow win, f32 radius);

/**
 * Returns the configured Liquid Glass corner radius.
 * @param win target MacOSWindow
 * @return corner radius in points
 */
f32 macOSWindow_glassCornerRadius(MacOSWindow win);

/**
 * Sets the Liquid Glass tint color (packed RGBA8888, 0 clears tint).
 * @param win  target MacOSWindow
 * @param rgba packed RGBA8888 color
 */
fn macOSWindow_setGlassTint(MacOSWindow win, u32 rgba);

/**
 * Returns the configured Liquid Glass tint color.
 * @param win target MacOSWindow
 * @return packed RGBA8888 color
 */
u32 macOSWindow_glassTint(MacOSWindow win);

/**
 * Returns the dedicated IOSurface presentation CALayer, or nullptr.
 * @param win target MacOSWindow
 * @return borrowed CALayer handle
 */
any macOSWindow_surfaceLayer(MacOSWindow win);

/**
 * Returns the flipped surface host NSView, or nullptr.
 * @param win target MacOSWindow
 * @return borrowed NSView handle
 */
any macOSWindow_surfaceView(MacOSWindow win);

/**
 * Binds an IOSurfaceRef onto the dedicated surface CALayer with implicit
 * CoreAnimation actions disabled (zero [CATransaction flush]).
 * @param win       target MacOSWindow
 * @param iosurface IOSurfaceRef cast to any (nullptr clears contents)
 * @param widthPx   surface width in physical pixels
 * @param heightPx  surface height in physical pixels
 * @param scale     backing scale factor (<= 0 falls back to 1.0)
 */
fn macOSWindow_updateSurfaceLayer(MacOSWindow win, any iosurface,
                                  u32 widthPx, u32 heightPx, f32 scale);

/**
 * Registers or clears the caller's Thread-0 WindowEventCallbacks table.
 * @param win       target MacOSWindow
 * @param callbacks pointer to callbacks to copy (nullptr clears)
 */
fn macOSWindow_setCallbacks(MacOSWindow win, const WindowEventCallbacks *callbacks);

/**
 * Pure event-driven blocking wait on Thread 0: parks inside AppKit until at
 * least one OS event or macOSWindow_wake() arrives (0% CPU while idle), then
 * drains all remaining queued events in a single pass.
 * @return true if at least one event was processed
 */
bool macOSWindow_waitEvents();

/**
 * Single-pass Thread-0 AppKit event pump: waits up to timeoutNs for the first
 * event (0 = non-blocking) and drains all remaining queued events immediately.
 * @param timeoutNs maximum wait duration in nanoseconds (0 = poll)
 * @return true if at least one event was processed
 */
bool macOSWindow_pump(u64 timeoutNs);

/**
 * Non-blocking single-pass drain of all currently queued AppKit events.
 * @return true if at least one event was processed
 */
bool macOSWindow_pumpStep();

/**
 * Thread-safe coalesced wakeup of a blocked macOSWindow_pump call.
 */
fn macOSWindow_wake();

/**
 * Enables or pauses display-vsync CADisplayLink pacing on NSDefaultRunLoopMode
 * for smooth high-rate interactive presentation (60/120 Hz ProMotion). Paused
 * at 0% CPU when inactive.
 * @param win    target MacOSWindow
 * @param active true to run display-vsync callbacks, false to pause
 * @return true when a hardware CADisplayLink is actively driving vsync ticks
 */
bool macOSWindow_setVsyncActive(MacOSWindow win, bool active);

/**
 * Returns whether hardware display-vsync CADisplayLink pacing is active.
 * @param win target MacOSWindow
 * @return true when vsync pacing is active
 */
bool macOSWindow_isVsyncActive(MacOSWindow win);

/**
 * Returns true once the user or OS has requested window close (or Cmd+Q).
 * @param win target MacOSWindow
 * @return true when close has been latched
 */
bool macOSWindow_shouldClose(MacOSWindow win);

/**
 * Explicitly sets or clears the atomic close latch.
 * @param win         target MacOSWindow
 * @param shouldClose true to latch close
 */
fn macOSWindow_setShouldClose(MacOSWindow win, bool shouldClose);

/**
 * Enables or mutes keyboard, pointer, scroll, zoom, and touch forwarding.
 * @param win     target MacOSWindow
 * @param enabled true to forward input, false to mute
 */
fn macOSWindow_setInputEnabled(MacOSWindow win, bool enabled);

/**
 * Returns whether input forwarding is enabled.
 * @param win target MacOSWindow
 * @return true when input is enabled
 */
bool macOSWindow_isInputEnabled(MacOSWindow win);

/**
 * Increments the balanced resize/fullscreen handoff depth; fires
 * onLiveResizeChanged(true) on the 0 to 1 transition.
 * @param win target MacOSWindow
 */
fn macOSWindow_beginHandoff(MacOSWindow win);

/**
 * Decrements the balanced resize/fullscreen handoff depth (clamped at 0 on
 * underflow); fires onLiveResizeChanged(false) on the 1 to 0 transition.
 * @param win target MacOSWindow
 */
fn macOSWindow_endHandoff(MacOSWindow win);

/**
 * Read-only query: returns true while handoffDepth > 0.
 * @param win target MacOSWindow
 * @return true during live resize or fullscreen transition
 */
bool macOSWindow_isInLiveResize(MacOSWindow win);

/**
 * Read-only atomic mirror: true when the window is occluded.
 * @param win target MacOSWindow
 * @return true when occluded
 */
bool macOSWindow_isOccluded(MacOSWindow win);

/**
 * Read-only atomic mirror: true when the window has OS focus.
 * @param win target MacOSWindow
 * @return true when focused
 */
bool macOSWindow_isEventFocused(MacOSWindow win);

/**
 * Read-only atomic mirror: true when the window is minimized.
 * @param win target MacOSWindow
 * @return true when minimized
 */
bool macOSWindow_isEventMinimized(MacOSWindow win);

/**
 * Read-only atomic mirror: true when the window is fullscreen.
 * @param win target MacOSWindow
 * @return true when fullscreen
 */
bool macOSWindow_isEventFullscreen(MacOSWindow win);

/**
 * Read-only atomic mirror: true while entering or exiting native fullscreen.
 * @param win target MacOSWindow
 * @return true during fullscreen Space transition
 */
bool macOSWindow_isInFullscreenTransition(MacOSWindow win);

/**
 * Synchronizes the single shared focus-gated IOHIDManager live-key interrupt
 * thread with Key_liveWatchCount(). Starts lazily only when at least one live
 * key watcher is active and macOS Input Monitoring permission is already
 * granted; stops cleanly when Key_liveWatchCount() reaches zero.
 */
fn macOSWindow_syncLiveKeyHid();

#endif
