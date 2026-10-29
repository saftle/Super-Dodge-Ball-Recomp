/*
 * sdb_demo_ui.cpp - the in-game replay browser (ImGui overlay).
 *
 * Pattern: mirrors cyc_state_ui.cpp -- a self-contained ImGui window that
 * scans a directory on open, renders its own content during cyc_ui_render's
 * ImGui frame, and handles its own keyboard/controller navigation through
 * ImGui's IO system (cyc_ui_imgui.cpp feeds all SDL events to ImGui).
 *
 * The browser is opened by the game's menu action callback (the "Browse
 * Replays" row in sdb_demo.c), which calls sdb_demo_ui_open(). The engine's
 * patched run_action (004-game-ui-overlay-hook) calls ui_is_open() after the
 * callback returns; if true, it closes the runtime menu so the overlay has
 * the foreground.
 *
 * Input routing: when the browser is open, cyc_ui_menu_open() returns true
 * (the game is paused), and cyc_ui_nav() returns early (keyboard/controller
 * events pass through to ImGui via ImGui_ImplSDL2_ProcessEvent instead of the
 * runtime menu).
 *
 * No thumbnail/preview: the SDL renderer is not available to game code, and
 * the demo archive format does not store a preview image. The browser shows
 * only the file name, last-modified date, and frame count (parsed from
 * meta.json).
 */
#include "sdb_demo_ui.h"
#include "sdb_demo.h"

#include "imgui.h"
#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <stdarg.h>
#include <unistd.h>

namespace {
/* Metadata parsed from an archive's meta.json. */
struct Entry {
    char name[256];     /* filename without .sdbdemo */
    char path[1024];    /* full path */
    char date[48];      /* last-write time string */
    int frame_count;    /* from meta.json, -1 if unknown */
    int anchor_frame;   /* from meta.json, -1 if unknown */
};

Entry s_entries[64];
int s_entry_count = 0;

bool s_open = false;
int s_selected = -1;
bool s_scroll_selection = false;
char s_message[256];

static void set_message(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_message, sizeof(s_message), fmt, ap);
    va_end(ap);
    fprintf(stderr, "[sdb replays] %s\n", s_message);
    fflush(stderr);
}

/* Scan the directory for .sdbdemo files. Called on open and after recording
 * stops. */
static void scan_directory()
{
    s_entry_count = 0;
    s_selected = 0;
    s_scroll_selection = true;

    char dir[1024];
    sdb_demo_dir(dir, sizeof(dir));

    DIR *d = opendir(dir);
    if (!d) {
        set_message("no replays directory at %s", dir);
        return;
    }

    struct dirent *de;
    while ((de = readdir(d)) && s_entry_count < 64) {
        if (de->d_name[0] == '.') continue;
        size_t len = strlen(de->d_name);
        if (len < 8 || strcmp(de->d_name + len - 8, ".sdbdemo") != 0) continue;

        Entry &e = s_entries[s_entry_count];
        memset(&e, 0, sizeof(e));
        snprintf(e.name, sizeof(e.name), "%.*s", (int)(len - 8), de->d_name);
        snprintf(e.path, sizeof(e.path), "%s/%s", dir, de->d_name);
        e.frame_count = -1;
        e.anchor_frame = -1;

        struct stat st;
        if (stat(e.path, &st) == 0) {
            struct tm *lt = localtime(&st.st_mtime);
            strftime(e.date, sizeof(e.date), "%Y-%m-%d %H:%M", lt);
        }

        /* Parse meta.json from the archive for frame_count and anchor_frame.
         * The archive format:
         *   magic "SDBDEMO" (8 bytes) | version (4) | nfiles (4)
         *   per file: name_len (2) | name (name_len) | data_size (8) | data
         */
        FILE *f = fopen(e.path, "rb");
        if (f) {
            unsigned char hdr[16];
            if (fread(hdr, 1, 16, f) == 16 &&
                memcmp(hdr, "SDBDEMO", 8) == 0) {
                uint32_t nfiles;
                memcpy(&nfiles, hdr + 12, 4);
                for (uint32_t i = 0; i < nfiles && i < 16; i++) {
                    uint16_t nlen;
                    if (fread(&nlen, 2, 1, f) != 1) break;
                    if (nlen >= 256) break;
                    char fname[256];
                    if (nlen > 0) {
                        if (fread(fname, 1, nlen, f) != nlen) break;
                    }
                    fname[nlen] = '\0';
                    uint64_t dsize;
                    if (fread(&dsize, 8, 1, f) != 1) break;
                    if (!strcmp(fname, "meta.json") && dsize > 0 && dsize < 65536) {
                        char *buf = (char *)malloc((size_t)dsize + 1);
                        if (buf) {
                            if (fread(buf, 1, (size_t)dsize, f) == (size_t)dsize) {
                                buf[dsize] = '\0';
                                char *p = strstr(buf, "anchor_frame");
                                if (p) sscanf(p, "%*[^:]:%d", &e.anchor_frame);
                                p = strstr(buf, "frame_count");
                                if (p) sscanf(p, "%*[^:]:%d", &e.frame_count);
                            }
                            free(buf);
                        }
                        break;  /* found meta.json, skip rest */
                    }
                    /* Skip this file's data. */
                    if (fseek(f, (long)dsize, SEEK_CUR) != 0) break;
                }
            }
            fclose(f);
        }

        s_entry_count++;
    }
    closedir(d);
}

}  // namespace

