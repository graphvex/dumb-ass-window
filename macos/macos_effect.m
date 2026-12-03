#define Rect MacTypes_Rect
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#undef Rect

#include "vex.h"

#if defined(VEX_PLATFORM_APPLE)
#include "macos_internal.h"

#include <math.h>

;;PLATFORM_EXCLUSIVE("macOS")
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: MacOSWindow Effects (graphvex/window/macos/macos_effect.m)
 * ============================================================================
 * Pre-mounted AppKit backdrop and presentation surface view layer for
 * MacOSWindow. Pre-mounts a hidden NSVisualEffectView (behind-window frosted
 * blur), an optional hidden macOS 26+ NSGlassEffectView (native liquid glass,
 * probed cold once), and a flipped MacOSSurfaceView hosting a dedicated
 * CALayer ("graphvex.iosurface.backing").
 *
 * Switching backdrop modes toggles hidden flags only -- zero runtime subview
 * add/remove churn, zero NSTimer, zero [CATransaction flush].
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: MacOSWindow Effects (macos/macos_effect.m)
 * ============================================================================
 * Owns NSVisualEffectView, NSGlassEffectView (when supported), flipped
 * MacOSSurfaceView, and dedicated IOSurface presentation CALayer.
 *
 * --FUNCTIONS----------------------------
 * private  macOSWindow_cocoaHasLiquidGlass()       cold runtime class probe
 * private  macOSWindow_cocoaEffectAttach(...)      mounts backdrop + surface views
 * private  macOSWindow_cocoaEffectDetach(...)      tears down views and bridge
 * private  macOSWindow_cocoaEffectSync(...)        syncs visibility/material/glass
 * private  macOSWindow_cocoaUpdateSurfaceLayer(...) binds IOSurfaceRef on CALayer
 * ============================================================================
 */

static bool s_glassProbed = false;
static Class s_glassViewClass = Nil;

static fn probeLiquidGlassCold()
{
    if(s_glassProbed)
        return;

    s_glassProbed = true;
    s_glassViewClass = NSClassFromString(@"NSGlassEffectView");
}

bool macOSWindow_cocoaHasLiquidGlass()
{
    @autoreleasepool
    {
        probeLiquidGlassCold();
        return s_glassViewClass != Nil;
    }
}

@interface MacOSSurfaceView : NSView
@property (nonatomic, assign) MacOSWindow owner;
@property (nonatomic, strong) CALayer *surfaceLayer;
@end

@implementation MacOSSurfaceView

- (BOOL)isFlipped
{
    return YES;
}

- (BOOL)wantsUpdateLayer
{
    return YES;
}

- (fn)setFrameSize:(NSSize)newSize
{
    [super setFrameSize:newSize];
    MacOSWindow win = self.owner;
    if(!win.pointer || win.pointer == FREED)
        return;

    NSWindow *nsWin = [self window];
    if(!nsWin)
        return;

    NSRect bounds = self.bounds;
    NSRect backing = [self convertRectToBacking:bounds];
    u32 wPx = (u32) lround((d64) backing.size.width);
    u32 hPx = (u32) lround((d64) backing.size.height);
    if(wPx == 0 || hPx == 0)
        return;

    f32 scale = bounds.size.width > 0.0
        ? (f32) (backing.size.width / bounds.size.width)
        : macOSWindow_displayScale(win);
    if(scale <= 0.0f)
        scale = macOSWindow_displayScale(win);

    macOSWindow_cocoaRefreshTrafficLights(win);
    macOSWindow_fireResize(win, wPx, hPx, scale);
    macOSWindow_fireResizePaint(win, wPx, hPx, scale);
}

- (NSView*) hitTest:(NSPoint)point
{
    (discard) point;
    return nil;
}

@end

@interface MacOSEffectBridge : NSObject
@property (nonatomic, strong) NSVisualEffectView *blurView;
@property (nonatomic, strong) NSView *glassView;
@property (nonatomic, strong) NSVisualEffectView *titlebarBackdropView;
@property (nonatomic, strong) MacOSSurfaceView *surfaceView;
@end

@implementation MacOSEffectBridge
@end

