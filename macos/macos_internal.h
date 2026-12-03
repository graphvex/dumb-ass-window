#ifndef WINDOW_MACOS_MACOS_INTERNAL_H
#define WINDOW_MACOS_MACOS_INTERNAL_H

#include "vex.h"
#include "macos.h"

/**
 * Process-wide registry slot mapping a native NSWindow handle to its live
 * MacOSWindow controller for O(N) event routing and Cmd+Q broadcast.
 *
 * any nativeWindow - borrowed NSWindow pointer
 * MacOSWindow win  - borrowed live MacOSWindow handle
 */
typedef struct MacOSWindowSlot {
    any nativeWindow;
    MacOSWindow win;
} MacOSWindowSlot;

/**
 * Private internal state for MacOSWindow allocated from DumbWindow_arena().
 *
 * Window window                      - bound lifetime Window handle
 * bool ownsWindow                    - true when constructed via macOSWindow_0/3
 * u32 windowId                       - cached engine window ID from lifetime Window
 * utf8 title[256]                    - stored NUL-terminated UTF-8 title
 * i32 widthPx                        - configured content width in physical pixels
 * i32 heightPx                       - configured content height in physical pixels
 * i32 minWidthPx                     - minimum content width (0 = unset)
 * i32 minHeightPx                    - minimum content height (0 = unset)
 * i32 maxWidthPx                     - maximum content width (0 = unset)
 * i32 maxHeightPx                    - maximum content height (0 = unset)
 * i32 originX                        - global X origin in physical pixels
 * i32 originY                        - global Y origin in physical pixels
 * bool visible                       - visibility flag
 * bool acceptsKey                    - key focus gate
 * WindowDecoration decoration        - standard / borderless / naked mode
 * bool resizable                     - user resize gate
 * f32 opacity                        - alpha in [0.0, 1.0]
 * bool opaque                        - OS window opaque flag
 * bool shadow                        - OS drop shadow flag
 * bool alwaysOnTop                   - floating window level flag
 * bool movableByBackground           - background drag flag
 * bool clickThrough                  - mouse ignore flag
 * bool sharingAllowed                - capture/DRM flag
 * bool fullscreen                    - configured fullscreen flag
 * bool minimized                     - configured minimized flag
 * WindowCursorType cursorType        - active pointer cursor shape
 * bool cursorLocked                  - relative pointer lock state
 * f32 displayScale                   - cached backing scale factor
 * f32 physicalScale                  - cached backingWidth / nativePanelWidth
 * f32 refreshHz                      - cached display refresh Hz
 * WindowDisplayMetrics displayMetrics - cached 3-layer display scaling snapshot
 * u32 screenMaxWidthPx               - cached max display width in pixels
 * u32 screenMaxHeightPx              - cached max display height in pixels
 * bool trafficLightEnabled[3]        - per-button enabled flags (CLOSE, MINIMIZE, ZOOM)
 * bool trafficLightVisible[3]        - per-button visible flags (CLOSE, MINIMIZE, ZOOM)
 * u32 trafficLightOrder[3]           - slot 0..2 left-to-right button IDs
 * bool trafficLightHasCustomOrigin   - true when custom (x, y) origin is set
 * f32 trafficLightOriginX            - custom cluster X in points
 * f32 trafficLightOriginY            - custom cluster Y in points
 * bool trafficLightHasBaseline       - true once system default metrics are captured
 * f32 trafficLightDefaultOriginX     - captured native leftmost X in superview coords
 * f32 trafficLightDefaultOriginY     - captured native baseline Y in superview coords
 * f32 trafficLightDefaultStride      - captured horizontal stride in points
 * MacOSBackdropMode backdrop         - active backdrop mode
 * MacOSBlurMaterial blurMaterial     - active NSVisualEffectMaterial preset
 * f32 blurRadius                     - logical blur intensity hint
 * MacOSGlassStyle glassStyle         - active NSGlassEffectView style
 * f32 glassCornerRadius              - liquid glass corner radius in points
 * u32 glassTintRgba                  - packed RGBA8888 tint color
 * any effectBridge                   - owned AppKit backdrop + surface view bridge
 * any surfaceView                    - borrowed flipped MacOSSurfaceView
 * any surfaceLayer                   - borrowed dedicated IOSurface CALayer
 * WindowEventCallbacks callbacks     - copied caller callback table
 * any eventBridge                    - owned AppKit delegate + content view bridge
 * any contentView                    - borrowed flipped MacOSContentView
 * _Atomic bool shouldClose           - atomic close latch
 * _Atomic bool inputEnabled          - atomic input forwarding gate
 * _Atomic bool occluded              - atomic occlusion mirror
 * _Atomic bool eventFocused          - atomic focus mirror
 * _Atomic bool eventMinimized        - atomic minimized mirror
 * _Atomic bool eventFullscreen       - atomic fullscreen mirror
 * _Atomic bool fullscreenTransition  - true while entering or exiting fullscreen
 * _Atomic u32 handoffDepth           - refcounted live-resize / fullscreen handoff depth
 * u64 lastResizePaintNs              - monotonic ns timestamp of last synchronous resize paint
 * bool vsyncActive                   - true while hardware CADisplayLink vsync pacing is active
 */
