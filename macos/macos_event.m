#define Rect MacTypes_Rect
#import <AppKit/AppKit.h>
#undef Rect

#include "vex.h"

#if defined(VEX_PLATFORM_APPLE)
#include "macos_internal.h"
#include "vexspoke/input/focus.h"
#include "vexspoke/input/key.h"
#include "vexspoke/input/mouse.h"
#include "vexspoke/input/touch.h"

#include <math.h>
#include <string.h>

;;PLATFORM_EXCLUSIVE("macOS")
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: MacOSWindow Events (graphvex/window/macos/macos_event.m)
 * ============================================================================
 * macOS AppKit event pump, flipped content view, and NSWindowDelegate backend
 * for MacOSWindow. Runs a single-pass Thread-0 event pump with coalesced
 * thread-safe wakeups, routes keyboard, pointer, scroll, zoom, and touch
 * events into both vexspoke input rings and WindowEventCallbacks without
 * holding any render lock, manages balanced live-resize and fullscreen
 * handoffs, and automatically refreshes custom traffic lights on resize and
 * fullscreen transitions.
 *
 * Owns zero NSTimer, zero [CATransaction flush], and zero render locks.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: MacOSWindow Events (macos/macos_event.m)
 * ============================================================================
 * AppKit delegate, flipped content view, process-wide window registry, and
 * single-pass Thread-0 event pump for MacOSWindow.
 *
 * --CONSTANTS----------------------------
 * private  const u32 MAX_WINDOW_SLOTS     maximum tracked live windows (64)
 * private  const u64 TAP_WINDOW_NANOS     default tap window (250 ms)
 * private  const u64 HOLD_WINDOW_NANOS    default touch hold window (350 ms)
 *
 * --FUNCTIONS----------------------------
 * private  macOSWindow_cocoaEventAttach(...) attaches view, delegate, registry
 * private  macOSWindow_cocoaEventDetach(...) detaches delegate and registry
 * private  macOSWindow_cocoaPump(...)        single-pass wait + drain pump
 * private  macOSWindow_cocoaPumpStep()       non-blocking single-pass drain
 * private  macOSWindow_cocoaWake()           thread-safe coalesced wakeup
 * ============================================================================
 */

static const u32 MAX_WINDOW_SLOTS = 64;
static const u64 TAP_WINDOW_NANOS = 250000000ULL;
static const u64 HOLD_WINDOW_NANOS = 350000000ULL;

static MacOSWindowSlot s_slots[64];
static _Atomic bool s_wakePending = false;
static bool s_appDelegateInstalled = false;

static any retainObj(id obj)
{
#if __has_feature(objc_arc)
    return (__bridge_retained any) obj;
#else
    return (any) [obj retain];
#endif
}

static fn releaseObj(any ptr)
{
    if(!ptr)
        return;

#if __has_feature(objc_arc)
    id dropped = (__bridge_transfer id) ptr;
    (discard) dropped;
#else
    [(id) ptr release];
#endif
}

static fn registerSlot(any nativeWin, MacOSWindow *win)
{
    if(!nativeWin || !win)
        return;

    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(s_slots[i].nativeWindow == nativeWin)
        {
            s_slots[i].win = win;
            return;
        }
    }

    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(!s_slots[i].nativeWindow)
        {
            s_slots[i].nativeWindow = nativeWin;
            s_slots[i].win = win;
            return;
        }
    }
}

static fn unregisterSlot(MacOSWindow *win)
{
    if(!win)
        return;

    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(s_slots[i].win == win)
        {
            s_slots[i].nativeWindow = nullptr;
            s_slots[i].win = nullptr;
        }
    }
}

static fn broadcastShouldClose()
{
    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(s_slots[i].win)
            macOSWindow_fireCloseRequested(s_slots[i].win);
    }
}

