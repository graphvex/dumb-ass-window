#include "vex.h"
#include "window_test.h"
#include "graphvex/window/macos/macos.h"
#include "graphvex/compositor/collage.h"

#include <string.h>

;;TEST
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: window_manual_test (graphvex/window/test/window_manual_test.c)
 * ============================================================================
 * Interactive macOS Lock-Step Resize + Collage Compositor + Traffic Light Lab.
 * Combines MacOSWindow (Thread-0 waitEvents, synchronous lock-step resize
 * paint inside AppKit's open CATransaction), graphvex/api Metal (screen-sized
 * IOSurface cropped via CALayer.contentsRect with zero resize reallocations),
 * and collage (CompositeSurface + RectBatch forward GPU pass).
 *
 * Visual verification markers:
 * - 4px bright cyan border glued to all 4 edges (0, 0, widthPx, heightPx)
 * - Coral top bar pinned at y=0 (verifies top-left contentsRect alignment)
 * - Emerald bottom bar pinned at y=heightPx-48 (verifies bottom edge lock-step)
 * - 3 responsive rounded cards reflowing cleanly across drag, Fill, Zoom, and
 *   Fullscreen with zero stretching and zero background rubber-banding.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * MANUAL TEST: window_manual_test (test/window_manual_test.c)
 * ============================================================================
 * Interactive Lock-Step Resize + Traffic Light Lab over MacOSWindow + collage.
 *
 * --FUNCTIONS----------------------------
 * private  renderLabFrame(...)        paints collage rects + presents inline
 * private  onLabResizePaint(...)      synchronous Thread-0 lock-step resize
 * private  onLabOcclusion(...)        marks IOSurface purgeable when hidden
 * private  onLabMinimized(...)        marks IOSurface purgeable when minimized
 * private  onLabKey(...)              handles Esc quit
 * private  onLabText(...)             handles 1-6, O, P, D, B, R, Q controls
 * public   main()                     boots Metal + collage + MacOSWindow loop
 * ============================================================================
 */

static const i32 KEYCODE_ESC = 256;

;;GETTER
static MacOSWindow lab_win(const TrafficLightLabState *st)
{
    if(!st)
    {
        MacOSWindow empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*st).win;
}

;;GETTER
static Graphics *lab_gfx(const TrafficLightLabState *st)
{
    if(!st)
        return nullptr;

    return (Graphics*) (*st).gfx;
}

;;GETTER
static CompositorArena *lab_frameArena(const TrafficLightLabState *st)
{
    if(!st)
        return nullptr;

    return (CompositorArena*) (*st).frameArena;
}

;;GETTER
static CompositeSurface *lab_cs(const TrafficLightLabState *st)
{
    if(!st)
        return nullptr;

    return (CompositeSurface*) (*st).cs;
}

;;GETTER
static u32 lab_backingW(const TrafficLightLabState *st)
{
    if(!st)
        return 1920;

    return (*st).backingW;
}

;;GETTER
static u32 lab_backingH(const TrafficLightLabState *st)
{
    if(!st)
        return 1080;

    return (*st).backingH;
}

;;GETTER
static u32 lab_orderIndex(const TrafficLightLabState *st)
{
    if(!st)
        return 0;

    return (*st).orderIndex;
}

;;GETTER
static bool lab_customOrigin(const TrafficLightLabState *st)
{
    if(!st)
        return false;

    return (*st).customOrigin;
}

;;GETTER
static u32 lab_decoIndex(const TrafficLightLabState *st)
{
    if(!st)
        return 0;

    return (*st).decoIndex;
}

;;GETTER
static u32 lab_backdropIndex(const TrafficLightLabState *st)
{
    if(!st)
        return 0;

    return (*st).backdropIndex;
}

;;GETTER
static u32 lab_frameCount(const TrafficLightLabState *st)
{
    if(!st)
        return 0;

    return (*st).frameCount;
}

;;GETTER
static bool lab_dirty(const TrafficLightLabState *st)
{
    if(!st)
        return false;

    return (*st).dirty;
}

;;SETTER
static fn lab_init(TrafficLightLabState *st, MacOSWindow win, Graphics *gfx,
                   CompositorArena *frameArena, CompositeSurface *cs,
                   u32 backingW, u32 backingH)
{
    if(!st)
        return;

    (*st).win = win;
    (*st).gfx = gfx;
    (*st).frameArena = frameArena;
    (*st).cs = cs;
    (*st).backingW = backingW;
    (*st).backingH = backingH;
    (*st).orderIndex = 0;
    (*st).customOrigin = false;
    (*st).decoIndex = 0;
    (*st).backdropIndex = 2;
    (*st).frameCount = 0;
    (*st).dirty = true;
}

