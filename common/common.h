#ifndef WINDOW_COMMON_COMMON_H
#define WINDOW_COMMON_COMMON_H

/**
 * common/common.h -- shared cross-platform value types and callback contracts
 * for graphvex/window platform implementations (MacOSWindow, Win32Window,
 * WaylandWindow) and darling/frame.
 *
 * Contains zero OS handles, zero platform-specific features (no macOS traffic
 * lights, no Win32 DWM, no Wayland XDG), and zero functions.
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
 * fn onMove              - window origin changed in physical pixels
 * fn onFocusChanged      - keyboard focus gained (true) or lost (false)
 * fn onOcclusionChanged  - window became visible (true) or occluded (false)
 * fn onMinimizedChanged  - window minimized (true) or restored (false)
 * fn onFullscreenChanged - window entered (true) or exited (false) fullscreen
 * fn onLiveResizeChanged - fired at handoffDepth 0 to 1 (true) and 1 to 0 (false)
 * fn onScreenChanged     - display scale or refresh Hz changed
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
    fn (*onMove)(any userdata, i32 x, i32 y);
    fn (*onFocusChanged)(any userdata, bool focused);
    fn (*onOcclusionChanged)(any userdata, bool visible);
    fn (*onMinimizedChanged)(any userdata, bool minimized);
    fn (*onFullscreenChanged)(any userdata, bool fullscreen);
    fn (*onLiveResizeChanged)(any userdata, bool inLiveResize);
    fn (*onScreenChanged)(any userdata, f32 displayScale, f32 refreshHz);
    fn (*onPointer)(any userdata, f32 xPx, f32 yPx, u32 buttonMask);
    fn (*onMouseButton)(any userdata, i32 button, bool down, f32 xPx, f32 yPx, u32 modifiers);
    fn (*onScroll)(any userdata, f32 xPx, f32 yPx, f32 dxPx, f32 dyPx, u32 modifiers);
    fn (*onZoom)(any userdata, f32 magnification);
    fn (*onKey)(any userdata, i32 keyCode, u32 modifiers, bool down, bool isRepeat);
    fn (*onText)(any userdata, string utf8Text);
    fn (*onTouch)(any userdata, u64 touchId, u32 phase, f32 xPx, f32 yPx);
} WindowEventCallbacks;

#endif