static any bridgeRetainObj(id obj)
{
#if __has_feature(objc_arc)
    return (__bridge_retained any) obj;
#else
    return (any) [obj retain];
#endif
}

static fn bridgeReleaseObj(any ptr)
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

static NSVisualEffectMaterial mapBlurMaterial(MacOSBlurMaterial mat)
{
    switch(mat)
    {
        case MACOS_BLUR_MATERIAL_SIDEBAR:
            return NSVisualEffectMaterialSidebar;

        case MACOS_BLUR_MATERIAL_UNDER_WINDOW:
            return NSVisualEffectMaterialUnderWindowBackground;

        case MACOS_BLUR_MATERIAL_HEADER:
            return NSVisualEffectMaterialHeaderView;

        case MACOS_BLUR_MATERIAL_POPOVER:
            return NSVisualEffectMaterialPopover;

        case MACOS_BLUR_MATERIAL_HUD:
        default:
            return NSVisualEffectMaterialHUDWindow;
    }
}

;;INTENTION("uses objc_msgSend for macOS 26 NSGlassEffectView setters so compilation succeeds across macOS SDK versions without private headers")
static fn configureGlassView(NSView *glassView, MacOSGlassStyle style, f32 cornerRadius, u32 rgba)
{
    if(!glassView)
        return;

    SEL styleSel = NSSelectorFromString(@"setStyle:");
    if([glassView respondsToSelector:styleSel])
    {
        fn (*sendStyle)(id, SEL, NSInteger) = (fn (*) (id, SEL, NSInteger)) objc_msgSend;
        sendStyle(glassView, styleSel, (NSInteger) style);
    }

    SEL radiusSel = NSSelectorFromString(@"setCornerRadius:");
    if([glassView respondsToSelector:radiusSel])
    {
        fn (*sendRadius)(id, SEL, CGFloat) = (fn (*) (id, SEL, CGFloat)) objc_msgSend;
        sendRadius(glassView, radiusSel, (CGFloat) cornerRadius);
    }

    SEL tintSel = NSSelectorFromString(@"setTintColor:");
    if([glassView respondsToSelector:tintSel])
    {
        NSColor *tint = nil;
        if(rgba != 0)
        {
            CGFloat r = (CGFloat) ((rgba >> 24) & 0xFF) / 255.0;
            CGFloat g = (CGFloat) ((rgba >> 16) & 0xFF) / 255.0;
            CGFloat b = (CGFloat) ((rgba >> 8) & 0xFF) / 255.0;
            CGFloat a = (CGFloat) (rgba & 0xFF) / 255.0;
            tint = [NSColor colorWithSRGBRed:r green:g blue:b alpha:a];
        }

        fn (*sendTint)(id, SEL, NSColor*) = (fn (*) (id, SEL, NSColor*)) objc_msgSend;
        sendTint(glassView, tintSel, tint);
    }
}