static u32 mapModifiers(NSEventModifierFlags flags)
{
    u32 mods = 0;
    if((flags & NSEventModifierFlagShift) != 0)
        mods |= 1U;

    if((flags & NSEventModifierFlagControl) != 0)
        mods |= 2U;

    if((flags & NSEventModifierFlagOption) != 0)
        mods |= 4U;

    if((flags & NSEventModifierFlagCommand) != 0)
        mods |= 8U;

    return mods;
}

static fn pointerPositionPx(NSView *view, NSEvent *event, f32 scale, f32 *outX, f32 *outY)
{
    NSPoint loc = [view convertPoint:[event locationInWindow] fromView:nil];
    if(outX)
        *outX = (f32) loc.x * scale;

    if(outY)
        *outY = (f32) loc.y * scale;
}

static fn triggerTitlebarDoubleClick(NSWindow *nsWin)
{
    if(!nsWin)
        return;

    NSString *action = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleActionOnDoubleClick"];
    if(action && [action isEqualToString:@"None"])
        return;

    if(action && [action isEqualToString:@"Minimize"])
    {
        [nsWin performMiniaturize:nil];
        return;
    }

    [nsWin performZoom:nil];
}

static bool isInNakedTitlebarStrip(NSView *view, NSWindow *nsWin, NSEvent *event)
{
    if(!view || !nsWin || !event)
        return false;

    NSPoint loc = [view convertPoint:[event locationInWindow] fromView:nil];
    CGFloat fullH = [view bounds].size.height;
    CGFloat layoutH = [nsWin contentLayoutRect].size.height;
    CGFloat titlebarH = fullH - layoutH;
    if(titlebarH < 24.0)
        titlebarH = 28.0;

    return loc.y >= 0.0 && loc.y <= titlebarH;
}

static fn fireSettledResizePaint(MacOSWindow *win, NSWindow *nsWin)
{
    if(!win || !nsWin)
        return;

    NSView *cv = [nsWin contentView];
    if(!cv)
        return;

    NSRect backing = [cv convertRectToBacking:[cv bounds]];
    u32 wPx = (u32) lround((d64) backing.size.width);
    u32 hPx = (u32) lround((d64) backing.size.height);
    if(wPx == 0 || hPx == 0)
        return;

    f32 scale = (f32) [nsWin backingScaleFactor];
    if(scale <= 0.0f)
        scale = macOSWindow_displayScale(win);

    macOSWindow_fireResize(win, wPx, hPx, scale);
    macOSWindow_fireResizePaint(win, wPx, hPx, scale);
}

@interface MacOSAppDelegate : NSObject <NSApplicationDelegate>
@end

@implementation MacOSAppDelegate

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*) sender
{
    (discard) sender;
    broadcastShouldClose();
    return NSTerminateCancel;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*) sender
{
    (discard) sender;
    return NO;
}

@end

static MacOSAppDelegate *s_appDelegate = nil;

static fn ensureAppDelegate()
{
    if(s_appDelegateInstalled)
        return;

    s_appDelegateInstalled = true;
    [NSApplication sharedApplication];
    if(![NSApp delegate])
    {
        s_appDelegate = [[MacOSAppDelegate alloc] init];
        [NSApp setDelegate:s_appDelegate];
    }
}

@interface MacOSContentView : NSView
@property (nonatomic, assign) MacOSWindow *owner;
@end

@implementation MacOSContentView

- (BOOL)isFlipped
{
    return YES;
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent*) event
{
    (discard) event;
    return YES;
}

- (fn)keyDown:(NSEvent*) event
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    i32 keyCode = (i32) [event keyCode];
    u32 mods = mapModifiers([event modifierFlags]);
    bool isRepeat = [event isARepeat] ? true : false;
    u32 wid = macOSWindow_windowId(win);

    Key_pushEvent(wid, keyCode, 1, TAP_WINDOW_NANOS);
    macOSWindow_fireKey(win, keyCode, mods, true, isRepeat);

    NSString *chars = [event characters];
    if(chars && [chars length] > 0)
    {
        string utf8Str = [chars UTF8String];
        if(utf8Str && utf8Str[0] != 0)
        {
            u32 codepoint = (u32) [chars characterAtIndex:0];
            if(codepoint >= 32 && codepoint != 127)
                Key_pushCharEvent(wid, codepoint);

            macOSWindow_fireText(win, utf8Str);
        }
    }
}