extern "C" {

void sdb_demo_ui_open(void)
{
    scan_directory();
    set_message("Replay browser opened (%d entries)", s_entry_count);
    s_open = true;
    s_selected = 0;
}

void sdb_demo_ui_close(void)
{
    s_open = false;
}

void sdb_demo_ui_refresh(void)
{
    if (s_open) scan_directory();
}

/* The ui_is_open callback: returns true when the browser overlay is open. */
bool sdb_demo_ui_is_open(void *ctx)
{
    (void)ctx;
    return s_open;
}

/* The ui_render callback: renders the ImGui browser window. Called from
 * cyc_ui_render's ImGui frame (after NewFrame, before Render). */
void sdb_demo_ui_render(void *ctx)
{
    (void)ctx;
    if (!s_open) return;

    /* Use the default font ImGui was initialised with. Loading a new font
     * here (after NewFrame) leaves the atlas texture unbuilt for this frame,
     * which causes undefined behaviour when PushFont is called. The engine's
     * cyc_ui_init already added a default font to the atlas. */
    ImFont *font = ImGui::GetIO().Fonts->Fonts[0];
    bool pushed_font = false;
    if (font) { ImGui::PushFont(font); pushed_font = true; }

    ImGuiViewport *vp = ImGui::GetMainViewport();
    float w = vp->WorkSize.x * 0.96f;
    if (w > 1200.0f) w = 1200.0f;
    ImVec2 size(ImVec2(w, vp->WorkSize.y * 0.94f));
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x / 2,
                                    vp->WorkPos.y + vp->WorkSize.y / 2),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.055f, 0.07f, 0.10f, 1));

    bool visible = true;
    ImGui::Begin("Replays", &visible,
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove);

    if (!visible) {
        s_open = false;
        ImGui::End();
        ImGui::PopStyleColor();
        if (pushed_font) ImGui::PopFont();
        return;
    }

    int state = sdb_demo_state();
    bool playing = (state == SDB_DEMO_PLAYING || state == SDB_DEMO_PAUSED);
    if (state == 1) {
        ImGui::TextWrapped("Recording in progress. Stop recording first.");
    } else if (state == 2) {
        ImGui::TextWrapped("Playing replay at frame %ld. Use Pause/Resume to inspect.",
                           sdb_demo_current_frame());
    } else if (state == 3) {
        ImGui::TextWrapped("Paused at frame %ld. Use Resume to continue, or Stop to abort.",
                           sdb_demo_current_frame());
    }

    ImGui::TextWrapped("Enter / A: load   Escape / B: close   Arrow keys: navigate");
    ImGui::Separator();

    if (s_entry_count == 0) {
        ImGui::TextWrapped("No .sdbdemo replay files found in the replays directory.");
    } else {
        ImGui::BeginChild("entries", ImVec2(0, playing ? -140 : -100), true);
        float width = ImGui::GetContentRegionAvail().x;
        for (int i = 0; i < s_entry_count; ++i) {
            ImGui::PushID(i);
            char label[320];
            if (s_entries[i].frame_count > 0) {
                snprintf(label, sizeof(label), "%s (%d frames, anchor %d)",
                         s_entries[i].name, s_entries[i].frame_count,
                         s_entries[i].anchor_frame);
            } else {
                snprintf(label, sizeof(label), "%s", s_entries[i].name);
            }
            if (ImGui::Selectable(label, s_selected == i, 0,
                                   ImVec2(width, 24))) {
                s_selected = i;
            }
            if (ImGui::IsItemClicked() && s_selected == i) {
                if (sdb_demo_load_archive_path(s_entries[i].path))
                    s_open = false;
                else
                    set_message("Could not load %s", s_entries[i].name);
            }
            if (s_selected == i) {
                ImVec2 lo = ImGui::GetItemRectMin();
                ImVec2 hi = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRect(lo, hi,
                                                     IM_COL32(100, 178, 255, 255),
                                                     3, 0, 2);
                if (s_scroll_selection) ImGui::SetScrollHereY(0.5f);
            }
            ImGui::TextUnformatted(s_entries[i].date);
            ImGui::PopID();
        }
        ImGui::EndChild();
        s_scroll_selection = false;
    }

    float button_w = 190.0f;
    float avail = (ImGui::GetContentRegionAvail().x - 16) / 3;
    if (avail < button_w) button_w = avail;
    if (ImGui::Button("Load", ImVec2(button_w, 36))) {
        if (s_selected >= 0 && s_selected < s_entry_count) {
            if (sdb_demo_load_archive_path(s_entries[s_selected].path))
                s_open = false;
            else
                set_message("Could not load %s", s_entries[s_selected].name);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh", ImVec2(button_w, 36))) {
        scan_directory();
    }

    if (state != 1) {
        ImGui::SameLine();
        if (ImGui::Button("Start Recording", ImVec2(button_w, 36))) {
            char tbuf[32];
            snprintf(tbuf, sizeof tbuf, "record_%ld", (long)time(nullptr));
            sdb_demo_start_name(tbuf);
            set_message("Recording started");
            s_open = false;
        }
    } else {
        ImGui::SameLine();
        if (ImGui::Button("Stop Recording", ImVec2(button_w, 36))) {
            sdb_demo_stop_save();
            scan_directory();
            set_message("Recording saved");
        }
    }

    /* Playback control buttons shown when a replay is loaded. */
    if (playing) {
        if (state == SDB_DEMO_PAUSED) {
            if (ImGui::Button("Resume", ImVec2(button_w, 36))) {
                sdb_demo_resume();
                set_message("Resuming replay");
            }
        } else {
            if (ImGui::Button("Pause", ImVec2(button_w, 36))) {
                sdb_demo_pause();
                set_message("Replay paused");
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Stop Watching", ImVec2(button_w, 36))) {
            sdb_demo_stop_playback();
            set_message("Replay stopped");
        }
    }

    ImGui::SameLine();
    if (ImGui::Button("Close", ImVec2(110, 36)))
        s_open = false;

    ImGui::Spacing();
    ImGui::TextWrapped("%s", s_message);
    ImGui::End();
    ImGui::PopStyleColor();
    if (pushed_font) ImGui::PopFont();
}

}  // extern "C"
