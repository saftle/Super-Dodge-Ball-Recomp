/*
 * sdb_demo_ui.h - the in-game replay browser, an ImGui overlay.
 *
 * Follows the cyc_state_ui pattern: an overlay window that lists .sdbdemo files
 * from the replays directory dynamically (scanned on open, not built once at
 * startup like the old static menu rows), and lets the player load a replay or
 * start/stop recording.
 *
 * The overlay is rendered through the host's ui_render callback (upstream
 * nesrecomp PR #94; carried here as patch 004 until the pin passed its merge),
 * which fires inside cyc_ui_render's ImGui frame.
 * Input is routed through ImGui's own IO system (cyc_ui_imgui.cpp calls
 * ImGui_ImplSDL2_ProcessEvent for every event), so mouse/keyboard/controller
 * navigation works without a separate event handler.
 *
 * No thumbnail/preview: the SDL renderer is not available to game code, and
 * the demo archive format does not store a preview image. The browser shows
 * only the file name, last-modified date, and frame count (parsed from
 * meta.json).
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

/* The ui_is_open / ui_render callbacks (CycHostExtras fields). */
#ifdef __cplusplus
extern "C" {
#endif
bool sdb_demo_ui_is_open(void *ctx);
void sdb_demo_ui_render(void *ctx);
/* Open / close the browser. Called from the game's menu action callback. */
void sdb_demo_ui_open(void);
void sdb_demo_ui_close(void);
void sdb_demo_ui_refresh(void);
#ifdef __cplusplus
}
#endif
