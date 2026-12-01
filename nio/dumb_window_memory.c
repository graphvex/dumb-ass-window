#include "vex.h"
#include "nio/dumb_window_memory.h"

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: DumbWindowMemory (graphvex/window/nio/dumb_window_memory.c)
 * ============================================================================
 * Owns the single CPU MemoryArena for dumb-ass-window, drawn from re's pool.
 * WindowChrome and CompositeWindow blocks live here; nothing in this repo allocates
 * any other way. The arena is created lazily on first use and destroyed by
 * DumbWindow_arenaShutdown, which also releases any block still live.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * MODULE: DumbWindowMemory (nio/dumb_window_memory)
 * ============================================================================
 * --FUNCTIONS----------------------------
 * public   DumbWindow_arena           lazy CPU MemoryArena for the repo
 * public   DumbWindow_arenaShutdown   destroys the arena and clears the slot
 * ============================================================================
 */

static MemoryArena *dumbWindowArena = nullptr;

MemoryArena *DumbWindow_arena()
{
    if (dumbWindowArena == nullptr)
        dumbWindowArena = MemoryArena();

    return dumbWindowArena;
}

fn DumbWindow_arenaShutdown()
{
    if (dumbWindowArena == nullptr)
        return;

    MemoryArena_destroy(dumbWindowArena);
    dumbWindowArena = nullptr;
}