struct MacOSWindowData {
    Window window;
    bool ownsWindow;
    u32 windowId;
    utf8 title[256];
    i32 widthPx;
    i32 heightPx;
    i32 minWidthPx;
    i32 minHeightPx;
    i32 maxWidthPx;
    i32 maxHeightPx;
    i32 originX;
    i32 originY;
    bool visible;
    bool acceptsKey;
    WindowDecoration decoration;
    bool resizable;
    f32 opacity;
    bool opaque;
    bool shadow;
    bool alwaysOnTop;
    bool movableByBackground;
    bool clickThrough;
    bool sharingAllowed;
    bool fullscreen;
    bool minimized;
    WindowCursorType cursorType;
    bool cursorLocked;
    f32 displayScale;
    f32 physicalScale;
    f32 refreshHz;
    WindowDisplayMetrics displayMetrics;
    u32 screenMaxWidthPx;
    u32 screenMaxHeightPx;
    bool trafficLightEnabled[3];
    bool trafficLightVisible[3];
    u32 trafficLightOrder[3];
    bool trafficLightHasCustomOrigin;
    f32 trafficLightOriginX;
    f32 trafficLightOriginY;
    bool trafficLightHasBaseline;
    f32 trafficLightDefaultOriginX;
    f32 trafficLightDefaultOriginY;
    f32 trafficLightDefaultStride;
    MacOSBackdropMode backdrop;
    MacOSBlurMaterial blurMaterial;
    f32 blurRadius;
    MacOSGlassStyle glassStyle;
    f32 glassCornerRadius;
    u32 glassTintRgba;
    any effectBridge;
    any surfaceView;
    any surfaceLayer;
    WindowEventCallbacks callbacks;
    any eventBridge;
    any contentView;
    _Atomic bool shouldClose;
    _Atomic bool inputEnabled;
    _Atomic bool occluded;
    _Atomic bool eventFocused;
    _Atomic bool eventMinimized;
    _Atomic bool eventFullscreen;
    _Atomic bool fullscreenTransition;
    _Atomic u32 handoffDepth;
    u64 lastResizePaintNs;
    bool vsyncActive;
};