- (fn)keyUp:(NSEvent*) event
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    i32 keyCode = (i32) [event keyCode];
    u32 mods = mapModifiers([event modifierFlags]);
    u32 wid = macOSWindow_windowId(win);

    Key_pushEvent(wid, keyCode, 0, TAP_WINDOW_NANOS);
    macOSWindow_fireKey(win, keyCode, mods, false, false);
}

- (fn)flagsChanged:(NSEvent*) event
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    i32 keyCode = (i32) [event keyCode];
    u32 mods = mapModifiers([event modifierFlags]);
    macOSWindow_fireKey(win, keyCode, mods, mods != 0, false);
}

- (fn)dispatchPointerMove:(NSEvent*) event buttonMask:(u32)mask dragButton:(i32)dragBtn
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    f32 scale = macOSWindow_displayScale(win);
    f32 xPx = 0.0f;
    f32 yPx = 0.0f;
    pointerPositionPx(self, event, scale, &xPx, &yPx);

    u32 wid = macOSWindow_windowId(win);
    if(macOSWindow_isCursorLocked(win))
    {
        Mouse_pushMoveDeltaEvent(wid, (d64) [event deltaX] * (d64) scale,
                                 (d64) [event deltaY] * (d64) scale);
    }
    else if(dragBtn >= 0)
    {
        Mouse_pushDragEvent(wid, dragBtn, (d64) xPx, (d64) yPx);
    }
    else
    {
        Mouse_pushMoveEvent(wid, (d64) xPx, (d64) yPx);
    }

    macOSWindow_firePointer(win, xPx, yPx, mask);
}

- (fn)dispatchMouseButton:(NSEvent*) event button:(i32)button down:(bool)down
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    f32 scale = macOSWindow_displayScale(win);
    f32 xPx = 0.0f;
    f32 yPx = 0.0f;
    pointerPositionPx(self, event, scale, &xPx, &yPx);
    u32 mods = mapModifiers([event modifierFlags]);
    u32 wid = macOSWindow_windowId(win);

    Mouse_pushButtonEvent(wid, button, down ? 1 : 0, TAP_WINDOW_NANOS);
    macOSWindow_fireMouseButton(win, button, down, xPx, yPx, mods);
}

- (fn)mouseMoved:(NSEvent*) event
{
    [self dispatchPointerMove:event buttonMask:0 dragButton:-1];
}

- (fn)mouseDragged:(NSEvent*) event
{
    [self dispatchPointerMove:event buttonMask:1U dragButton:0];
}

- (fn)rightMouseDragged:(NSEvent*) event
{
    [self dispatchPointerMove:event buttonMask:2U dragButton:1];
}

- (fn)otherMouseDragged:(NSEvent*) event
{
    [self dispatchPointerMove:event buttonMask:4U dragButton:(i32) [event buttonNumber]];
}

- (fn)mouseDown:(NSEvent*) event
{
    MacOSWindow *win = self.owner;
    if(win && macOSWindow_decoration(win) == WINDOW_DECORATION_NAKED)
    {
        NSWindow *nsWin = [self window];
        if(isInNakedTitlebarStrip(self, nsWin, event))
        {
            if([event clickCount] >= 2)
            {
                triggerTitlebarDoubleClick(nsWin);
                return;
            }

            if([event clickCount] == 1)
            {
                [nsWin performWindowDragWithEvent:event];
                return;
            }
        }
    }

    [self dispatchMouseButton:event button:0 down:true];
}

- (fn)mouseUp:(NSEvent*) event
{
    [self dispatchMouseButton:event button:0 down:false];
}

- (fn)rightMouseDown:(NSEvent*) event
{
    [self dispatchMouseButton:event button:1 down:true];
}

- (fn)rightMouseUp:(NSEvent*) event
{
    [self dispatchMouseButton:event button:1 down:false];
}

