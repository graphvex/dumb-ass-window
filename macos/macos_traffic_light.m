#define Rect MacTypes_Rect
#import <AppKit/AppKit.h>
#undef Rect

#include "vex.h"

#if defined(VEX_PLATFORM_APPLE)
#include "macos_internal.h"

;;PLATFORM_EXCLUSIVE("macOS")
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: MacOSTrafficLight (graphvex/window/macos/macos_traffic_light.m)
 * ============================================================================
 * Dedicated AppKit traffic-light controller for MacOSWindow. Manages the three
 * standard macOS window buttons (Close, Miniaturize, Zoom) on an NSWindow:
 * per-button enable/disable ([btn setEnabled:]), per-button visibility with
 * automatic horizontal compaction, full custom left-to-right ordering (e.g.
 * yellow, green, red), and custom top-left header positioning.
 *
 * Captures the window's native AppKit baseline origin and button stride on
 * first layout so reordering works cleanly inside both STANDARD and NAKED
 * titlebars without drifting across resizes or decoration toggles.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: MacOSWindow Traffic Lights (macos/macos_traffic_light.m)
 * ============================================================================
 * Applies MacOSWindow traffic-light state onto AppKit NSWindow standard
 * buttons with zero allocation and zero timer/flush churn.
 *
 * --FUNCTIONS----------------------------
 * private  macOSWindow_cocoaRefreshTrafficLights(...) applies enabled, visible,
 *                                                     order, and position
 * private  resolveStandardButton(...)                 maps MacOSTrafficLight to NSButton
 * private  captureBaselineIfNeeded(...)               records native origin and stride
 * ============================================================================
 */

static NSWindowButton mapButtonKind(u32 lightId)
{
    if(lightId == (u32) MACOS_TRAFFIC_LIGHT_MINIMIZE)
        return NSWindowMiniaturizeButton;

    if(lightId == (u32) MACOS_TRAFFIC_LIGHT_ZOOM)
        return NSWindowZoomButton;

    return NSWindowCloseButton;
}

static NSButton *resolveStandardButton(NSWindow *nsWin, u32 lightId)
{
    if(!nsWin)
        return nil;

    return [nsWin standardWindowButton:mapButtonKind(lightId)];
}

;;INTENTION("captures AppKit native slot 0 origin and stride once before custom reordering so standard titlebar reordering stays aligned across resizes")
static fn captureBaselineIfNeeded(MacOSWindow win, NSWindow *nsWin)
{
    if(!win.pointer || win.pointer == FREED || !nsWin || macOSWindow_trafficLightHasBaseline(win))
        return;

    NSButton *closeBtn = [nsWin standardWindowButton:NSWindowCloseButton];
    NSButton *minBtn = [nsWin standardWindowButton:NSWindowMiniaturizeButton];
    if(!closeBtn)
        return;

    NSRect closeFrame = [closeBtn frame];
    f32 stride = 20.0f;

    if(minBtn)
    {
        NSRect minFrame = [minBtn frame];
        f32 dx = (f32) (minFrame.origin.x - closeFrame.origin.x);
        if(dx > 4.0f)
            stride = dx;
    }

    macOSWindow_setTrafficLightBaseline(win,
                                        (f32) closeFrame.origin.x,
                                        (f32) closeFrame.origin.y,
                                        stride);
}

fn macOSWindow_cocoaRefreshTrafficLights(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    any handle = macOSWindow_nativeHandle(win);
    if(!handle)
        return;

    @autoreleasepool
    {
        NSWindow *nsWin = (__bridge NSWindow*) handle;

        if((([nsWin styleMask] & NSWindowStyleMaskFullScreen) != 0)
            || macOSWindow_isInFullscreenTransition(win))
            return;

        WindowDecoration deco = macOSWindow_decoration(win);

        if(deco == WINDOW_DECORATION_BORDERLESS)
        {
            for(u32 i = 0; i < 3; i++)
            {
                NSButton *btn = resolveStandardButton(nsWin, i);
                if(btn)
                    [btn setHidden:YES];
            }

            return;
        }

        captureBaselineIfNeeded(win, nsWin);

        NSButton *closeBtn = [nsWin standardWindowButton:NSWindowCloseButton];
        NSView *container = closeBtn ? [closeBtn superview] : nil;

        f32 stride = macOSWindow_trafficLightDefaultStride(win);
        f32 originX = macOSWindow_trafficLightDefaultOriginX(win);
        f32 originY = macOSWindow_trafficLightDefaultOriginY(win);
        bool useCustom = macOSWindow_trafficLightHasCustomOrigin(win);

        if(useCustom)
        {
            f32 cx = 0.0f;
            f32 cy = 0.0f;
            macOSWindow_trafficLightPosition(win, &cx, &cy);
            originX = cx;

            if(container)
            {
                NSRect cBounds = [container bounds];
                f32 btnH = closeBtn ? (f32) [closeBtn frame].size.height : 12.0f;
                if([container isFlipped])
                {
                    originY = cy;
                }
                else
                {
                    originY = (f32) cBounds.size.height - cy - btnH;
                }
            }
            else
            {
                originY = cy;
            }
        }

        u32 visSlot = 0;
        for(u32 slot = 0; slot < 3; slot++)
        {
            u32 lightId = macOSWindow_trafficLightAtSlot(win, slot);
            NSButton *btn = resolveStandardButton(nsWin, lightId);
            if(!btn)
                continue;

            bool visible = macOSWindow_isTrafficLightVisible(win, (MacOSTrafficLight) lightId);
            bool enabled = macOSWindow_isTrafficLightEnabled(win, (MacOSTrafficLight) lightId);

            [btn setHidden:visible ? NO : YES];
            [btn setEnabled:enabled ? YES : NO];

            if(!visible)
                continue;

            NSRect frame = [btn frame];
            frame.origin.x = (CGFloat) (originX + (f32) visSlot * stride);
            frame.origin.y = (CGFloat) originY;
            [btn setFrameOrigin:frame.origin];
            visSlot = visSlot + 1;
        }
    }
}

#endif