fn macOSWindow_cocoaEffectAttach(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED || macOSWindow_effectBridge(win))
        return;

    any handle = macOSWindow_nativeHandle(win);
    if(!handle)
        return;

    @autoreleasepool
    {
        probeLiquidGlassCold();
        NSWindow *nsWin = (__bridge NSWindow*) handle;
        NSView *host = [nsWin contentView];
        if(!host)
            return;

        [host setWantsLayer:YES];
        NSRect bounds = [host bounds];

        MacOSEffectBridge *bridge = [[MacOSEffectBridge alloc] init];

        NSVisualEffectView *blur = [[NSVisualEffectView alloc] initWithFrame:bounds];
        [blur setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
        [blur setBlendingMode:NSVisualEffectBlendingModeBehindWindow];
        [blur setState:NSVisualEffectStateActive];
        [blur setMaterial:mapBlurMaterial(macOSWindow_blurMaterial(win))];
        [blur setHidden:YES];
        [host addSubview:blur positioned:NSWindowBelow relativeTo:nil];
        bridge.blurView = blur;

        if(s_glassViewClass != Nil)
        {
            NSView *glass = [[s_glassViewClass alloc] initWithFrame:bounds];
            [glass setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
            [glass setHidden:YES];
            [host addSubview:glass positioned:NSWindowBelow relativeTo:nil];
            bridge.glassView = glass;
        }

        MacOSSurfaceView *surf = [[MacOSSurfaceView alloc] initWithFrame:bounds];
        surf.owner = win;
        [surf setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
        [surf setLayerContentsRedrawPolicy:NSViewLayerContentsRedrawDuringViewResize];
        [surf setLayerContentsPlacement:NSViewLayerContentsPlacementTopLeft];
        [surf setWantsLayer:YES];
        if([surf layer])
        {
            [[surf layer] setBackgroundColor:[[NSColor clearColor] CGColor]];
            [[surf layer] setOpaque:NO];
        }

        CALayer *layer = [CALayer layer];
        [layer setName:@"graphvex.iosurface.backing"];
        [layer setFrame:bounds];
        [layer setContentsGravity:kCAGravityTopLeft];
        [layer setMasksToBounds:NO];
        [layer setOpaque:NO];
        [layer setActions:@{
            @"contents": [NSNull null],
            @"contentsRect": [NSNull null],
            @"bounds": [NSNull null],
            @"frame": [NSNull null],
            @"position": [NSNull null],
            @"contentsScale": [NSNull null]
        }];

        [[surf layer] addSublayer:layer];
        surf.surfaceLayer = layer;
        [host addSubview:surf];
        bridge.surfaceView = surf;

        macOSWindow_setSurfaceHandles(win, (__bridge any) surf, (__bridge any) layer);
        macOSWindow_setEffectBridge(win, bridgeRetainObj(bridge));

#if !__has_feature(objc_arc)
        [blur release];
        if(bridge.glassView)
            [bridge.glassView release];

        [surf release];
        [bridge release];
#endif

        macOSWindow_cocoaEffectSync(win);
    }
}

static fn syncTitlebarBackdrop(MacOSEffectBridge *bridge, NSWindow *nsWin, bool wantTitlebarBar)
{
    if(!bridge || !nsWin)
        return;

    if(!wantTitlebarBar)
    {
        if(bridge.titlebarBackdropView)
            [bridge.titlebarBackdropView setHidden:YES];

        return;
    }

    NSButton *closeBtn = [nsWin standardWindowButton:NSWindowCloseButton];
    NSView *titlebarContainer = closeBtn ? [closeBtn superview] : nil;
    if(!titlebarContainer)
        return;

    if(!bridge.titlebarBackdropView)
    {
        NSVisualEffectView *tb = [[NSVisualEffectView alloc] initWithFrame:[titlebarContainer bounds]];
        [tb setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
        [tb setMaterial:NSVisualEffectMaterialTitlebar];
        [tb setBlendingMode:NSVisualEffectBlendingModeBehindWindow];
        [tb setState:NSVisualEffectStateActive];
        [tb setHidden:YES];
        bridge.titlebarBackdropView = tb;
#if !__has_feature(objc_arc)
        [tb release];
#endif
    }

    if([bridge.titlebarBackdropView superview] != titlebarContainer)
    {
        [bridge.titlebarBackdropView removeFromSuperview];
        [bridge.titlebarBackdropView setFrame:[titlebarContainer bounds]];
        [titlebarContainer addSubview:bridge.titlebarBackdropView positioned:NSWindowBelow relativeTo:nil];
    }

    [bridge.titlebarBackdropView setHidden:NO];
}

fn macOSWindow_cocoaEffectDetach(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    any rawBridge = macOSWindow_effectBridge(win);
    if(!rawBridge)
        return;

    @autoreleasepool
    {
        MacOSEffectBridge *bridge = (__bridge MacOSEffectBridge*) rawBridge;
        if(bridge.surfaceView)
        {
            MacOSWindow empty;
            empty.id = 0u;
            empty.pointer = nullptr;
            bridge.surfaceView.owner = empty;
            if(bridge.surfaceView.surfaceLayer)
            {
                [bridge.surfaceView.surfaceLayer setContents:nil];
                [bridge.surfaceView.surfaceLayer removeFromSuperlayer];
            }

            [bridge.surfaceView removeFromSuperview];
        }

        if(bridge.titlebarBackdropView)
            [bridge.titlebarBackdropView removeFromSuperview];

        if(bridge.blurView)
            [bridge.blurView removeFromSuperview];

        if(bridge.glassView)
            [bridge.glassView removeFromSuperview];

        macOSWindow_setSurfaceHandles(win, nullptr, nullptr);
        macOSWindow_setEffectBridge(win, nullptr);
        bridgeReleaseObj(rawBridge);
    }
}

fn macOSWindow_cocoaEffectSync(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    any rawBridge = macOSWindow_effectBridge(win);
    if(!rawBridge)
        return;

    @autoreleasepool
    {
        MacOSEffectBridge *bridge = (__bridge MacOSEffectBridge*) rawBridge;
        any handle = macOSWindow_nativeHandle(win);
        NSWindow *nsWin = handle ? (__bridge NSWindow*) handle : nil;

        MacOSBackdropMode mode = macOSWindow_backdrop(win);
        WindowDecoration deco = macOSWindow_decoration(win);
        bool isStandard = (deco == WINDOW_DECORATION_STANDARD);
        bool wantGlass = (mode == MACOS_BACKDROP_LIQUID_GLASS && bridge.glassView != nil);
        bool wantBlur = (mode == MACOS_BACKDROP_BLUR)
            || (mode == MACOS_BACKDROP_LIQUID_GLASS && bridge.glassView == nil);
        bool needClearWindow = (mode == MACOS_BACKDROP_TRANSPARENT)
            || (mode == MACOS_BACKDROP_LIQUID_GLASS)
            || (!isStandard && mode != MACOS_BACKDROP_OPAQUE);
        bool wantTitlebarBar = isStandard && needClearWindow
            && !macOSWindow_isInFullscreenTransition(win)
            && !macOSWindow_isEventFullscreen(win);

        if(bridge.blurView)
        {
            [bridge.blurView setMaterial:mapBlurMaterial(macOSWindow_blurMaterial(win))];
            [bridge.blurView setHidden:wantBlur ? NO : YES];
        }

        if(bridge.glassView)
        {
            configureGlassView(bridge.glassView,
                               macOSWindow_glassStyle(win),
                               macOSWindow_glassCornerRadius(win),
                               macOSWindow_glassTint(win));
            [bridge.glassView setHidden:wantGlass ? NO : YES];
        }

        if(nsWin)
        {
            if(needClearWindow)
            {
                [nsWin setOpaque:NO];
                [nsWin setBackgroundColor:[NSColor clearColor]];
            }
            else
            {
                bool cfgOpaque = isStandard ? true : macOSWindow_isOpaque(win);
                [nsWin setOpaque:cfgOpaque ? YES : NO];
                [nsWin setBackgroundColor:cfgOpaque
                    ? [NSColor windowBackgroundColor]
                    : [NSColor clearColor]];
            }

            syncTitlebarBackdrop(bridge, nsWin, wantTitlebarBar);
        }
    }
}

fn macOSWindow_cocoaUpdateSurfaceLayer(MacOSWindow win, any iosurface,
                                       u32 widthPx, u32 heightPx, f32 scale)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    any rawLayer = macOSWindow_surfaceLayer(win);
    if(!rawLayer)
        return;

    @autoreleasepool
    {
        CALayer *layer = (__bridge CALayer*) rawLayer;
        f32 resolvedScale = scale;
        if(isnan(resolvedScale) || isinf(resolvedScale) || resolvedScale <= 0.0f)
            resolvedScale = 1.0f;

        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        [layer setContentsScale:(CGFloat) resolvedScale];

        if(widthPx > 0 && heightPx > 0)
        {
            CGFloat wPt = (CGFloat) widthPx / (CGFloat) resolvedScale;
            CGFloat hPt = (CGFloat) heightPx / (CGFloat) resolvedScale;
            [layer setFrame:CGRectMake(0.0, 0.0, wPt, hPt)];
        }

        if(iosurface)
        {
            [layer setContents:(__bridge id) iosurface];
        }
        else
        {
            [layer setContents:nil];
        }

        [CATransaction commit];
    }
}

#endif