- (fn)otherMouseDown:(NSEvent*) event
{
    [self dispatchMouseButton:event button:(i32) [event buttonNumber] down:true];
}

- (fn)otherMouseUp:(NSEvent*) event
{
    [self dispatchMouseButton:event button:(i32) [event buttonNumber] down:false];
}

- (fn)scrollWheel:(NSEvent*) event
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    f32 scale = macOSWindow_displayScale(win);
    f32 xPx = 0.0f;
    f32 yPx = 0.0f;
    pointerPositionPx(self, event, scale, &xPx, &yPx);

    f32 dx = (f32) [event scrollingDeltaX];
    f32 dy = (f32) [event scrollingDeltaY];
    if(![event hasPreciseScrollingDeltas])
    {
        dx *= 10.0f;
        dy *= 10.0f;
    }

    dx *= scale;
    dy *= scale;

    u32 mods = mapModifiers([event modifierFlags]);
    u32 wid = macOSWindow_windowId(win);
    Mouse_pushScrollEvent(wid, (d64) dx, (d64) dy);
    macOSWindow_fireScroll(win, xPx, yPx, dx, dy, mods);
}

- (fn)magnifyWithEvent:(NSEvent*) event
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    f32 mag = (f32) [event magnification];
    u32 wid = macOSWindow_windowId(win);
    Mouse_pushZoomEvent(wid, (d64) mag);
    macOSWindow_fireZoom(win, mag);
}

- (fn)dispatchTouches:(NSEvent*) event phaseMask:(NSTouchPhase)phaseMask phaseCode:(u32)code
{
    MacOSWindow *win = self.owner;
    if(!win || !macOSWindow_isInputEnabled(win))
        return;

    NSSet<NSTouch *> *touches = [event touchesMatchingPhase:phaseMask inView:self];
    u32 wid = macOSWindow_windowId(win);
    NSRect bounds = [self bounds];
    f32 scale = macOSWindow_displayScale(win);

    for(NSTouch *touch in touches)
    {
        u64 tid = (u64) [[touch identity] hash];
        NSPoint norm = [touch normalizedPosition];
        f32 xPx = (f32) (norm.x * bounds.size.width) * scale;
        f32 yPx = (f32) ((1.0 - norm.y) * bounds.size.height) * scale;
        Touch_pushTouchEvent(wid, (i32) (tid & 0x7FFFFFFFU), (i32) code,
                             (d64) xPx, (d64) yPx, 1.0, HOLD_WINDOW_NANOS);
        macOSWindow_fireTouch(win, tid, code, xPx, yPx);
    }
}

- (fn)touchesBeganWithEvent:(NSEvent*) event
{
    [self dispatchTouches:event phaseMask:NSTouchPhaseBegan phaseCode:1U];
}

- (fn)touchesMovedWithEvent:(NSEvent*) event
{
    [self dispatchTouches:event phaseMask:NSTouchPhaseMoved phaseCode:2U];
}

- (fn)touchesEndedWithEvent:(NSEvent*) event
{
    [self dispatchTouches:event phaseMask:NSTouchPhaseEnded phaseCode:3U];
}

- (fn)touchesCancelledWithEvent:(NSEvent*) event
{
    [self dispatchTouches:event phaseMask:NSTouchPhaseCancelled phaseCode:4U];
}

@end

@interface MacOSWindowDelegate : NSObject <NSWindowDelegate>
@property (nonatomic, assign) MacOSWindow *owner;
@end

@implementation MacOSWindowDelegate

- (BOOL)windowShouldClose:(NSWindow*) sender
{
    (discard) sender;
    MacOSWindow *win = self.owner;
    if(!win)
        return YES;

    return macOSWindow_fireCloseRequested(win) ? YES : NO;
}

- (fn)windowWillClose:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_fireClosed(win);
}

- (fn)windowWillStartLiveResize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_beginHandoff(win);
}

