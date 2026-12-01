# dumb-ass-window (`graphvex/window`)

opens a window then paints when told then resizes without gapping itself, and shuts up at 0% CPU when nothing is happening. That is the whole job.

i call that "immediate on demand".. not just "immediate mode gui", no "dear" in it too.

```bash
# Headless automated suite (run from the ~v workspace hub)
cmake --build worktree/build --target graphvex_window_test_window_test && ./worktree/build/graphvex_window_test_window_test

# Interactive lock-step resize + collage + traffic-light lab
cmake --build worktree/build --target graphvex_window_test_window_manual_test && ./worktree/build/graphvex_window_test_window_manual_test
```

## Why This Repo Has That Name

Every cross-platform window library eventually creates some sort of main-character syndrome. It starts by opening an window of any type, and six months later it has a fake-generic `setTrafficLightMicaWaylandFractionalScaleHintMinusIconSquareAndX()` that is a silent no-op on two operating systems and a segfault on the third. Worse, it tries to resize on a background thread while a window renderer is in the middle of a window rendering process processed on its operating systrem (especially WindowServer because it does not like IMMEDIATE at all and prefer mailboxing), producing that classic rubber-band stutter everyone pretends is "just how macOS works". and its not even a macOS problem, thats like.... in EVERY single OS in every single project as an "industry standard"

and glfw suffers that same stubborn problem oh my god????

`dumb-ass-window` exists to be aggressively, because its dumb. made by a [dum dum](https://github.com/vex-graph), to make things easier!

### Window -> ( WindowConfig | WindowEffect | WindowEvent) -> Frame (for everything)

- `lifetime` below gives it a bare OS window handle (`Window`: constructor, destroyer, native handle -- nothing else).
- `graphvex/graphvex` below gives it a GPU `Surface` backed by a 3-slot `IOSurface` ring.
- `dumb-ass-window` wires OS chrome, backdrops, events, physical monitor scale, and atomic lock-step resize presentation.
- `darling`'s' (`Frame`) above picks the real OS class behind `#if defined(VEX_PLATFORM_*)` and builds the actual UI.

No generic "lowest common denominator" abstraction theater. If macOS has traffic lights and `NSGlassEffectView`, they live in `macos/`. If Windows has DWM Mica and corner preferences, they live in `win32/`. If Wayland has `xdg-decoration` and `app_id`, they live in `wayland/`. None of them have to pretend the other two exist.

No more custom engine `while();`s, its already there for you, use darling, prototype. boom! simple as that!

## How It Works (And Why It Does Not Jitter)

1. **Thread 0 presents and does nothing else.**
2. **Allocate once at screen size, crop with `contentsRect`.** (i call it "scissoring", i know that sounds bad lol)
3. **Atomic lock-step resize inside AppKit's open transaction.** (everything atomic so that nobody is telling which is first, I WANT THEM AT THE SAME TIME!)
4. **Real physical monitor scale.** boom. painted... no bs. just works

## Future Work

- Live hardware verification and native backend bring-up for `Win32Window` (Windows x86_64/arm64) and `WaylandWindow` (Linux x86_64/arm64).
- True physical-panel scale probing on Win32 (`DISPLAYCONFIG` / EDID) and Wayland (`wl_output` native mode vs fractional scale).
- Multi-monitor hot-plug and mixed-DPI drag transitions across mismatched displays.

## Scope and Limitations

- **macOS arm64 proven:** `MacOSWindow`, atomic `contentsRect` resize, traffic lights, backdrops, and `window_test` are verified live on Apple Silicon. `Win32Window` and `WaylandWindow` are compile-guarded platform seams awaiting native host runs.
- **Private engine plumbing:** Functions use lowercase-leading private prefixes (`macOSWindow_*`, `win32Window_*`, `waylandWindow_*`). End-app developers talk to `darling`'s `Frame`, not directly to this repo.
- **Refuses to own:** `Panel`, layout math, hit-testing, widgets, shaders, GPU memory pools, OS menus/file dialogs (`lifetime/dialog/`), or background render threads (`datamosh`, `meld`).
- **Window presentation stays at Thread 0 at all times, in different forms**: If you will process any program of the sort, you offload it into a different thread and process it there and let Thread 0 only for rendering (just like any engine loop.)