;;SETTER
static fn lab_setOrderIndex(TrafficLightLabState *st, u32 idx)
{
    if(!st)
        return;

    (*st).orderIndex = idx;
}

;;SETTER
static fn lab_setCustomOrigin(TrafficLightLabState *st, bool custom)
{
    if(!st)
        return;

    (*st).customOrigin = custom;
}

;;SETTER
static fn lab_setDecoIndex(TrafficLightLabState *st, u32 idx)
{
    if(!st)
        return;

    (*st).decoIndex = idx;
}

;;SETTER
static fn lab_setBackdropIndex(TrafficLightLabState *st, u32 idx)
{
    if(!st)
        return;

    (*st).backdropIndex = idx;
}

;;SETTER
static fn lab_setFrameCount(TrafficLightLabState *st, u32 count)
{
    if(!st)
        return;

    (*st).frameCount = count;
}

;;SETTER
static fn lab_setDirty(TrafficLightLabState *st, bool dirty)
{
    if(!st)
        return;

    (*st).dirty = dirty;
}

static fn renderLabFrame(TrafficLightLabState *st, u32 widthPx, u32 heightPx, f32 scale, bool inResize)
{
    if(!st || widthPx == 0 || heightPx == 0)
        return;

    Graphics *gfx = lab_gfx(st);
    CompositorArena *frameArena = lab_frameArena(st);
    CompositeSurface *cs = lab_cs(st);
    MacOSWindow win = lab_win(st);
    if(!gfx || !frameArena || !cs || !win.pointer || win.pointer == FREED)
        return;

    Surface *surf = CompositeSurface_surface(cs);
    MacOSBackdropMode mode = macOSWindow_backdrop(win);
    bool opaque = (mode == MACOS_BACKDROP_OPAQUE);
    u32 clearRGBA = opaque ? 0x10131AFFU : 0x10131A44U;

    Surface_setOpaque(surf, opaque);
    Surface_setScale(surf, scale > 0.0f ? scale : 1.0f);
    Surface_setLiveResize(surf, inResize);

    u32 bw = lab_backingW(st);
    u32 bh = lab_backingH(st);
    if(widthPx > bw)
        bw = widthPx;

    if(heightPx > bh)
        bh = heightPx;

    ImageArena_reset(frameArena);
    if(!CompositeSurface_beginFrame(cs, frameArena, widthPx, heightPx, bw, bh, clearRGBA))
        return;

    RectBatch *rb = CompositeSurface_rectBatch(cs);
    RectBatch_reset(rb);

    f32 w = (f32) widthPx;
    f32 h = (f32) heightPx;
    f32 sc = scale > 0.0f ? scale : 1.0f;
    Rect fullClip = Rect(0.0f, 0.0f, w, h);

    f32 barH = 36.0f * sc;
    f32 pad = 20.0f * sc;
    f32 borderW = 4.0f * sc;

    RectBatch_pushRect(rb, Rect(0.0f, 0.0f, w, barH), CornerRadius(0.0f),
                       0xE04F5FCCU, 0x00000000U, 0.0f, fullClip);

    if(h > barH * 2.0f)
    {
        RectBatch_pushRect(rb, Rect(0.0f, h - barH, w, barH), CornerRadius(0.0f),
                           0x2ECC71CCU, 0x00000000U, 0.0f, fullClip);
    }

    f32 bodyTop = barH + pad;
    f32 bodyH = h - (barH * 2.0f) - (pad * 2.0f);
    f32 bodyW = w - (pad * 2.0f);
    if(bodyW > 60.0f * sc && bodyH > 60.0f * sc)
    {
        f32 gap = 16.0f * sc;
        f32 cardW = (bodyW - gap * 2.0f) / 3.0f;
        CornerRadius rad = CornerRadius(14.0f * sc);

        RectBatch_pushRect(rb, Rect(pad, bodyTop, cardW, bodyH), rad,
                           0x222938D8U, 0x4EA1F3FFU, 2.0f * sc, fullClip);
        RectBatch_pushRect(rb, Rect(pad + cardW + gap, bodyTop, cardW, bodyH), rad,
                           0x222938D8U, 0xF5B041FFU, 2.0f * sc, fullClip);
        RectBatch_pushRect(rb, Rect(pad + (cardW + gap) * 2.0f, bodyTop, cardW, bodyH), rad,
                           0x222938D8U, 0xAF7AC5FFU, 2.0f * sc, fullClip);
    }

    RectBatch_pushRect(rb, Rect(0.0f, 0.0f, w, h), CornerRadius(0.0f),
                       0x00000000U, 0x00E5FFFFU, borderW, fullClip);

    RectBatch_render(rb, gfx, frameArena, CompositeSurface_image(cs));
    Surface_present(surf, true);
    CompositeSurface_markComposed(cs);

    lab_setFrameCount(st, lab_frameCount(st) + 1);
    lab_setDirty(st, false);
}