- (fn)windowDidEndLiveResize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_endHandoff(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

- (fn)windowDidResize:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win || !nsWin)
        return;

    NSView *cv = [nsWin contentView];
    NSRect backing = cv ? [cv convertRectToBacking:[cv bounds]] : NSZeroRect;
    f32 scale = (f32) [nsWin backingScaleFactor];
    if(scale <= 0.0f)
        scale = macOSWindow_displayScale(win);

    u32 wPx = (u32) lround((d64) backing.size.width);
    u32 hPx = (u32) lround((d64) backing.size.height);

    macOSWindow_cocoaRefreshTrafficLights(win);

    if((i32) wPx == macOSWindow_widthPx(win) && (i32) hPx == macOSWindow_heightPx(win))
        return;

    macOSWindow_fireResize(win, wPx, hPx, scale);
    macOSWindow_fireResizePaint(win, wPx, hPx, scale);
}

- (fn)windowDidMove:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win || !nsWin)
        return;

    f32 scale = macOSWindow_displayScale(win);
    NSRect frame = [nsWin frame];
    i32 xPx = (i32) lround((d64) frame.origin.x * (d64) scale);
    i32 yPx = (i32) lround((d64) frame.origin.y * (d64) scale);
    macOSWindow_fireMove(win, xPx, yPx);
}

- (fn)windowDidBecomeKey:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    Focus_set(macOSWindow_windowId(win));
    macOSWindow_fireFocusChanged(win, true);
}

- (fn)windowDidResignKey:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_fireFocusChanged(win, false);
}

- (fn)windowDidChangeOcclusionState:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win || !nsWin)
        return;

    bool visible = (([nsWin occlusionState] & NSWindowOcclusionStateVisible) != 0);
    macOSWindow_fireOcclusionChanged(win, visible);
}

- (fn)windowDidMiniaturize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_fireMinimizedChanged(win, true);
}

- (fn)windowDidDeminiaturize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_fireMinimizedChanged(win, false);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

- (fn)windowWillEnterFullScreen:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_storeFullscreenTransition(win, true);
    macOSWindow_beginHandoff(win);
}

- (fn)windowDidEnterFullScreen:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    macOSWindow_fireFullscreenChanged(win, true);
    fireSettledResizePaint(win, nsWin);
}

- (fn)windowDidFailToEnterFullScreen:(NSWindow*) window
{
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, window);
}

- (fn)windowWillExitFullScreen:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_storeFullscreenTransition(win, true);
    macOSWindow_beginHandoff(win);
}

- (fn)windowDidExitFullScreen:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    macOSWindow_fireFullscreenChanged(win, false);
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, nsWin);
}

- (fn)windowDidFailToExitFullScreen:(NSWindow*) window
{
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    fireSettledResizePaint(win, window);
}

- (fn)windowDidChangeBackingProperties:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_cocoaRefreshDisplayMetrics(win);
    macOSWindow_fireScreenChanged(win, macOSWindow_displayScale(win), macOSWindow_refreshHz(win));
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, nsWin);
}

- (fn)windowDidChangeScreen:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow *win = self.owner;
    if(!win)
        return;

    macOSWindow_cocoaRefreshDisplayMetrics(win);
    macOSWindow_fireScreenChanged(win, macOSWindow_displayScale(win), macOSWindow_refreshHz(win));
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, nsWin);
}

@end

@interface MacOSEventBridge : NSObject
@property (nonatomic, strong) MacOSContentView *contentView;
@property (nonatomic, strong) MacOSWindowDelegate *delegate;
@end

@implementation MacOSEventBridge
@end

