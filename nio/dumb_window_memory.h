#ifndef NIO_DUMB_WINDOW_MEMORY_H
#define NIO_DUMB_WINDOW_MEMORY_H

/**
 * nio/dumb_window_memory.h -- the one CPU MemoryArena owned by dumb-ass-window.
 * Every MacOSWindow, Win32Window, and WaylandWindow is allocated from it.
 */

#include "vex.h"
#include "nio/mem.h"

/**
 * Lazily creates and returns the repo-wide CPU arena.
 * @return the non-null arena, or nullptr when the OS refuses the pages
 */
MemoryArena *DumbWindow_arena();

/** Destroys the arena; every block still live in it is released. */
fn DumbWindow_arenaShutdown();

#endif
