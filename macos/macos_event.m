#define Rect MacTypes_Rect
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <IOKit/hid/IOHIDManager.h>
#import <IOKit/hid/IOHIDLib.h>
#import <IOKit/hidsystem/IOHIDLib.h>
#undef Rect

#include "vex.h"

#if defined(VEX_PLATFORM_APPLE)
#include "macos_internal.h"
#include "re/atomic/atomic.h"
#include "vexspoke/input/focus.h"
#include "vexspoke/input/key.h"
#include "vexspoke/input/mouse.h"
#include "vexspoke/input/touch.h"
#include "vexspoke/time/nanotime.h"

#include <mach/mach_time.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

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
static CFRunLoopObserverRef s_trackingEntryObserver = nullptr;
static bool s_trackingLinkActive = false;
static _Atomic u32 s_focusedWindowId = 0u;
static SpinLock s_hidLock = SPIN_LOCK_INIT;
static bool s_hidThreadRunning = false;
static _Atomic bool s_hidStopRequested = false;
static _Atomic bool s_hidLoopActive = false;
static CFRunLoopRef s_hidRunLoop = nullptr;
static thread s_hidThread;
static u32 s_machTimeNumer = 0u;
static u32 s_machTimeDenom = 1u;

static u64 convertUptimeNsToNanoTime(u64 hwUptimeNs)
{
    u64 nowUptimeNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    u64 nowNanoNs = NanoTime_now();
    if(hwUptimeNs == 0ULL)
        return nowNanoNs;

    if(nowUptimeNs >= hwUptimeNs)
    {
        u64 deltaNs = nowUptimeNs - hwUptimeNs;
        if(nowNanoNs >= deltaNs)
            return nowNanoNs - deltaNs;
    }

    return nowNanoNs;
}

static u64 eventHardwareTimeNs(NSEvent *event)
{
    if(!event)
        return NanoTime_now();

    d64 tsSec = (d64) [event timestamp];
    if(tsSec <= 0.0)
        return NanoTime_now();

    u64 hwUptimeNs = (u64) llround(tsSec * 1000000000.0);
    return convertUptimeNsToNanoTime(hwUptimeNs);
}

static i32 macOSKeyCodeToVex(u16 macKey)
{
    switch(macKey)
    {
        case 0:   return KEY_A;
        case 1:   return KEY_S;
        case 2:   return KEY_D;
        case 3:   return KEY_F;
        case 4:   return KEY_H;
        case 5:   return KEY_G;
        case 6:   return KEY_Z;
        case 7:   return KEY_X;
        case 8:   return KEY_C;
        case 9:   return KEY_V;
        case 11:  return KEY_B;
        case 12:  return KEY_Q;
        case 13:  return KEY_W;
        case 14:  return KEY_E;
        case 15:  return KEY_R;
        case 16:  return KEY_Y;
        case 17:  return KEY_T;
        case 18:  return KEY_NUM_1;
        case 19:  return KEY_NUM_2;
        case 20:  return KEY_NUM_3;
        case 21:  return KEY_NUM_4;
        case 22:  return KEY_NUM_6;
        case 23:  return KEY_NUM_5;
        case 24:  return KEY_EQUAL;
        case 25:  return KEY_NUM_9;
        case 26:  return KEY_NUM_7;
        case 27:  return KEY_MINUS;
        case 28:  return KEY_NUM_8;
        case 29:  return KEY_NUM_0;
        case 30:  return KEY_RIGHT_BRACKET;
        case 31:  return KEY_O;
        case 32:  return KEY_U;
        case 33:  return KEY_LEFT_BRACKET;
        case 34:  return KEY_I;
        case 35:  return KEY_P;
        case 36:  return KEY_ENTER;
        case 37:  return KEY_L;
        case 38:  return KEY_J;
        case 39:  return KEY_APOSTROPHE;
        case 40:  return KEY_K;
        case 41:  return KEY_SEMICOLON;
        case 42:  return KEY_BACKSLASH;
        case 43:  return KEY_COMMA;
        case 44:  return KEY_SLASH;
        case 45:  return KEY_N;
        case 46:  return KEY_M;
        case 47:  return KEY_PERIOD;
        case 48:  return KEY_TAB;
        case 49:  return KEY_SPACE;
        case 50:  return KEY_GRAVE_ACCENT;
        case 51:  return KEY_BACKSPACE;
        case 53:  return KEY_ESCAPE;
        case 54:  return KEY_RIGHT_SUPER;
        case 55:  return KEY_LEFT_SUPER;
        case 56:  return KEY_LEFT_SHIFT;
        case 57:  return KEY_CAPS_LOCK;
        case 58:  return KEY_LEFT_ALT;
        case 59:  return KEY_LEFT_CONTROL;
        case 60:  return KEY_RIGHT_SHIFT;
        case 61:  return KEY_RIGHT_ALT;
        case 62:  return KEY_RIGHT_CONTROL;
        case 63:  return KEY_FN;
        case 96:  return KEY_F5;
        case 97:  return KEY_F6;
        case 98:  return KEY_F7;
        case 99:  return KEY_F3;
        case 100: return KEY_F8;
        case 101: return KEY_F9;
        case 103: return KEY_F11;
        case 109: return KEY_F10;
        case 111: return KEY_F12;
        case 115: return KEY_HOME;
        case 116: return KEY_PAGE_UP;
        case 117: return KEY_DELETE;
        case 118: return KEY_F4;
        case 119: return KEY_END;
        case 120: return KEY_F2;
        case 121: return KEY_PAGE_DOWN;
        case 122: return KEY_F1;
        case 123: return KEY_LEFT;
        case 124: return KEY_RIGHT;
        case 125: return KEY_DOWN;
        case 126: return KEY_UP;
        default:  return (i32) macKey;
    }
}