static fn onLabResizePaint(any userdata, u32 widthPx, u32 heightPx, f32 scale)
{
    TrafficLightLabState *st = (TrafficLightLabState*) userdata;
    MacOSWindow win = lab_win(st);
    bool inDrag = win.pointer && win.pointer != FREED
        && macOSWindow_isInLiveResize(win)
        && !macOSWindow_isInFullscreenTransition(win);
    renderLabFrame(st, widthPx, heightPx, scale, inDrag);
}

static fn onLabOcclusion(any userdata, bool visible)
{
    TrafficLightLabState *st = (TrafficLightLabState*) userdata;
    CompositeSurface *cs = lab_cs(st);
    if(!cs)
        return;

    Surface_setPurgeable(CompositeSurface_surface(cs), !visible);
    if(visible)
        lab_setDirty(st, true);
}

static fn onLabMinimized(any userdata, bool minimized)
{
    TrafficLightLabState *st = (TrafficLightLabState*) userdata;
    CompositeSurface *cs = lab_cs(st);
    if(!cs)
        return;

    Surface_setPurgeable(CompositeSurface_surface(cs), minimized);
    if(!minimized)
        lab_setDirty(st, true);
}

static string lightName(u32 idx)
{
    if(idx == (u32) MACOS_TRAFFIC_LIGHT_MINIMIZE)
        return "YELLOW(min)";

    if(idx == (u32) MACOS_TRAFFIC_LIGHT_ZOOM)
        return "GREEN(zoom)";

    return "RED(close)";
}

static fn printTrafficLightState(MacOSWindow win)
{
    if(!win.pointer || win.pointer == FREED)
        return;

    u32 slot0 = 0;
    u32 slot1 = 1;
    u32 slot2 = 2;

    for(u32 light = 0; light < 3; light++)
    {
        u32 pos = macOSWindow_trafficLightIndex(win, (MacOSTrafficLight) light);
        if(pos == 0)
        {
            slot0 = light;
        }
        else if(pos == 1)
        {
            slot1 = light;
        }
        else
        {
            slot2 = light;
        }
    }

    print("  order=[", lightName(slot0), ", ", lightName(slot1), ", ", lightName(slot2), "]");
    print("  enabled: close=", macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE),
          " min=", macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_MINIMIZE),
          " zoom=", macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_ZOOM));
    print("  visible: close=", macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_CLOSE),
          " min=", macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE),
          " zoom=", macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_ZOOM));
}

static fn applyOrder(MacOSWindow win, u32 perm)
{
    switch(perm % 6)
    {
        case 1:
            macOSWindow_setTrafficLightOrder(win,
                                             MACOS_TRAFFIC_LIGHT_MINIMIZE,
                                             MACOS_TRAFFIC_LIGHT_ZOOM,
                                             MACOS_TRAFFIC_LIGHT_CLOSE);
            break;

        case 2:
            macOSWindow_setTrafficLightOrder(win,
                                             MACOS_TRAFFIC_LIGHT_ZOOM,
                                             MACOS_TRAFFIC_LIGHT_CLOSE,
                                             MACOS_TRAFFIC_LIGHT_MINIMIZE);
            break;

        case 3:
            macOSWindow_setTrafficLightOrder(win,
                                             MACOS_TRAFFIC_LIGHT_ZOOM,
                                             MACOS_TRAFFIC_LIGHT_MINIMIZE,
                                             MACOS_TRAFFIC_LIGHT_CLOSE);
            break;

        case 4:
            macOSWindow_setTrafficLightOrder(win,
                                             MACOS_TRAFFIC_LIGHT_MINIMIZE,
                                             MACOS_TRAFFIC_LIGHT_CLOSE,
                                             MACOS_TRAFFIC_LIGHT_ZOOM);
            break;

        case 5:
            macOSWindow_setTrafficLightOrder(win,
                                             MACOS_TRAFFIC_LIGHT_CLOSE,
                                             MACOS_TRAFFIC_LIGHT_ZOOM,
                                             MACOS_TRAFFIC_LIGHT_MINIMIZE);
            break;

        case 0:
        default:
            macOSWindow_setTrafficLightOrder(win,
                                             MACOS_TRAFFIC_LIGHT_CLOSE,
                                             MACOS_TRAFFIC_LIGHT_MINIMIZE,
                                             MACOS_TRAFFIC_LIGHT_ZOOM);
            break;
    }
}