/* Internal getters and setters used by macOS Cocoa sub-files */
u32 macOSWindow_windowId(MacOSWindow win);
bool macOSWindow_ownsWindow(MacOSWindow win);
i32 macOSWindow_minWidthPx(MacOSWindow win);
i32 macOSWindow_minHeightPx(MacOSWindow win);
i32 macOSWindow_maxWidthPx(MacOSWindow win);
i32 macOSWindow_maxHeightPx(MacOSWindow win);
u32 macOSWindow_trafficLightAtSlot(MacOSWindow win, u32 slot);
bool macOSWindow_trafficLightHasCustomOrigin(MacOSWindow win);
bool macOSWindow_trafficLightHasBaseline(MacOSWindow win);
f32 macOSWindow_trafficLightDefaultOriginX(MacOSWindow win);
f32 macOSWindow_trafficLightDefaultOriginY(MacOSWindow win);
f32 macOSWindow_trafficLightDefaultStride(MacOSWindow win);
fn macOSWindow_setTrafficLightBaseline(MacOSWindow win, f32 x, f32 y, f32 stride);
any macOSWindow_effectBridge(MacOSWindow win);
fn macOSWindow_setEffectBridge(MacOSWindow win, any bridge);
fn macOSWindow_setSurfaceHandles(MacOSWindow win, any view, any layer);
any macOSWindow_eventBridge(MacOSWindow win);
fn macOSWindow_setEventBridge(MacOSWindow win, any bridge);
any macOSWindow_contentView(MacOSWindow win);
fn macOSWindow_setContentView(MacOSWindow win, any view);
fn macOSWindow_setDisplayMetrics(MacOSWindow win, f32 scale, f32 refreshHz);
fn macOSWindow_setPhysicalScale(MacOSWindow win, f32 physicalScale);
bool macOSWindow_setDisplayMetricsSnapshot(MacOSWindow win, const WindowDisplayMetrics *metrics);
fn macOSWindow_setScreenMaxPx(MacOSWindow win, u32 maxW, u32 maxH);
fn macOSWindow_storeSizePx(MacOSWindow win, i32 widthPx, i32 heightPx);
fn macOSWindow_storeOrigin(MacOSWindow win, i32 xPx, i32 yPx);
fn macOSWindow_storeFullscreen(MacOSWindow win, bool fullscreen);
fn macOSWindow_storeFullscreenTransition(MacOSWindow win, bool inTransition);
fn macOSWindow_storeMinimized(MacOSWindow win, bool minimized);
fn macOSWindow_storeOccluded(MacOSWindow win, bool occluded);
fn macOSWindow_storeEventFocused(MacOSWindow win, bool focused);
u64 macOSWindow_lastResizePaintNs(MacOSWindow win);
fn macOSWindow_setLastResizePaintNs(MacOSWindow win, u64 ns);

/* Internal Thread-0 callback dispatchers */
bool macOSWindow_fireCloseRequested(MacOSWindow win);
fn macOSWindow_fireClosed(MacOSWindow win);
fn macOSWindow_fireResize(MacOSWindow win, u32 widthPx, u32 heightPx, f32 displayScale);
fn macOSWindow_fireResizePaint(MacOSWindow win, u32 widthPx, u32 heightPx, f32 displayScale);
fn macOSWindow_fireLiveResizeTick(MacOSWindow win);
fn macOSWindow_fireVsyncTick(MacOSWindow win);
fn macOSWindow_fireMove(MacOSWindow win, i32 x, i32 y);
fn macOSWindow_fireFocusChanged(MacOSWindow win, bool focused);
fn macOSWindow_fireOcclusionChanged(MacOSWindow win, bool visible);
fn macOSWindow_fireMinimizedChanged(MacOSWindow win, bool minimized);
fn macOSWindow_fireFullscreenChanged(MacOSWindow win, bool fullscreen);
fn macOSWindow_fireScreenChanged(MacOSWindow win, f32 displayScale, f32 refreshHz);
fn macOSWindow_fireScaleChanged(MacOSWindow win, const WindowDisplayMetrics *metrics);
fn macOSWindow_firePointer(MacOSWindow win, f32 xPx, f32 yPx, u32 buttonMask);
fn macOSWindow_fireMouseButton(MacOSWindow win, i32 button, bool down,
                               f32 xPx, f32 yPx, u32 modifiers);