static i32 hidUsageToVex(u32 usage)
{
    if(usage >= 0x04u && usage <= 0x1Du)
        return KEY_A + (i32) (usage - 0x04u);

    if(usage >= 0x1Eu && usage <= 0x26u)
        return KEY_NUM_1 + (i32) (usage - 0x1Eu);

    if(usage >= 0x3Au && usage <= 0x45u)
        return KEY_F1 + (i32) (usage - 0x3Au);

    switch(usage)
    {
        case 0x27u: return KEY_NUM_0;
        case 0x28u: return KEY_ENTER;
        case 0x29u: return KEY_ESCAPE;
        case 0x2Au: return KEY_BACKSPACE;
        case 0x2Bu: return KEY_TAB;
        case 0x2Cu: return KEY_SPACE;
        case 0x2Du: return KEY_MINUS;
        case 0x2Eu: return KEY_EQUAL;
        case 0x2Fu: return KEY_LEFT_BRACKET;
        case 0x30u: return KEY_RIGHT_BRACKET;
        case 0x31u: return KEY_BACKSLASH;
        case 0x33u: return KEY_SEMICOLON;
        case 0x34u: return KEY_APOSTROPHE;
        case 0x35u: return KEY_GRAVE_ACCENT;
        case 0x36u: return KEY_COMMA;
        case 0x37u: return KEY_PERIOD;
        case 0x38u: return KEY_SLASH;
        case 0x39u: return KEY_CAPS_LOCK;
        case 0x49u: return KEY_INSERT;
        case 0x4Au: return KEY_HOME;
        case 0x4Bu: return KEY_PAGE_UP;
        case 0x4Cu: return KEY_DELETE;
        case 0x4Du: return KEY_END;
        case 0x4Eu: return KEY_PAGE_DOWN;
        case 0x4Fu: return KEY_RIGHT;
        case 0x50u: return KEY_LEFT;
        case 0x51u: return KEY_DOWN;
        case 0x52u: return KEY_UP;
        case 0xE0u: return KEY_LEFT_CONTROL;
        case 0xE1u: return KEY_LEFT_SHIFT;
        case 0xE2u: return KEY_LEFT_ALT;
        case 0xE3u: return KEY_LEFT_SUPER;
        case 0xE4u: return KEY_RIGHT_CONTROL;
        case 0xE5u: return KEY_RIGHT_SHIFT;
        case 0xE6u: return KEY_RIGHT_ALT;
        case 0xE7u: return KEY_RIGHT_SUPER;
        default:    return -1;
    }
}

