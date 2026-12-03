#define Rect MacTypes_Rect
#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#undef Rect

#include "vex.h"

#if defined(VEX_PLATFORM_APPLE)
#include "macos_internal.h"

#include <math.h>

;;PLATFORM_EXCLUSIVE("macOS")
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: MacOSWindow Cocoa Config (graphvex/window/macos/macos_window_cocoa.m)
 * ============================================================================
 * Core AppKit NSWindow mutation backend for MacOSWindow. Handles title, pixel
 * size, min/max constraints, global origin, visibility, focus, decoration and
 * style-mask updates, opacity, opaque, shadow, always-on-top, background drag,
 * click-through, DRM sharing, fullscreen, minimize/restore, child stacking,
 * cursor shapes, relative pointer lock, and cold NSScreen display metrics.
 *
 * Owns zero traffic-light layout (macos_traffic_light.m), zero visual-effect
 * subviews (macos_effect.m), and zero event loops (macos_event.m).
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: MacOSWindow Cocoa Config (macos/macos_window_cocoa.m)
 * ============================================================================
 * Thin AppKit property mutators over MacOSWindow's NSWindow handle.
 *
 * --FUNCTIONS----------------------------
 * private  macOSWindow_cocoaApplyTitle(...)
 * private  macOSWindow_cocoaApplySizePx(...)
 * private  macOSWindow_cocoaApplyMinSizePx(...)
 * private  macOSWindow_cocoaApplyMaxSizePx(...)
 * private  macOSWindow_cocoaApplyOrigin(...)
 * private  macOSWindow_cocoaApplyVisible(...)
 * private  macOSWindow_cocoaFocus(...)
 * private  macOSWindow_cocoaIsFocused(...)
 * private  macOSWindow_cocoaApplyDecoration(...)
 * private  macOSWindow_cocoaApplyResizable(...)
 * private  macOSWindow_cocoaApplyOpacity(...)
 * private  macOSWindow_cocoaApplyOpaque(...)
 * private  macOSWindow_cocoaApplyShadow(...)
 * private  macOSWindow_cocoaApplyAlwaysOnTop(...)
 * private  macOSWindow_cocoaApplyMovableByBackground(...)
 * private  macOSWindow_cocoaApplyClickThrough(...)
 * private  macOSWindow_cocoaApplySharingAllowed(...)
 * private  macOSWindow_cocoaApplyFullscreen(...)
 * private  macOSWindow_cocoaToggleFullscreen(...)
 * private  macOSWindow_cocoaIsFullscreen(...)
 * private  macOSWindow_cocoaMinimize(...)
 * private  macOSWindow_cocoaRestore(...)
 * private  macOSWindow_cocoaIsMinimized(...)
 * private  macOSWindow_cocoaAttachChild(...)
 * private  macOSWindow_cocoaDetachChild(...)
 * private  macOSWindow_cocoaApplyCursorType(...)
 * private  macOSWindow_cocoaApplyCursorLocked(...)
 * private  macOSWindow_cocoaDetachCursorLock(...)
 * private  macOSWindow_cocoaRefreshDisplayMetrics(...)
 * ============================================================================
 */

static MacOSWindowData *s_cursorLockOwner = nullptr;

static NSWindow *resolveNSWindow(MacOSWindow win)
{
    any handle = macOSWindow_nativeHandle(win);
    if(!handle)
        return nil;

    return (__bridge NSWindow*) handle;
}

static f32 safeScaleForWindow(MacOSWindow win, NSWindow *nsWin)
{
    WindowDisplayMetrics m = macOSWindow_displayMetrics(win);
    if(WindowDisplayMetrics_validate(&m))
    {
        f32 osScale = WindowDisplayMetrics_osScale(&m);
        if(osScale > 0.0f)
            return osScale;
    }

    if(nsWin)
    {
        NSView *cv = [nsWin contentView];
        if(cv)
        {
            NSRect bounds = [cv bounds];
            if(bounds.size.width > 0.0)
            {
                NSRect backing = [cv convertRectToBacking:bounds];
                f32 ratio = (f32) (backing.size.width / bounds.size.width);
                if(ratio > 0.0f)
                    return ratio;
            }
        }
    }

    f32 cached = macOSWindow_displayScale(win);
    if(cached > 0.0f)
        return cached;

    return 1.0f;
}

fn macOSWindow_cocoaApplyTitle(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        string title = macOSWindow_title(win);
        NSString *nsTitle = [NSString stringWithUTF8String:title ? title : "vex"];
        if(!nsTitle)
            nsTitle = @"vex";

        [nsWin setTitle:nsTitle];
    }
}