static fn onLabKey(any userdata, i32 keyCode, u32 modifiers, bool down, bool isRepeat)
{
    (discard) modifiers;
    (discard) isRepeat;

    if(!down || keyCode != KEYCODE_ESC)
        return;

    TrafficLightLabState *st = (TrafficLightLabState*) userdata;
    MacOSWindow win = lab_win(st);
    if(win.pointer && win.pointer != FREED)
        macOSWindow_setShouldClose(win, true);
}

static fn onLabText(any userdata, string utf8Text)
{
    TrafficLightLabState *st = (TrafficLightLabState*) userdata;
    MacOSWindow win = lab_win(st);
    if(!win.pointer || win.pointer == FREED || !utf8Text || utf8Text[0] == 0)
        return;

    utf8 ch = utf8Text[0];

    if(ch == '1')
    {
        bool next = !macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE);
        macOSWindow_setTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_CLOSE, next);
        print("[1] toggle CLOSE enabled = ", next);
        printTrafficLightState(win);
    }
    else if(ch == '2')
    {
        bool next = !macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_MINIMIZE);
        macOSWindow_setTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_MINIMIZE, next);
        print("[2] toggle MINIMIZE enabled = ", next);
        printTrafficLightState(win);
    }
    else if(ch == '3')
    {
        bool next = !macOSWindow_isTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_ZOOM);
        macOSWindow_setTrafficLightEnabled(win, MACOS_TRAFFIC_LIGHT_ZOOM, next);
        print("[3] toggle ZOOM enabled = ", next);
        printTrafficLightState(win);
    }
    else if(ch == '4')
    {
        bool next = !macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_CLOSE);
        macOSWindow_setTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_CLOSE, next);
        print("[4] toggle CLOSE visible = ", next);
        printTrafficLightState(win);
    }
    else if(ch == '5')
    {
        bool next = !macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE);
        macOSWindow_setTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_MINIMIZE, next);
        print("[5] toggle MINIMIZE visible = ", next);
        printTrafficLightState(win);
    }
    else if(ch == '6')
    {
        bool next = !macOSWindow_isTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_ZOOM);
        macOSWindow_setTrafficLightVisible(win, MACOS_TRAFFIC_LIGHT_ZOOM, next);
        print("[6] toggle ZOOM visible = ", next);
        printTrafficLightState(win);
    }
    else if(ch == 'o' || ch == 'O')
    {
        u32 nextOrder = (lab_orderIndex(st) + 1) % 6;
        lab_setOrderIndex(st, nextOrder);
        applyOrder(win, nextOrder);
        print("[O] cycled traffic light order");
        printTrafficLightState(win);
    }
    else if(ch == 'p' || ch == 'P')
    {
        bool nextCustom = !lab_customOrigin(st);
        lab_setCustomOrigin(st, nextCustom);
        if(nextCustom)
        {
            macOSWindow_setTrafficLightPosition(win, 24.0f, 18.0f);
            print("[P] custom traffic light origin (24, 18)");
        }
        else
        {
            macOSWindow_resetTrafficLights(win);
            lab_setOrderIndex(st, 0);
            print("[P] restored system default origin");
        }
    }
    else if(ch == 'd' || ch == 'D')
    {
        u32 nextDeco = (lab_decoIndex(st) + 1) % 3;
        lab_setDecoIndex(st, nextDeco);
        WindowDecoration mode = WINDOW_DECORATION_STANDARD;
        if(nextDeco == 1)
        {
            mode = WINDOW_DECORATION_NAKED;
            print("[D] decoration = NAKED");
        }
        else if(nextDeco == 2)
        {
            mode = WINDOW_DECORATION_BORDERLESS;
            print("[D] decoration = BORDERLESS");
        }
        else
        {
            print("[D] decoration = STANDARD");
        }

        macOSWindow_setDecoration(win, mode);
        lab_setDirty(st, true);
    }
    else if(ch == 'b' || ch == 'B')
    {
        u32 nextBg = (lab_backdropIndex(st) + 1) % 4;
        lab_setBackdropIndex(st, nextBg);
        macOSWindow_setBackdrop(win, (MacOSBackdropMode) nextBg);
        print("[B] backdrop mode = ", nextBg);
        lab_setDirty(st, true);
    }
    else if(ch == 'r' || ch == 'R')
    {
        lab_setOrderIndex(st, 0);
        lab_setCustomOrigin(st, false);
        macOSWindow_resetTrafficLights(win);
        print("[R] reset traffic lights to defaults");
        printTrafficLightState(win);
    }
    else if(ch == 'q' || ch == 'Q')
    {
        macOSWindow_setShouldClose(win, true);
    }
}