static bool modifierKeyIsDown(i32 vexKey, NSEventModifierFlags flags)
{
    if(vexKey == KEY_LEFT_SHIFT || vexKey == KEY_RIGHT_SHIFT)
        return (flags & NSEventModifierFlagShift) != 0;

    if(vexKey == KEY_LEFT_CONTROL || vexKey == KEY_RIGHT_CONTROL)
        return (flags & NSEventModifierFlagControl) != 0;

    if(vexKey == KEY_LEFT_ALT || vexKey == KEY_RIGHT_ALT)
        return (flags & NSEventModifierFlagOption) != 0;

    if(vexKey == KEY_LEFT_SUPER || vexKey == KEY_RIGHT_SUPER)
        return (flags & NSEventModifierFlagCommand) != 0;

    if(vexKey == KEY_CAPS_LOCK)
        return (flags & NSEventModifierFlagCapsLock) != 0;

    if(vexKey == KEY_FN)
        return (flags & NSEventModifierFlagFunction) != 0;

    return false;
}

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

static fn registerSlot(any nativeWin, MacOSWindow win)
{
    if(!nativeWin || !win.pointer || win.pointer == FREED)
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

static fn unregisterSlot(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    MacOSWindow empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(s_slots[i].win.pointer == win.pointer)
        {
            s_slots[i].nativeWindow = nullptr;
            s_slots[i].win = empty;
        }
    }
}