fn macOSWindow_cocoaApplySizePx(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        f32 scale = safeScaleForWindow(win, nsWin);
        CGFloat wPt = (CGFloat) macOSWindow_widthPx(win) / (CGFloat) scale;
        CGFloat hPt = (CGFloat) macOSWindow_heightPx(win) / (CGFloat) scale;

        if(wPt < 1.0)
            wPt = 1.0;

        if(hPt < 1.0)
            hPt = 1.0;

        [nsWin setContentSize:NSMakeSize(wPt, hPt)];
    }
}

fn macOSWindow_cocoaApplyMinSizePx(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        i32 minW = macOSWindow_minWidthPx(win);
        i32 minH = macOSWindow_minHeightPx(win);
        if(minW <= 0 && minH <= 0)
        {
            [nsWin setContentMinSize:NSMakeSize(0.0, 0.0)];
            return;
        }

        f32 scale = safeScaleForWindow(win, nsWin);
        CGFloat wPt = minW > 0 ? (CGFloat) minW / (CGFloat) scale : 0.0;
        CGFloat hPt = minH > 0 ? (CGFloat) minH / (CGFloat) scale : 0.0;
        [nsWin setContentMinSize:NSMakeSize(wPt, hPt)];
    }
}

fn macOSWindow_cocoaApplyMaxSizePx(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        i32 maxW = macOSWindow_maxWidthPx(win);
        i32 maxH = macOSWindow_maxHeightPx(win);
        if(maxW <= 0 && maxH <= 0)
        {
            [nsWin setContentMaxSize:NSMakeSize(1e7, 1e7)];
            return;
        }

        f32 scale = safeScaleForWindow(win, nsWin);
        CGFloat wPt = maxW > 0 ? (CGFloat) maxW / (CGFloat) scale : 1e7;
        CGFloat hPt = maxH > 0 ? (CGFloat) maxH / (CGFloat) scale : 1e7;
        [nsWin setContentMaxSize:NSMakeSize(wPt, hPt)];
    }
}

fn macOSWindow_cocoaApplyOrigin(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        f32 scale = safeScaleForWindow(win, nsWin);
        CGFloat xPt = (CGFloat) macOSWindow_originX(win) / (CGFloat) scale;
        CGFloat yPt = (CGFloat) macOSWindow_originY(win) / (CGFloat) scale;
        [nsWin setFrameOrigin:NSMakePoint(xPt, yPt)];
    }
}

fn macOSWindow_cocoaApplyVisible(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        if(macOSWindow_isVisible(win))
        {
            if(macOSWindow_acceptsKey(win))
            {
                [nsWin makeKeyAndOrderFront:nil];
            }
            else
            {
                [nsWin orderFront:nil];
            }
        }
        else
        {
            [nsWin orderOut:nil];
        }
    }
}

fn macOSWindow_cocoaFocus(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        if(macOSWindow_acceptsKey(win))
        {
            [NSApp activateIgnoringOtherApps:YES];
            [nsWin makeKeyAndOrderFront:nil];
        }
        else
        {
            [nsWin orderFront:nil];
        }
    }
}

bool macOSWindow_cocoaIsFocused(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return false;

        return [nsWin isKeyWindow] ? true : false;
    }
}

static NSWindowStyleMask buildStyleMask(MacOSWindow win)
{
    WindowDecoration deco = macOSWindow_decoration(win);
    bool resizable = macOSWindow_isResizable(win);

    if(deco == WINDOW_DECORATION_BORDERLESS)
    {
        NSWindowStyleMask mask = NSWindowStyleMaskBorderless;
        if(resizable)
            mask |= NSWindowStyleMaskResizable;

        return mask;
    }

    NSWindowStyleMask mask = NSWindowStyleMaskTitled
        | NSWindowStyleMaskClosable
        | NSWindowStyleMaskMiniaturizable;

    if(resizable)
        mask |= NSWindowStyleMaskResizable;

    if(deco == WINDOW_DECORATION_NAKED)
        mask |= NSWindowStyleMaskFullSizeContentView;

    return mask;
}