fn macOSWindow_fireScroll(MacOSWindow win, f32 xPx, f32 yPx,
                          f32 dxPx, f32 dyPx, u32 modifiers);
fn macOSWindow_fireZoom(MacOSWindow win, f32 magnification);
fn macOSWindow_fireKey(MacOSWindow win, i32 keyCode, u32 modifiers, bool down, bool isRepeat);
fn macOSWindow_fireText(MacOSWindow win, string utf8Text);
fn macOSWindow_fireTouch(MacOSWindow win, u64 touchId, u32 phase, f32 xPx, f32 yPx);

/* Internal Cocoa sub-module hooks */
fn macOSWindow_cocoaApplyTitle(MacOSWindow win);
fn macOSWindow_cocoaApplySizePx(MacOSWindow win);
fn macOSWindow_cocoaApplyMinSizePx(MacOSWindow win);
fn macOSWindow_cocoaApplyMaxSizePx(MacOSWindow win);
fn macOSWindow_cocoaApplyOrigin(MacOSWindow win);
fn macOSWindow_cocoaApplyVisible(MacOSWindow win);
fn macOSWindow_cocoaFocus(MacOSWindow win);
bool macOSWindow_cocoaIsFocused(MacOSWindow win);
fn macOSWindow_cocoaApplyDecoration(MacOSWindow win);
fn macOSWindow_cocoaApplyResizable(MacOSWindow win);
fn macOSWindow_cocoaApplyOpacity(MacOSWindow win);
fn macOSWindow_cocoaApplyOpaque(MacOSWindow win);
fn macOSWindow_cocoaApplyShadow(MacOSWindow win);
fn macOSWindow_cocoaApplyAlwaysOnTop(MacOSWindow win);
fn macOSWindow_cocoaApplyMovableByBackground(MacOSWindow win);
fn macOSWindow_cocoaApplyClickThrough(MacOSWindow win);
fn macOSWindow_cocoaApplySharingAllowed(MacOSWindow win);
fn macOSWindow_cocoaApplyFullscreen(MacOSWindow win, bool fullscreen);
fn macOSWindow_cocoaToggleFullscreen(MacOSWindow win);
bool macOSWindow_cocoaIsFullscreen(MacOSWindow win);
fn macOSWindow_cocoaMinimize(MacOSWindow win);
fn macOSWindow_cocoaRestore(MacOSWindow win);
bool macOSWindow_cocoaIsMinimized(MacOSWindow win);
fn macOSWindow_cocoaAttachChild(MacOSWindow parent, MacOSWindow child);
fn macOSWindow_cocoaDetachChild(MacOSWindow parent, MacOSWindow child);
fn macOSWindow_cocoaApplyCursorType(MacOSWindow win);
fn macOSWindow_cocoaApplyCursorLocked(MacOSWindow win);
fn macOSWindow_cocoaDetachCursorLock(MacOSWindow win);
bool macOSWindow_cocoaRefreshDisplayMetrics(MacOSWindow win);

fn macOSWindow_cocoaRefreshTrafficLights(MacOSWindow win);

bool macOSWindow_cocoaHasLiquidGlass();
fn macOSWindow_cocoaEffectAttach(MacOSWindow win);
fn macOSWindow_cocoaEffectDetach(MacOSWindow win);
fn macOSWindow_cocoaEffectSync(MacOSWindow win);
fn macOSWindow_cocoaUpdateSurfaceLayer(MacOSWindow win, any iosurface,
                                       u32 widthPx, u32 heightPx, f32 scale);

fn macOSWindow_cocoaEventAttach(MacOSWindow win);
fn macOSWindow_cocoaEventDetach(MacOSWindow win);
bool macOSWindow_cocoaWaitEvents();
bool macOSWindow_cocoaPump(u64 timeoutNs);
bool macOSWindow_cocoaPumpStep();
fn macOSWindow_cocoaWake();
bool macOSWindow_cocoaSetVsyncActive(MacOSWindow win, bool active);

#endif