static fn broadcastShouldClose()
{
    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(s_slots[i].win.pointer && s_slots[i].win.pointer != FREED)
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

static fn fireSettledResizePaint(MacOSWindow win, NSWindow *nsWin)
{
    if(!win.pointer || win.pointer == FREED || !nsWin)
        return;

    NSView *cv = [nsWin contentView];
    if(!cv)
        return;

    NSRect bounds = [cv bounds];
    NSRect backing = [cv convertRectToBacking:bounds];
    u32 wPx = (u32) lround((d64) backing.size.width);
    u32 hPx = (u32) lround((d64) backing.size.height);
    if(wPx == 0 || hPx == 0)
        return;

    f32 scale = bounds.size.width > 0.0
        ? (f32) (backing.size.width / bounds.size.width)
        : macOSWindow_displayScale(win);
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
@property (nonatomic, assign) MacOSWindow owner;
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    i32 keyCode = macOSKeyCodeToVex([event keyCode]);
    u32 mods = mapModifiers([event modifierFlags]);
    bool isRepeat = [event isARepeat] ? true : false;
    u32 wid = macOSWindow_windowId(win);
    u64 hwNs = eventHardwareTimeNs(event);

    Key_pushEventAt(wid, keyCode, KEY_ACTION_DOWN, TAP_WINDOW_NANOS, hwNs);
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    i32 keyCode = macOSKeyCodeToVex([event keyCode]);
    u32 mods = mapModifiers([event modifierFlags]);
    u32 wid = macOSWindow_windowId(win);
    u64 hwNs = eventHardwareTimeNs(event);

    Key_pushEventAt(wid, keyCode, KEY_ACTION_UP, TAP_WINDOW_NANOS, hwNs);
    macOSWindow_fireKey(win, keyCode, mods, false, false);
}

- (fn)flagsChanged:(NSEvent*) event
{
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    i32 keyCode = macOSKeyCodeToVex([event keyCode]);
    NSEventModifierFlags flags = [event modifierFlags];
    u32 mods = mapModifiers(flags);
    bool down = modifierKeyIsDown(keyCode, flags);
    u32 wid = macOSWindow_windowId(win);
    u64 hwNs = eventHardwareTimeNs(event);

    Key_pushEventAt(wid, keyCode, down ? KEY_ACTION_DOWN : KEY_ACTION_UP,
                    TAP_WINDOW_NANOS, hwNs);
    macOSWindow_fireKey(win, keyCode, mods, down, false);
}

- (fn)dispatchPointerMove:(NSEvent*) event buttonMask:(u32)mask dragButton:(i32)dragBtn
{
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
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
    MacOSWindow win = self.owner;
    if(win.pointer && win.pointer != FREED && macOSWindow_decoration(win) == WINDOW_DECORATION_NAKED)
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
        return;

    f32 mag = (f32) [event magnification];
    u32 wid = macOSWindow_windowId(win);
    Mouse_pushZoomEvent(wid, (d64) mag);
    macOSWindow_fireZoom(win, mag);
}

- (fn)dispatchTouches:(NSEvent*) event phaseMask:(NSTouchPhase)phaseMask phaseCode:(u32)code
{
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !macOSWindow_isInputEnabled(win))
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
@property (nonatomic, assign) MacOSWindow owner;
@property (nonatomic, strong) CADisplayLink *liveResizeDisplayLink;
@property (nonatomic, assign) bool vsyncRequested;
- (fn)resumeTrackingDisplayLink:(NSWindow*) nsWin;
- (bool)setVsyncActive:(bool)active forWindow:(NSWindow*) nsWin;
- (fn)pauseTrackingDisplayLink;
- (fn)stopLiveResizeDisplayLink;
@end

@implementation MacOSWindowDelegate

- (fn)resumeTrackingDisplayLink:(NSWindow*) nsWin
{
    if(!nsWin)
        return;

    if(self.liveResizeDisplayLink)
    {
        if([self.liveResizeDisplayLink isPaused])
            [self.liveResizeDisplayLink setPaused:NO];

        return;
    }

    if(@available(macOS 14.0, *))
    {
        if([nsWin respondsToSelector:@selector(displayLinkWithTarget:selector:)])
        {
            CADisplayLink *link = [nsWin displayLinkWithTarget:self
                                                      selector:@selector(onLiveResizeDisplayLink:)];
            if(link)
            {
                self.liveResizeDisplayLink = link;
                [link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSDefaultRunLoopMode];
                [link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSEventTrackingRunLoopMode];
                [link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSModalPanelRunLoopMode];
            }
        }
    }
}

- (bool)setVsyncActive:(bool)active forWindow:(NSWindow*) nsWin
{
    self.vsyncRequested = active;
    if(active)
    {
        [self resumeTrackingDisplayLink:nsWin];
        return self.liveResizeDisplayLink != nil;
    }

    MacOSWindow win = self.owner;
    bool inResize = (win.pointer && win.pointer != FREED) && macOSWindow_isInLiveResize(win);
    if(!s_trackingLinkActive && !inResize)
    {
        if(self.liveResizeDisplayLink && ![self.liveResizeDisplayLink isPaused])
            [self.liveResizeDisplayLink setPaused:YES];
    }

    return false;
}

- (fn)pauseTrackingDisplayLink
{
    if(self.vsyncRequested)
        return;

    if(self.liveResizeDisplayLink && ![self.liveResizeDisplayLink isPaused])
        [self.liveResizeDisplayLink setPaused:YES];
}

- (fn)stopLiveResizeDisplayLink
{
    self.vsyncRequested = false;
    if(self.liveResizeDisplayLink)
    {
        [self.liveResizeDisplayLink invalidate];
        self.liveResizeDisplayLink = nil;
    }
}

;;INTENTION("Unified Thread-0 display-vsync callback. In tracking/live-resize modes yields when setFrameSize: already painted this vsync and fires onLiveResizeTick; in NSDefaultRunLoopMode fires onVsyncTick only if explicitly requested.")
- (fn)onLiveResizeDisplayLink:(CADisplayLink*) link
{
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    bool inResize = macOSWindow_isInLiveResize(win);
    if(s_trackingLinkActive || inResize)
    {
        if(inResize)
        {
            any rawSurfView = macOSWindow_surfaceView(win);
            NSView *surfView = rawSurfView ? (__bridge NSView*) rawSurfView : nil;
            if(surfView)
            {
                NSRect backing = [surfView convertRectToBacking:[surfView bounds]];
                u32 wPx = (u32) lround((d64) backing.size.width);
                u32 hPx = (u32) lround((d64) backing.size.height);
                if((i32) wPx != macOSWindow_widthPx(win) || (i32) hPx != macOSWindow_heightPx(win))
                    return;
            }
        }

        u64 nowNs = NanoTime_now();
        u64 lastPaintNs = macOSWindow_lastResizePaintNs(win);
        d64 intervalSec = (d64) [link targetTimestamp] - (d64) [link timestamp];
        if(intervalSec < 0.004 || intervalSec > 0.025)
        {
            f32 hz = macOSWindow_refreshHz(win);
            intervalSec = hz > 1.0f ? (1.0 / (d64) hz) : (1.0 / 60.0);
        }

        u64 guardNs = (u64) llround(intervalSec * 750000000.0);
        if(lastPaintNs > 0ULL && nowNs > lastPaintNs && (nowNs - lastPaintNs) < guardNs)
            return;

        macOSWindow_fireLiveResizeTick(win);
        return;
    }

    if(self.vsyncRequested)
        macOSWindow_fireVsyncTick(win);
}

- (BOOL)windowShouldClose:(NSWindow*) sender
{
    (discard) sender;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return YES;

    return macOSWindow_fireCloseRequested(win) ? YES : NO;
}

- (fn)windowWillClose:(NSNotification*) notification
{
    (discard) notification;
    [self stopLiveResizeDisplayLink];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 wid = macOSWindow_windowId(win);
    u32 expected = wid;
    atomic_compare_exchange_strong(&s_focusedWindowId, &expected, 0u);
    macOSWindow_fireClosed(win);
}

- (fn)windowWillStartLiveResize:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_beginHandoff(win);
    s_trackingLinkActive = true;
    [self resumeTrackingDisplayLink:nsWin];
}