fn macOSWindow_cocoaApplyDecoration(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        WindowDecoration deco = macOSWindow_decoration(win);
        NSWindowStyleMask mask = buildStyleMask(win);
        [nsWin setStyleMask:mask];

        if(deco == WINDOW_DECORATION_NAKED)
        {
            [nsWin setTitlebarAppearsTransparent:YES];
            [nsWin setTitleVisibility:NSWindowTitleHidden];
        }
        else if(deco == WINDOW_DECORATION_STANDARD)
        {
            [nsWin setTitlebarAppearsTransparent:NO];
            [nsWin setTitleVisibility:NSWindowTitleVisible];
            macOSWindow_cocoaApplyTitle(win);
        }
        else
        {
            [nsWin setTitlebarAppearsTransparent:YES];
            [nsWin setTitleVisibility:NSWindowTitleHidden];
        }

        any rawContent = macOSWindow_contentView(win);
        if(rawContent)
            [nsWin makeFirstResponder:(__bridge NSView*) rawContent];

        if(macOSWindow_isVisible(win) && macOSWindow_acceptsKey(win))
            [nsWin makeKeyAndOrderFront:nil];
    }
}

fn macOSWindow_cocoaApplyResizable(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        NSWindowStyleMask mask = [nsWin styleMask];
        if(macOSWindow_isResizable(win))
        {
            mask |= NSWindowStyleMaskResizable;
        }
        else
        {
            mask &= ~NSWindowStyleMaskResizable;
        }

        [nsWin setStyleMask:mask];
    }
}

fn macOSWindow_cocoaApplyOpacity(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin setAlphaValue:(CGFloat) macOSWindow_opacity(win)];
    }
}

fn macOSWindow_cocoaApplyOpaque(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        bool opaque = macOSWindow_isOpaque(win);
        [nsWin setOpaque:opaque ? YES : NO];
        if(!opaque)
        {
            [nsWin setBackgroundColor:[NSColor clearColor]];
        }
        else
        {
            [nsWin setBackgroundColor:[NSColor windowBackgroundColor]];
        }
    }
}

fn macOSWindow_cocoaApplyShadow(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin setHasShadow:macOSWindow_hasShadow(win) ? YES : NO];
    }
}

fn macOSWindow_cocoaApplyAlwaysOnTop(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin setLevel:macOSWindow_isAlwaysOnTop(win) ? NSFloatingWindowLevel : NSNormalWindowLevel];
    }
}

fn macOSWindow_cocoaApplyMovableByBackground(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin setMovableByWindowBackground:macOSWindow_isMovableByBackground(win) ? YES : NO];
    }
}

fn macOSWindow_cocoaApplyClickThrough(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin setIgnoresMouseEvents:macOSWindow_isClickThrough(win) ? YES : NO];
    }
}

fn macOSWindow_cocoaApplySharingAllowed(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin setSharingType:macOSWindow_isSharingAllowed(win)
            ? NSWindowSharingReadOnly
            : NSWindowSharingNone];
    }
}

fn macOSWindow_cocoaApplyFullscreen(MacOSWindow win, bool fullscreen)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        bool currentlyFull = (([nsWin styleMask] & NSWindowStyleMaskFullScreen) != 0);
        if(currentlyFull != fullscreen)
            [nsWin toggleFullScreen:nil];
    }
}

fn macOSWindow_cocoaToggleFullscreen(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        [nsWin toggleFullScreen:nil];
    }
}

bool macOSWindow_cocoaIsFullscreen(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return false;

        return (([nsWin styleMask] & NSWindowStyleMaskFullScreen) != 0);
    }
}

fn macOSWindow_cocoaMinimize(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        if(![nsWin isMiniaturized])
            [nsWin miniaturize:nil];
    }
}

fn macOSWindow_cocoaRestore(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return;

        if([nsWin isMiniaturized])
            [nsWin deminiaturize:nil];
    }
}

bool macOSWindow_cocoaIsMinimized(MacOSWindow win)
{
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        if(!nsWin)
            return false;

        return [nsWin isMiniaturized] ? true : false;
    }
}

fn macOSWindow_cocoaAttachChild(MacOSWindow parent, MacOSWindow child)
{
    @autoreleasepool
    {
        NSWindow *nsParent = resolveNSWindow(parent);
        NSWindow *nsChild = resolveNSWindow(child);
        if(!nsParent || !nsChild)
            return;

        [nsParent addChildWindow:nsChild ordered:NSWindowAbove];
    }
}

fn macOSWindow_cocoaDetachChild(MacOSWindow parent, MacOSWindow child)
{
    @autoreleasepool
    {
        NSWindow *nsParent = resolveNSWindow(parent);
        NSWindow *nsChild = resolveNSWindow(child);
        if(!nsParent || !nsChild)
            return;

        [nsParent removeChildWindow:nsChild];
    }
}