fn macOSWindow_cocoaEventAttach(MacOSWindow *win)
{
    if(!win || macOSWindow_eventBridge(win))
        return;

    any handle = macOSWindow_nativeHandle(win);
    if(!handle)
        return;

    @autoreleasepool
    {
        ensureAppDelegate();
        NSWindow *nsWin = (__bridge NSWindow*) handle;
        NSRect contentRect = [[nsWin contentView] frame];

        MacOSContentView *view = [[MacOSContentView alloc] initWithFrame:contentRect];
        [view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
        [view setWantsLayer:YES];
        [view setAllowedTouchTypes:NSTouchTypeMaskIndirect];
        view.owner = win;
        [nsWin setContentView:view];
        [nsWin makeFirstResponder:view];
        [nsWin setAcceptsMouseMovedEvents:YES];

        MacOSWindowDelegate *del = [[MacOSWindowDelegate alloc] init];
        del.owner = win;
        [nsWin setDelegate:del];

        MacOSEventBridge *bridge = [[MacOSEventBridge alloc] init];
        bridge.contentView = view;
        bridge.delegate = del;

        macOSWindow_setContentView(win, (__bridge any) view);
        macOSWindow_setEventBridge(win, retainObj(bridge));
        registerSlot(handle, win);

#if !__has_feature(objc_arc)
        [view release];
        [del release];
        [bridge release];
#endif
    }
}

fn macOSWindow_cocoaEventDetach(MacOSWindow *win)
{
    if(!win)
        return;

    unregisterSlot(win);
    any rawBridge = macOSWindow_eventBridge(win);
    if(!rawBridge)
        return;

    @autoreleasepool
    {
        MacOSEventBridge *bridge = (__bridge MacOSEventBridge*) rawBridge;
        any handle = macOSWindow_nativeHandle(win);
        if(handle)
        {
            NSWindow *nsWin = (__bridge NSWindow*) handle;
            if([nsWin delegate] == bridge.delegate)
                [nsWin setDelegate:nil];
        }

        if(bridge.delegate)
            bridge.delegate.owner = nullptr;

        if(bridge.contentView)
            bridge.contentView.owner = nullptr;

        macOSWindow_setContentView(win, nullptr);
        macOSWindow_setEventBridge(win, nullptr);
        releaseObj(rawBridge);
    }
}

static bool pumpWithUntilDate(NSDate *untilDate)
{
    @autoreleasepool
    {
        ensureAppDelegate();
        bool processed = false;

        NSEvent *ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                         untilDate:untilDate
                                            inMode:NSDefaultRunLoopMode
                                           dequeue:YES];
        if(ev)
        {
            if([ev type] == NSEventTypeApplicationDefined)
            {
                atomic_store(&s_wakePending, false);
            }
            else
            {
                [NSApp sendEvent:ev];
            }

            processed = true;
        }

        while(true)
        {
            NSEvent *next = [NSApp nextEventMatchingMask:NSEventMaskAny
                                               untilDate:[NSDate distantPast]
                                                  inMode:NSDefaultRunLoopMode
                                                 dequeue:YES];
            if(!next)
                break;

            if([next type] == NSEventTypeApplicationDefined)
            {
                atomic_store(&s_wakePending, false);
            }
            else
            {
                [NSApp sendEvent:next];
            }

            processed = true;
        }

        [NSApp updateWindows];

        return processed;
    }
}

bool macOSWindow_cocoaWaitEvents()
{
    return pumpWithUntilDate([NSDate distantFuture]);
}

bool macOSWindow_cocoaPump(u64 timeoutNs)
{
    NSDate *untilDate = [NSDate distantPast];
    if(timeoutNs > 0)
        untilDate = [NSDate dateWithTimeIntervalSinceNow:(NSTimeInterval) timeoutNs / 1e9];

    return pumpWithUntilDate(untilDate);
}

bool macOSWindow_cocoaPumpStep()
{
    return macOSWindow_cocoaPump(0);
}

fn macOSWindow_cocoaWake()
{
    bool expected = false;
    if(!atomic_compare_exchange_strong(&s_wakePending, &expected, true))
        return;

    @autoreleasepool
    {
        if(!NSApp)
        {
            atomic_store(&s_wakePending, false);
            return;
        }

        NSEvent *wakeEvent = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                                location:NSZeroPoint
                                           modifierFlags:0
                                               timestamp:0
                                            windowNumber:0
                                                 context:nil
                                                 subtype:0
                                                   data1:0
                                                   data2:0];
        if(wakeEvent)
            [NSApp postEvent:wakeEvent atStart:NO];
    }
}

#endif