- (fn)windowDidEndLiveResize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_endHandoff(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

- (fn)windowDidResize:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !nsWin)
        return;

    NSView *cv = [nsWin contentView];
    NSRect bounds = cv ? [cv bounds] : NSZeroRect;
    NSRect backing = cv ? [cv convertRectToBacking:bounds] : NSZeroRect;
    f32 scale = bounds.size.width > 0.0
        ? (f32) (backing.size.width / bounds.size.width)
        : macOSWindow_displayScale(win);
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !nsWin)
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
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 wid = macOSWindow_windowId(win);
    atomic_store(&s_focusedWindowId, wid);
    Focus_set(wid);
    macOSWindow_fireFocusChanged(win, true);
}

- (fn)windowDidResignKey:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 wid = macOSWindow_windowId(win);
    u32 expected = wid;
    atomic_compare_exchange_strong(&s_focusedWindowId, &expected, 0u);
    macOSWindow_fireFocusChanged(win, false);
}

- (fn)windowDidChangeOcclusionState:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED || !nsWin)
        return;

    bool visible = (([nsWin occlusionState] & NSWindowOcclusionStateVisible) != 0);
    macOSWindow_fireOcclusionChanged(win, visible);
}

- (fn)windowDidMiniaturize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_fireMinimizedChanged(win, true);
}

- (fn)windowDidDeminiaturize:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_fireMinimizedChanged(win, false);
    macOSWindow_cocoaRefreshTrafficLights(win);
}

- (fn)windowWillEnterFullScreen:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreenTransition(win, true);
    macOSWindow_beginHandoff(win);
}

- (fn)windowDidEnterFullScreen:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    macOSWindow_fireFullscreenChanged(win, true);
    fireSettledResizePaint(win, nsWin);
}

- (fn)windowDidFailToEnterFullScreen:(NSWindow*) window
{
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, window);
}

- (fn)windowWillExitFullScreen:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreenTransition(win, true);
    macOSWindow_beginHandoff(win);
}

- (fn)windowDidExitFullScreen:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    macOSWindow_fireFullscreenChanged(win, false);
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, nsWin);
}

- (fn)windowDidFailToExitFullScreen:(NSWindow*) window
{
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    macOSWindow_storeFullscreenTransition(win, false);
    macOSWindow_endHandoff(win);
    fireSettledResizePaint(win, window);
}

- (fn)windowDidChangeBackingProperties:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    (discard) macOSWindow_cocoaRefreshDisplayMetrics(win);
    WindowDisplayMetrics snap = macOSWindow_displayMetrics(win);
    macOSWindow_fireScaleChanged(win, &snap);
    macOSWindow_fireScreenChanged(win, macOSWindow_displayScale(win), macOSWindow_refreshHz(win));
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, nsWin);
}