fn macOSWindow_cocoaApplyCursorType(MacOSWindow win)
{
    @autoreleasepool
    {
        WindowCursorType type = macOSWindow_cursorType(win);
        if(type == WINDOW_CURSOR_HIDDEN)
        {
            [NSCursor hide];
            return;
        }

        [NSCursor unhide];

        switch(type)
        {
            case WINDOW_CURSOR_IBEAM:
                [[NSCursor IBeamCursor] set];
                break;

            case WINDOW_CURSOR_POINTING_HAND:
                [[NSCursor pointingHandCursor] set];
                break;

            case WINDOW_CURSOR_CROSSHAIR:
                [[NSCursor crosshairCursor] set];
                break;

            case WINDOW_CURSOR_RESIZE_EW:
                [[NSCursor resizeLeftRightCursor] set];
                break;

            case WINDOW_CURSOR_RESIZE_NS:
                [[NSCursor resizeUpDownCursor] set];
                break;

            case WINDOW_CURSOR_NOT_ALLOWED:
                [[NSCursor operationNotAllowedCursor] set];
                break;

            case WINDOW_CURSOR_DEFAULT:
            case WINDOW_CURSOR_HIDDEN:
            default:
                [[NSCursor arrowCursor] set];
                break;
        }
    }
}

fn macOSWindow_cocoaApplyCursorLocked(MacOSWindow win)
{
    @autoreleasepool
    {
        bool locked = macOSWindow_isCursorLocked(win);
        if(locked)
        {
            s_cursorLockOwner = win.pointer;
            CGAssociateMouseAndMouseCursorPosition(false);
            [NSCursor hide];
        }
        else if(s_cursorLockOwner == win.pointer)
        {
            s_cursorLockOwner = nullptr;
            CGAssociateMouseAndMouseCursorPosition(true);
            [NSCursor unhide];
        }
    }
}

fn macOSWindow_cocoaDetachCursorLock(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED || s_cursorLockOwner != win.pointer)
        return;

    @autoreleasepool
    {
        s_cursorLockOwner = nullptr;
        CGAssociateMouseAndMouseCursorPosition(true);
        [NSCursor unhide];
    }
}

static WindowDisplayMetrics queryDisplayMetricsForScreen(NSScreen *screen, f32 fallbackScale, f32 hz)
{
    if(!screen)
        return WindowDisplayMetrics();

    NSRect sf = [screen frame];
    u32 fallbackLogW = sf.size.width > 0.0 ? (u32) lround((d64) sf.size.width) : 1u;
    u32 fallbackLogH = sf.size.height > 0.0 ? (u32) lround((d64) sf.size.height) : 1u;
    f32 safeScale = fallbackScale > 0.0f ? fallbackScale : 1.0f;
    u32 fallbackBackW = (u32) lround((d64) fallbackLogW * (d64) safeScale);
    u32 fallbackBackH = (u32) lround((d64) fallbackLogH * (d64) safeScale);
    if(fallbackBackW == 0u)
        fallbackBackW = 1u;

    if(fallbackBackH == 0u)
        fallbackBackH = 1u;

    WindowDisplayMetrics fallback = WindowDisplayMetrics(fallbackLogW, fallbackLogH,
                                                         fallbackBackW, fallbackBackH,
                                                         fallbackBackW, fallbackBackH, hz);

    NSDictionary *desc = [screen deviceDescription];
    NSNumber *num = desc ? [desc objectForKey:@"NSScreenNumber"] : nil;
    if(!num)
        return fallback;

    CGDirectDisplayID did = (CGDirectDisplayID) [num unsignedIntValue];
    CGDisplayModeRef curMode = CGDisplayCopyDisplayMode(did);
    if(!curMode)
        return fallback;

    bytes curLogicalW = (bytes) CGDisplayModeGetWidth(curMode);
    bytes curLogicalH = (bytes) CGDisplayModeGetHeight(curMode);
    bytes curPixelW = (bytes) CGDisplayModeGetPixelWidth(curMode);
    bytes curPixelH = (bytes) CGDisplayModeGetPixelHeight(curMode);
    CGDisplayModeRelease(curMode);
    if(curLogicalW == 0 || curLogicalH == 0 || curPixelW == 0 || curPixelH == 0)
        return fallback;

    NSDictionary *opts = @{ (__bridge NSString*) kCGDisplayShowDuplicateLowResolutionModes: @YES };
    CFArrayRef modes = CGDisplayCopyAllDisplayModes(did, (__bridge CFDictionaryRef) opts);
    bytes nativeW = 0;
    bytes nativeH = 0;
    bytes maxOneXW = 0;
    bytes maxOneXH = 0;
    if(modes)
    {
        CFIndex count = CFArrayGetCount(modes);
        for(CFIndex i = 0; i < count; i++)
        {
            CGDisplayModeRef m = (CGDisplayModeRef) CFArrayGetValueAtIndex(modes, i);
            if(!m)
                continue;

            bytes pw = (bytes) CGDisplayModeGetPixelWidth(m);
            bytes ph = (bytes) CGDisplayModeGetPixelHeight(m);
            bytes lw = (bytes) CGDisplayModeGetWidth(m);
            u32 flags = (u32) CGDisplayModeGetIOFlags(m);

            if((flags & (u32) kDisplayModeNativeFlag) != 0u && pw > nativeW)
            {
                nativeW = pw;
                nativeH = ph;
            }

            if(pw == lw && pw > maxOneXW)
            {
                maxOneXW = pw;
                maxOneXH = ph;
            }
        }
        CFRelease(modes);
    }

    bytes glassW = nativeW > 0 ? nativeW : (maxOneXW > 0 ? maxOneXW : curPixelW);
    bytes glassH = nativeH > 0 ? nativeH : (maxOneXH > 0 ? maxOneXH : curPixelH);

    f32 edrMax = 1.0f;
    f32 edrCur = 1.0f;
    if(@available(macOS 10.15, *))
    {
        CGFloat pot = [screen maximumPotentialExtendedDynamicRangeColorComponentValue];
        CGFloat cur = [screen maximumExtendedDynamicRangeColorComponentValue];
        if(pot >= 1.0)
            edrMax = (f32) pot;

        if(cur >= 1.0)
            edrCur = (f32) cur;
    }

    WindowDisplayMetrics out = WindowDisplayMetrics((u32) curLogicalW, (u32) curLogicalH,
                                                    (u32) glassW, (u32) glassH,
                                                    (u32) curPixelW, (u32) curPixelH, hz);
    WindowDisplayMetrics_setEDR(&out, edrMax, edrCur);
    if(!WindowDisplayMetrics_validate(&out))
    {
        WindowDisplayMetrics_setEDR(&fallback, edrMax, edrCur);
        return fallback;
    }

    return out;
}