i32 main()
{
    MacOSWindow win = macOSWindow("MacOSWindow -- Lock-Step Resize & Traffic Light Lab", 960, 640);
    if(!win.pointer || win.pointer == FREED)
    {
        fprint(stderr, "Failed to create MacOSWindow");
        return 1;
    }

    CompositorPool *pool = Compositor_pool();
    CompositorArena *assetArena = Compositor_assetArena();
    CompositorArena *frameArena = Compositor_frameArena();
    Graphics *gfx = Graphics(pool);
    if(!gfx || !assetArena || !frameArena)
    {
        fprint(stderr, "Failed to initialize Metal Graphics / Compositor arenas");
        macOSWindow_destroy(&win);
        return 1;
    }

    Compositor_bindGraphics(gfx);

    u32 initW = (u32) macOSWindow_widthPx(win);
    u32 initH = (u32) macOSWindow_heightPx(win);
    f32 scale = macOSWindow_displayScale(win);
    u32 screenW = macOSWindow_screenMaxWidthPx(win);
    u32 screenH = macOSWindow_screenMaxHeightPx(win);

    CompositeSurface cs;
    if(!CompositeSurface_initInPlace(&cs, gfx, assetArena, macOSWindow_surfaceLayer(win),
                                     initW, initH, PIXEL_FORMAT_RGBA8_UNORM, scale))
    {
        fprint(stderr, "Failed to initialize CompositeSurface");
        Graphics_destroy(gfx);
        macOSWindow_destroy(&win);
        return 1;
    }

    TrafficLightLabState state;
    lab_init(&state, win, gfx, frameArena, &cs, screenW, screenH);

    WindowEventCallbacks cb;
    memset(&cb, 0, sizeof(cb));
    cb.userdata = &state;
    cb.onResizePaint = onLabResizePaint;
    cb.onOcclusionChanged = onLabOcclusion;
    cb.onMinimizedChanged = onLabMinimized;
    cb.onKey = onLabKey;
    cb.onText = onLabText;
    macOSWindow_setCallbacks(win, &cb);

    macOSWindow_setDecoration(win, WINDOW_DECORATION_STANDARD);
    macOSWindow_setBackdrop(win, MACOS_BACKDROP_BLUR);
    macOSWindow_setVisible(win, true);
    macOSWindow_focus(win);

    print("=== MacOSWindow Lock-Step Resize + Traffic Light Lab ===");
    print("  driver=", Graphics_driverName(gfx),
          " screenBacking=", screenW, "x", screenH,
          " scale=", scale,
          " liquidGlass=", macOSWindow_hasLiquidGlass());
    print("  Drag edges, click green Fill/Zoom/Fullscreen, or minimize:");
    print("    Cyan 4px border + red top bar + green bottom bar stay glued 1:1");
    print("  1 / 2 / 3 : toggle ENABLED on Close, Minimize, Zoom");
    print("  4 / 5 / 6 : toggle VISIBLE on Close, Minimize, Zoom");
    print("  O         : cycle manual order (R-Y-G, Y-G-R, G-R-Y, G-Y-R, Y-R-G, R-G-Y)");
    print("  P         : toggle custom position (24, 18) vs default");
    print("  D         : cycle decoration (STANDARD / NAKED / BORDERLESS)");
    print("  B         : cycle backdrop (OPAQUE / TRANSPARENT / BLUR / LIQUID_GLASS)");
    print("  R         : reset traffic lights");
    print("  Q / Esc   : quit");
    printTrafficLightState(win);

    renderLabFrame(&state, (u32) macOSWindow_widthPx(win), (u32) macOSWindow_heightPx(win),
                   macOSWindow_displayScale(win), false);

    while(!macOSWindow_shouldClose(win))
    {
        macOSWindow_waitEvents();

        if(lab_dirty(&state) && !macOSWindow_shouldClose(win))
        {
            renderLabFrame(&state,
                           (u32) macOSWindow_widthPx(win),
                           (u32) macOSWindow_heightPx(win),
                           macOSWindow_displayScale(win),
                           false);
        }
    }

    CompositeSurface_deinit(&cs);
    Graphics_destroy(gfx);
    macOSWindow_destroy(&win);
    Compositor_arenaShutdown();

    return 0;
}