- (fn)windowDidChangeScreen:(NSNotification*) notification
{
    NSWindow *nsWin = (NSWindow*) [notification object];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    [self stopLiveResizeDisplayLink];
    (discard) macOSWindow_cocoaRefreshDisplayMetrics(win);
    WindowDisplayMetrics snap = macOSWindow_displayMetrics(win);
    macOSWindow_fireScaleChanged(win, &snap);
    macOSWindow_fireScreenChanged(win, macOSWindow_displayScale(win), macOSWindow_refreshHz(win));
    macOSWindow_cocoaRefreshTrafficLights(win);
    fireSettledResizePaint(win, nsWin);
}

- (fn)screenParametersDidChange:(NSNotification*) notification
{
    (discard) notification;
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    if(!macOSWindow_cocoaRefreshDisplayMetrics(win))
        return;

    WindowDisplayMetrics snap = macOSWindow_displayMetrics(win);
    macOSWindow_fireScaleChanged(win, &snap);
    macOSWindow_fireScreenChanged(win, macOSWindow_displayScale(win), macOSWindow_refreshHz(win));
    macOSWindow_cocoaRefreshTrafficLights(win);
    any handle = macOSWindow_nativeHandle(win);
    NSWindow *nsWin = handle ? (__bridge NSWindow*) handle : nil;
    fireSettledResizePaint(win, nsWin);
}

@end

@interface MacOSEventBridge : NSObject
@property (nonatomic, strong) MacOSContentView *contentView;
@property (nonatomic, strong) MacOSWindowDelegate *delegate;
@end

@implementation MacOSEventBridge
@end

static fn resumeAllTrackingDisplayLinks()
{
    if(s_trackingLinkActive)
        return;

    s_trackingLinkActive = true;
    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        MacOSWindow win = s_slots[i].win;
        if(!win.pointer || win.pointer == FREED)
            continue;

        any rawBridge = macOSWindow_eventBridge(win);
        any rawWin = s_slots[i].nativeWindow;
        if(!rawBridge || !rawWin)
            continue;

        MacOSEventBridge *bridge = (__bridge MacOSEventBridge*) rawBridge;
        NSWindow *nsWin = (__bridge NSWindow*) rawWin;
        if(bridge.delegate)
            [bridge.delegate resumeTrackingDisplayLink:nsWin];
    }
}

static fn pauseAllTrackingDisplayLinks()
{
    if(!s_trackingLinkActive)
        return;

    s_trackingLinkActive = false;
    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        MacOSWindow win = s_slots[i].win;
        if(!win.pointer || win.pointer == FREED || macOSWindow_isInLiveResize(win))
            continue;

        any rawBridge = macOSWindow_eventBridge(win);
        if(!rawBridge)
            continue;

        MacOSEventBridge *bridge = (__bridge MacOSEventBridge*) rawBridge;
        if(bridge.delegate)
            [bridge.delegate pauseTrackingDisplayLink];
    }
}

static fn trackingEntryObserverCb(CFRunLoopObserverRef observer, CFRunLoopActivity activity, any info)
{
    (discard) observer;
    (discard) activity;
    (discard) info;

    resumeAllTrackingDisplayLinks();
}

static fn ensureTrackingObserver()
{
    if(s_trackingEntryObserver)
        return;

    CFRunLoopObserverContext ctx;
    memset(&ctx, 0, sizeof(CFRunLoopObserverContext));
    s_trackingEntryObserver = CFRunLoopObserverCreate(
        kCFAllocatorDefault,
        kCFRunLoopEntry,
        true,
        0,
        trackingEntryObserverCb,
        &ctx);
    if(s_trackingEntryObserver)
    {
        CFRunLoopRef mainLoop = CFRunLoopGetMain();
        CFRunLoopAddObserver(mainLoop, s_trackingEntryObserver,
                             (__bridge CFRunLoopMode) NSEventTrackingRunLoopMode);
        CFRunLoopAddObserver(mainLoop, s_trackingEntryObserver,
                             (__bridge CFRunLoopMode) NSModalPanelRunLoopMode);
    }
}