bool macOSWindow_cocoaRefreshDisplayMetrics(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return false;

    bool changed = false;
    @autoreleasepool
    {
        NSWindow *nsWin = resolveNSWindow(win);
        NSScreen *screen = nsWin ? [nsWin screen] : nil;
        if(!screen)
            screen = [NSScreen mainScreen];

        f32 fallbackScale = macOSWindow_displayScale(win);
        if(!(fallbackScale > 0.0f))
            fallbackScale = 1.0f;

        f32 hz = 60.0f;
        if(screen)
        {
            if(@available(macOS 12.0, *))
            {
                NSInteger maxFps = [screen maximumFramesPerSecond];
                if(maxFps > 0)
                    hz = (f32) maxFps;
            }
        }

        WindowDisplayMetrics metrics = queryDisplayMetricsForScreen(screen, fallbackScale, hz);
        changed = macOSWindow_setDisplayMetricsSnapshot(win, &metrics);

        u32 maxW = 0;
        u32 maxH = 0;
        NSArray<NSScreen*> *screens = [NSScreen screens];
        for(NSScreen *s in screens)
        {
            u32 pw = 0;
            u32 ph = 0;
            NSDictionary *sDesc = [s deviceDescription];
            NSNumber *sNum = sDesc ? [sDesc objectForKey:@"NSScreenNumber"] : nil;
            if(sNum)
            {
                CGDirectDisplayID sDid = (CGDirectDisplayID) [sNum unsignedIntValue];
                CGDisplayModeRef sMode = CGDisplayCopyDisplayMode(sDid);
                if(sMode)
                {
                    pw = (u32) CGDisplayModeGetPixelWidth(sMode);
                    ph = (u32) CGDisplayModeGetPixelHeight(sMode);
                    CGDisplayModeRelease(sMode);
                }
            }

            if(pw == 0 || ph == 0)
            {
                NSRect f = [s frame];
                pw = f.size.width > 0.0 ? (u32) lround((d64) f.size.width) : 1u;
                ph = f.size.height > 0.0 ? (u32) lround((d64) f.size.height) : 1u;
            }

            if(pw > maxW)
                maxW = pw;

            if(ph > maxH)
                maxH = ph;
        }

        if(maxW > 0 && maxH > 0)
            macOSWindow_setScreenMaxPx(win, maxW, maxH);
    }
    return changed;
}

#endif