static fn maybeRemoveTrackingObserver()
{
    if(!s_trackingEntryObserver)
        return;

    for(u32 i = 0; i < MAX_WINDOW_SLOTS; i++)
    {
        if(s_slots[i].win.pointer && s_slots[i].win.pointer != FREED)
            return;
    }

    CFRunLoopObserverInvalidate(s_trackingEntryObserver);
    CFRelease(s_trackingEntryObserver);
    s_trackingEntryObserver = nullptr;
    s_trackingLinkActive = false;
}

fn macOSWindow_cocoaEventAttach(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED || macOSWindow_eventBridge(win))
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
        [[NSNotificationCenter defaultCenter]
            addObserver:del
               selector:@selector(screenParametersDidChange:)
                   name:NSApplicationDidChangeScreenParametersNotification
                 object:nil];

        MacOSEventBridge *bridge = [[MacOSEventBridge alloc] init];
        bridge.contentView = view;
        bridge.delegate = del;

        macOSWindow_setContentView(win, (__bridge any) view);
        macOSWindow_setEventBridge(win, retainObj(bridge));
        registerSlot(handle, win);
        ensureTrackingObserver();

#if !__has_feature(objc_arc)
        [view release];
        [del release];
        [bridge release];
#endif
    }
}

fn macOSWindow_cocoaEventDetach(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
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

        MacOSWindow empty;
        empty.id = 0u;
        empty.pointer = nullptr;

        if(bridge.delegate)
        {
            [bridge.delegate stopLiveResizeDisplayLink];
            [[NSNotificationCenter defaultCenter] removeObserver:bridge.delegate];
            bridge.delegate.owner = empty;
        }

        if(bridge.contentView)
            bridge.contentView.owner = empty;

        macOSWindow_setContentView(win, nullptr);
        macOSWindow_setEventBridge(win, nullptr);
        releaseObj(rawBridge);
        maybeRemoveTrackingObserver();
    }
}

static bool pumpWithUntilDate(NSDate *untilDate)
{
    @autoreleasepool
    {
        ensureAppDelegate();
        pauseAllTrackingDisplayLinks();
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

        atomic_store(&s_wakePending, false);
        [NSApp updateWindows];
        pauseAllTrackingDisplayLinks();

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

bool macOSWindow_cocoaSetVsyncActive(MacOSWindow win, bool active)
{
    if(!win.pointer || win.pointer == FREED)
        return false;

    any rawBridge = macOSWindow_eventBridge(win);
    any handle = macOSWindow_nativeHandle(win);
    if(!rawBridge || !handle)
        return false;

    @autoreleasepool
    {
        MacOSEventBridge *bridge = (__bridge MacOSEventBridge*) rawBridge;
        NSWindow *nsWin = (__bridge NSWindow*) handle;
        if(!bridge.delegate)
            return false;

        return [bridge.delegate setVsyncActive:active forWindow:nsWin];
    }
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

static fn hidInputValueCallback(any context, IOReturn result, any sender, IOHIDValueRef value)
{
    (discard) context;
    (discard) result;
    (discard) sender;

    if(!value)
        return;

    u32 wid = atomic_load(&s_focusedWindowId);
    if(wid == 0u)
        return;

    IOHIDElementRef elem = IOHIDValueGetElement(value);
    if(!elem)
        return;

    if(IOHIDElementGetUsagePage(elem) != kHIDPage_KeyboardOrKeypad)
        return;

    u32 usage = (u32) IOHIDElementGetUsage(elem);
    i32 vexKey = hidUsageToVex(usage);
    if(vexKey < 0 || !Key_isLiveWatched(vexKey))
        return;

    bool down = (IOHIDValueGetIntegerValue(value) != 0);
    u64 rawTicks = IOHIDValueGetTimeStamp(value);
    u64 hwUptimeNs = 0ULL;
    if(rawTicks > 0ULL && s_machTimeDenom > 0u)
        hwUptimeNs = (rawTicks * (u64) s_machTimeNumer) / (u64) s_machTimeDenom;

    u64 hwNs = convertUptimeNsToNanoTime(hwUptimeNs);
    Key_emitLiveEvent(wid, vexKey, down, hwNs, true);
}

static any hidReaderMain(any arg)
{
    (discard) arg;

    @autoreleasepool
    {
        mach_timebase_info_data_t tb;
        mach_timebase_info(&tb);
        if(tb.denom > 0u)
        {
            s_machTimeNumer = (u32) tb.numer;
            s_machTimeDenom = (u32) tb.denom;
        }

        IOHIDManagerRef mgr = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
        if(!mgr)
        {
            atomic_store(&s_hidLoopActive, false);
            return nullptr;
        }

        NSDictionary *kbdMatch = @{
            @(kIOHIDDeviceUsagePageKey): @(kHIDPage_GenericDesktop),
            @(kIOHIDDeviceUsageKey): @(kHIDUsage_GD_Keyboard)
        };
        NSDictionary *keypadMatch = @{
            @(kIOHIDDeviceUsagePageKey): @(kHIDPage_GenericDesktop),
            @(kIOHIDDeviceUsageKey): @(kHIDUsage_GD_Keypad)
        };
        NSArray *matches = @[kbdMatch, keypadMatch];
        IOHIDManagerSetDeviceMatchingMultiple(mgr, (__bridge CFArrayRef) matches);
        IOHIDManagerRegisterInputValueCallback(mgr, hidInputValueCallback, nullptr);

        CFRunLoopRef loop = CFRunLoopGetCurrent();
        IOHIDManagerScheduleWithRunLoop(mgr, loop, kCFRunLoopDefaultMode);

        IOReturn openRc = IOHIDManagerOpen(mgr, kIOHIDOptionsTypeNone);
        if(openRc != kIOReturnSuccess)
        {
            IOHIDManagerUnscheduleFromRunLoop(mgr, loop, kCFRunLoopDefaultMode);
            CFRelease(mgr);
            atomic_store(&s_hidLoopActive, false);
            return nullptr;
        }

        SpinLock_lock(&s_hidLock);
        s_hidRunLoop = loop;
        SpinLock_unlock(&s_hidLock);

        Key_setRawHidActive(true);
        atomic_store(&s_hidLoopActive, true);

        while(!atomic_load(&s_hidStopRequested))
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.25, false);

        Key_setRawHidActive(false);

        SpinLock_lock(&s_hidLock);
        s_hidRunLoop = nullptr;
        SpinLock_unlock(&s_hidLock);

        IOHIDManagerUnscheduleFromRunLoop(mgr, loop, kCFRunLoopDefaultMode);
        IOHIDManagerClose(mgr, kIOHIDOptionsTypeNone);
        CFRelease(mgr);
        atomic_store(&s_hidLoopActive, false);
    }

    return nullptr;
}

fn macOSWindow_syncLiveKeyHid()
{
    u32 watchCount = Key_liveWatchCount();

    SpinLock_lock(&s_hidLock);
    if(watchCount > 0u)
    {
        if(!s_hidThreadRunning)
        {
            IOHIDAccessType access = IOHIDCheckAccess(kIOHIDRequestTypeListenEvent);
            if(access == kIOHIDAccessTypeGranted)
            {
                atomic_store(&s_hidStopRequested, false);
                if(pthread_create(&s_hidThread, nullptr, hidReaderMain, nullptr) == 0)
                    s_hidThreadRunning = true;
            }
        }
        SpinLock_unlock(&s_hidLock);
        return;
    }

    if(!s_hidThreadRunning)
    {
        SpinLock_unlock(&s_hidLock);
        return;
    }

    atomic_store(&s_hidStopRequested, true);
    CFRunLoopRef loop = s_hidRunLoop;
    if(loop)
        CFRunLoopStop(loop);

    thread th = s_hidThread;
    s_hidThreadRunning = false;
    SpinLock_unlock(&s_hidLock);

    u64 deadlineNs = NanoTime_now() + 250000000ULL;
    while(atomic_load(&s_hidLoopActive) && NanoTime_now() < deadlineNs)
        usleep(1000);

    if(!atomic_load(&s_hidLoopActive))
        pthread_join(th, nullptr);
    else
        pthread_detach(th);
}

#endif
