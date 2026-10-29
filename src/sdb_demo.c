/*
 * sdb_demo.c - the demo capture / replay system.
 *
 * A "Replays" feature: record a play session and replay it later from the same
 * point, with the same inputs. The capture is a single self-contained .sdbdemo
 * file storing the machine state at recording start (the RNG anchor), the
 * input schedule, the mod configuration and metadata -- no screenshots, no
 * build environment, no external tools.
 *
 * Recording and replay both run inside the released game binary via three
 * surfaces: the in-game menu (Replays section), CLI options (--demo-record /
 * --demo-play / --demo-list) and TCP debug commands (demo_start / demo_stop /
 * demo_list / demo_load).
 *
 * The capture is a custom binary archive (no external dependencies -- the
 * engine's cyc_png.c deliberately has none, upstream README.md:354). It holds
 * four files: state.cycstate (the save state, the RNG anchor), inputs.input
 * (the recorded schedule), meta.json and mods/state.toml.
 *
 * Replay feeds inputs through cyc_session_logical_input(), a public API from
 * cyc_session.h, called from the frame_begin callback. This works in both the
 * headless and windowed hosts without modifying the submodule, because both
 * call it before cyc_session_frame_begin().
 *
 * This is a separate translation unit from sdb_host_extras.c the same way
 * sdb_cheats.c is: it is a different kind of thing. Cheats WRITE guest RAM; the
 * demo system READS and REPLAYS it. It shares nothing with the presentation
 * mods but the host extras struct.
 */
#include "cyc_host_extras.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_render.h"
#include "cyc_video.h"
#include "cyc_session.h"
#include "cyc_state.h"
#include "cyc_ring.h"
#include "cyc_tcp.h"
#include "cyc_settings.h"
#include "mod_runtime.h"
#include "recomp_runtime_ui.h"

#include "sdb_demo.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include <direct.h>
#endif
#include <time.h>
#include <unistd.h>

#define SDB_DEMO_MAX_STEPS  65536
#define SDB_DEMO_MAX_FILES  8
#define SDB_DEMO_NAME_LEN   256
#define SDB_DEMO_PATH_LEN   1024
#define SDB_DEMO_BUF_LEN    65536

/* ---- demo state ---- */
static int s_demo_state = SDB_DEMO_IDLE;
static long s_demo_anchor = 0;
static char s_demo_name[SDB_DEMO_NAME_LEN];
static char s_demo_input_path[SDB_DEMO_PATH_LEN];
static char s_demo_state_path[SDB_DEMO_PATH_LEN];
static char s_demo_archive_path[SDB_DEMO_PATH_LEN];
static int s_demo_list_requested = 0;

/* Replay: parsed input schedule */
static SdbInputStep *s_demo_steps;
static int s_demo_step_count;
static int s_demo_step_next;
static uint8_t s_demo_held[2];

static int sdb_demo_hex(const char *s, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        int c = (unsigned char)s[i], d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        v = (v << 4) | d;
    }
    return v;
}

static int sdb_demo_all_hex(const char *s, int n)
{
    for (int i = 0; i < n; i++)
        if (!isxdigit((unsigned char)s[i])) return 0;
    return 1;
}

/* Demo directory, beside the executable. Public so sdb_demo_ui.cpp can find
 * .sdbdemo files for its browser. cyc_settings_default_path() returns
 * ".../config.ini", so strip the filename and append the directory name. */
void sdb_demo_dir(char *out, size_t n)
{
    const char *base = cyc_settings_default_path();
    snprintf(out, n, "%s", base);
    char *cut = strrchr(out, '/'), *bcut = strrchr(out, '\\');
    if (bcut > cut) cut = bcut;
    if (cut) snprintf(cut + 1, n - (size_t)(cut + 1 - out), "%s", SDB_DEMO_DIR);
    else snprintf(out, n, "%s", SDB_DEMO_DIR);
}

/* Validate a demo name: no path traversal, no separators. */
static int sdb_demo_valid_name(const char *name)
{
    if (!name || !*name) return 0;
    for (const char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') return 0;
    }
    return 1;
}

static void sdb_demo_archive_path_for(const char *name, char *out, size_t n)
{
    char dir[SDB_DEMO_PATH_LEN];
    sdb_demo_dir(dir, sizeof dir);
    snprintf(out, n, "%s/%s.sdbdemo", dir, name);
}

/* ------------------------------------------------------------------------- *
 * input parser
 * ------------------------------------------------------------------------- */

/* Case-insensitive name match, like cyc_host.c's name_is. */
static int sdb_demo_name_is(const char *s, size_t n, const char *name)
{
    for (size_t i = 0; i < n && name[i]; i++) {
        char a = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
        if (a != name[i]) return 0;
    }
    return n > 0;
}

/* Parse one button token into a mask, matching cyc_host.c's parse_buttons. */
static uint8_t sdb_demo_parse_buttons(const char *s)
{
    static const struct { const char *name; uint8_t bit; } NAMES[] = {
        { "A", 0x80 },     { "B", 0x40 },    { "SELECT", 0x20 }, { "START", 0x10 },
        { "UP", 0x08 },    { "DOWN", 0x04 }, { "LEFT", 0x02 },   { "RIGHT", 0x01 },
    };
    uint8_t b = 0;
    while (*s) {
        while (*s == '+' || *s == ' ' || *s == '\t') s++;
        size_t n = 0;
        while (s[n] && s[n] != '+' && s[n] != ' ' && s[n] != '\t' &&
               s[n] != '\n' && s[n] != '\r') n++;
        if (!n) break;
        for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++) {
            if (sdb_demo_name_is(s, n, NAMES[i].name)) {
                b |= NAMES[i].bit;
                break;
            }
        }
        s += n;
    }
    return b;
}

/* Parse the .input schedule the host uses (cyc_host.c load_input), including
 * the "N:" port prefix (1=port 0, 2=port 1, 0-indexed like the host) and the
 * DISK_ events. Returns a malloc'd array. */
static SdbInputStep *sdb_demo_parse_input(const char *path, int *count)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "demo: cannot read input %s\n", path);
        return NULL;
    }

    int cap = 1024, n = 0;
    SdbInputStep *steps = (SdbInputStep *)malloc((size_t)cap * sizeof(*steps));
    if (!steps) { fclose(f); return NULL; }

    char line[512];
    long last = -1;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || !*p) continue;

        char *end;
        long frame = strtol(p, &end, 10);
        if (end == p) continue;
        p = end;
        while (*p == ' ' || *p == '\t') p++;

        /* DISK_EJECT / DISK_SELECT / DISK_INSERT: not a button step. */
        if (!strncmp(p, "DISK_", 5)) continue;

        if (frame < 0 || frame < last) continue;
        last = frame;

        uint8_t port = 0;
        if (p[0] >= '1' && p[0] <= '4' && p[1] == ':') {
            port = (uint8_t)(p[0] - '1');
            p += 2;
        }

        if (n >= cap) {
            cap *= 2;
            SdbInputStep *g = (SdbInputStep *)realloc(steps, (size_t)cap * sizeof(*steps));
            if (!g) { free(steps); fclose(f); return NULL; }
            steps = g;
        }
        steps[n].frame = frame;
        steps[n].port = port;
        steps[n].buttons = (*p == '-') ? 0 : sdb_demo_parse_buttons(p);
        n++;
    }
    fclose(f);
    *count = n;
    return steps;
}

static void sdb_demo_free_steps(void)
{
    free(s_demo_steps);
    s_demo_steps = NULL;
    s_demo_step_count = 0;
    s_demo_step_next = 0;
}

/* Feed replay inputs for the frame about to run. Called from
 * sdb_demo_frame_begin, after the host's input commit. */
static void sdb_demo_feed(long frame)
{
    if (s_demo_state != SDB_DEMO_PLAYING || !s_demo_steps) return;

    while (s_demo_step_next < s_demo_step_count &&
           s_demo_steps[s_demo_step_next].frame <= frame) {
        SdbInputStep *s = &s_demo_steps[s_demo_step_next];
        uint8_t buttons[2];
        /* Port is 0-indexed: 0=player 1, 1=player 2. */
        if (s->port == 0) buttons[0] = s->buttons; else buttons[0] = s_demo_held[0];
        if (s->port == 1) buttons[1] = s->buttons; else buttons[1] = s_demo_held[1];
        cyc_session_logical_input(buttons, 2);
        s_demo_held[0] = buttons[0];
        s_demo_held[1] = buttons[1];
        s_demo_step_next++;
    }

/* The game reads controllers at $4016/$4017 via the APU's hardware shift
     * registers (apu.buttons), not g_logical_input.  The host loop already
     * called cyc_set_controller() with the live keyboard/joystick state BEFORE
     * this frame-begin callback runs, so without overriding it the host input
     * would override the replay.  --window-input sidesteps this by patching
     * st.buttons in place before the host publishes; we publish afterwards. */
    cyc_set_controller(0, s_demo_held[0]);
    cyc_set_controller(1, s_demo_held[1]);
}

/* ------------------------------------------------------------------------- *
 * playback control
 * ------------------------------------------------------------------------- */

/* Pause playback: the game stays on the current frame, inputs are not fed.
 * Host input is also blocked so the user cannot steer the paused machine. */
void sdb_demo_pause(void)
{
    if (s_demo_state == SDB_DEMO_PLAYING) {
        s_demo_state = SDB_DEMO_PAUSED;
        fprintf(stderr, "demo: paused at frame %ld\n", (long)cyc_ring_frame);
    }
}

/* Resume playback from a paused state. */
void sdb_demo_resume(void)
{
    if (s_demo_state == SDB_DEMO_PAUSED) {
        s_demo_state = SDB_DEMO_PLAYING;
        fprintf(stderr, "demo: resuming replay\n");
    }
}

/* Stop playback entirely and return to idle. The loaded steps are freed so the
 * host input takes over cleanly. */
void sdb_demo_stop_playback(void)
{
    if (s_demo_state == SDB_DEMO_PLAYING || s_demo_state == SDB_DEMO_PAUSED) {
        s_demo_state = SDB_DEMO_IDLE;
        sdb_demo_free_steps();
        memset(s_demo_held, 0, sizeof s_demo_held);
        /* Restore neutral controller state for the host. */
        cyc_set_controller(0, 0);
        cyc_set_controller(1, 0);
        fprintf(stderr, "demo: stopped replay\n");
    }
}

/* ------------------------------------------------------------------------- *
 * archive I/O
 * ------------------------------------------------------------------------- */

typedef struct {
    char name[SDB_DEMO_NAME_LEN];
    char *data;
    size_t size;
} SdbDemoFile;

typedef struct {
    SdbDemoFile files[SDB_DEMO_MAX_FILES];
    int count;
} SdbDemoArchive;

/* Write a .sdbdemo file. */
static int sdb_demo_write_archive(const char *path, SdbDemoArchive *ar)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "demo: cannot write %s\n", path);
        return 0;
    }

    fwrite(SDB_DEMO_MAGIC, 1, 8, f);
    uint32_t version = SDB_DEMO_VERSION;
    fwrite(&version, 4, 1, f);
    uint32_t nfiles = (uint32_t)ar->count;
    fwrite(&nfiles, 4, 1, f);

    for (int i = 0; i < ar->count; i++) {
        SdbDemoFile *sf = &ar->files[i];
        uint16_t nlen = (uint16_t)strlen(sf->name);
        fwrite(&nlen, 2, 1, f);
        fwrite(sf->name, 1, nlen, f);
        uint64_t dsize = (uint64_t)sf->size;
        fwrite(&dsize, 8, 1, f);
        if (sf->size) fwrite(sf->data, 1, sf->size, f);
    }
    fclose(f);
    return 1;
}

/* Read a .sdbdemo file into an archive struct. The data pointers point into
 * the malloc'd buffer, so the buffer must outlive the archive. */
static int sdb_demo_read_archive(const char *path, SdbDemoArchive *ar,
                                 uint8_t **buf_out, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "demo: cannot read %s\n", path);
        return 0;
    }

    fseek(f, 0, SEEK_END);
    long flen = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (flen < 16) {
        fprintf(stderr, "demo: %s is too small to be a demo\n", path);
        fclose(f);
        return 0;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)flen);
    if (!buf) { fclose(f); return 0; }
    if (fread(buf, 1, (size_t)flen, f) != (size_t)flen) {
        free(buf); fclose(f); return 0;
    }
    fclose(f);

    if (memcmp(buf, SDB_DEMO_MAGIC, 8) != 0) {
        fprintf(stderr, "demo: %s is not a demo capture\n", path);
        free(buf); return 0;
    }

    size_t off = 8;
    uint32_t version;
    memcpy(&version, buf + off, 4); off += 4;
    if (version != SDB_DEMO_VERSION) {
        fprintf(stderr, "demo: %s is version %u, not %d\n", path, version,
                SDB_DEMO_VERSION);
        free(buf); return 0;
    }

    uint32_t nfiles;
    memcpy(&nfiles, buf + off, 4); off += 4;
    if (nfiles > SDB_DEMO_MAX_FILES) {
        fprintf(stderr, "demo: %s holds %u files, more than %d\n", path, nfiles,
                SDB_DEMO_MAX_FILES);
        free(buf); return 0;
    }

    memset(ar, 0, sizeof *ar);
    for (uint32_t i = 0; i < nfiles; i++) {
        if (off + 2 > (size_t)flen) { free(buf); return 0; }
        uint16_t nlen;
        memcpy(&nlen, buf + off, 2); off += 2;
        if (off + nlen + 8 > (size_t)flen) { free(buf); return 0; }
        if (nlen >= SDB_DEMO_NAME_LEN) { free(buf); return 0; }

        SdbDemoFile *sf = &ar->files[ar->count];
        memcpy(sf->name, buf + off, nlen);
        sf->name[nlen] = '\0';
        off += nlen;

        uint64_t dsize;
        memcpy(&dsize, buf + off, 8); off += 8;
        if (off + dsize > (size_t)flen) { free(buf); return 0; }
        sf->data = (char *)buf + off;
        sf->size = (size_t)dsize;
        off += dsize;
        ar->count++;
    }

    *buf_out = buf;
    *len_out = (size_t)flen;
    return 1;
}

static SdbDemoFile *sdb_demo_find(SdbDemoArchive *ar, const char *name)
{
    for (int i = 0; i < ar->count; i++)
        if (!strcmp(ar->files[i].name, name)) return &ar->files[i];
    return NULL;
}

/* ------------------------------------------------------------------------- *
 * recording
 * ------------------------------------------------------------------------- */

/* Start recording a demo. Takes a save state now -- the RNG anchor -- and
 * opens the temp input file. The existing sdb_input/s_rec machinery in
 * sdb_host_extras.c writes to it every frame. */
int sdb_demo_start(const char *name)
{
    if (!sdb_demo_valid_name(name)) {
        fprintf(stderr, "demo_start: name \"%s\" is not a legal file name\n", name);
        return 0;
    }

    char dir[SDB_DEMO_PATH_LEN];
    sdb_demo_dir(dir, sizeof dir);
#ifdef _WIN32
    _mkdir(dir);
#else
    mkdir(dir, 0755);
#endif

    sdb_demo_archive_path_for(name, s_demo_archive_path, sizeof s_demo_archive_path);

    /* If a capture with this name already exists, overwrite it. */
    snprintf(s_demo_name, sizeof s_demo_name, "%s", name);

    /* Temp paths for the recording session. */
    snprintf(s_demo_input_path, sizeof s_demo_input_path, "%s/.inputs.%d.input",
             dir, (int)getpid());
    snprintf(s_demo_state_path, sizeof s_demo_state_path, "%s/.state.%d.cycstate",
             dir, (int)getpid());

    /* Enable background capture before taking the save state. The option callback
     * (sdb_demo_option) runs BEFORE sdb_power_on, so cyc_render_capture_background
     * has not been called yet, and the save state would have no cyc.background record.
     * On load, the validate hook rejects a state without a record when the hook is
     * enabled, so the record must be present at save time. */
    cyc_render_capture_background(true);

    /* Take the save state: the RNG anchor. */
    {
        char err[256];
        if (!cyc_state_save_file(s_demo_state_path, err, sizeof err)) {
            fprintf(stderr, "demo: cannot save anchor state: %s\n", err);
            return 0;
        }
    }

    /* Open the input file and reuse the existing recording machinery.
     * sdb_host_extras.c's sdb_input() writes to s_rec every frame. */
    sdb_rec_start(s_demo_input_path);

    s_demo_anchor = (long)cyc_ring_frame;
    s_demo_state = SDB_DEMO_RECORDING;

    fprintf(stderr, "demo: recording \"%s\" from frame %ld\n", name, s_demo_anchor);
    return 1;
}

/* Stop recording and package the archive. */
int sdb_demo_stop(void)
{
    if (s_demo_state != SDB_DEMO_RECORDING) {
        fprintf(stderr, "demo: not recording\n");
        return 0;
    }

    /* Close the input file (writes the footer). */
    sdb_rec_close();

    /* Build the archive from the temp files + mod config + meta. */
    SdbDemoArchive ar;
    memset(&ar, 0, sizeof ar);

    /* 1. state.cycstate -- the save state. */
    {
        FILE *f = fopen(s_demo_state_path, "rb");
        if (!f) {
            fprintf(stderr, "demo: anchor state %s vanished\n", s_demo_state_path);
            return 0;
        }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        char *buf = (char *)malloc((size_t)sz);
        if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
            free(buf); fclose(f);
            fprintf(stderr, "demo: cannot read anchor state\n");
            return 0;
        }
        fclose(f);
        ar.files[ar.count].size = (size_t)sz;
        ar.files[ar.count].data = buf;
        snprintf(ar.files[ar.count].name, SDB_DEMO_NAME_LEN, "state.cycstate");
        ar.count++;
    }

    /* 2. inputs.input -- the recorded schedule. */
    {
        FILE *f = fopen(s_demo_input_path, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            char *buf = (char *)malloc((size_t)sz);
            if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
                free(buf);
            } else {
                ar.files[ar.count].size = (size_t)sz;
                ar.files[ar.count].data = buf;
                snprintf(ar.files[ar.count].name, SDB_DEMO_NAME_LEN, "inputs.input");
                ar.count++;
            }
            fclose(f);
        }
    }

    /* 3. mods/state.toml -- the mod config beside the executable. */
    {
        char dir[SDB_DEMO_PATH_LEN];
        char mods_state[SDB_DEMO_PATH_LEN];
        sdb_demo_dir(dir, sizeof dir);
        snprintf(mods_state, sizeof mods_state, "%s/mods/state.toml",
                 dir);
        FILE *f = fopen(mods_state, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            char *buf = (char *)malloc((size_t)sz);
            if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
                free(buf);
            } else {
                ar.files[ar.count].size = (size_t)sz;
                ar.files[ar.count].data = buf;
                snprintf(ar.files[ar.count].name, SDB_DEMO_NAME_LEN, "mods/state.toml");
                ar.count++;
            }
            fclose(f);
        }
    }

    /* 4. meta.json. */
    {
        char meta[SDB_DEMO_BUF_LEN];
        time_t now = time(NULL);
        struct tm *gt = gmtime(&now);
        char tbuf[64];
        strftime(tbuf, sizeof tbuf, "%Y-%m-%dT%H:%M:%SZ", gt);
        int written = snprintf(meta, sizeof meta,
            "{\n"
            "  \"format_version\": 1,\n"
            "  \"game_id\": \"super-dodge-ball\",\n"
            "  \"anchor_frame\": %ld,\n"
            "  \"frame_count\": %ld,\n"
            "  \"ram_init\": \"zeros\",\n"
            "  \"recorded_at\": \"%s\",\n"
            "  \"description\": \"%s\"\n"
            "}\n",
            s_demo_anchor, (long)cyc_ring_frame, tbuf, s_demo_name);
        if (written > 0) {
            ar.files[ar.count].size = (size_t)written;
            ar.files[ar.count].data = strdup(meta);
            snprintf(ar.files[ar.count].name, SDB_DEMO_NAME_LEN, "meta.json");
            ar.count++;
        }
    }

    int ok = sdb_demo_write_archive(s_demo_archive_path, &ar);

    /* Clean up temp files. */
    remove(s_demo_input_path);
    remove(s_demo_state_path);

    if (ok)
        fprintf(stderr, "demo: saved \"%s\" (%ld frames from anchor %ld)\n",
                s_demo_archive_path, (long)cyc_ring_frame - s_demo_anchor,
                s_demo_anchor);
    else
        fprintf(stderr, "demo: FAILED to save \"%s\"\n", s_demo_archive_path);

    s_demo_state = SDB_DEMO_IDLE;
    memset(s_demo_name, 0, sizeof s_demo_name);
    return ok;
}

/* ------------------------------------------------------------------------- *
 * playback
 * ------------------------------------------------------------------------- */

/* Load a demo archive: restore the state, parse inputs, begin replay. */
int sdb_demo_load(const char *path)
{
    uint8_t *buf = NULL;
    size_t len = 0;
    SdbDemoArchive ar;

    if (!sdb_demo_read_archive(path, &ar, &buf, &len))
        return 0;

    /* Load the save state. */
    SdbDemoFile *sf = sdb_demo_find(&ar, "state.cycstate");
    if (!sf || !sf->size) {
        fprintf(stderr, "demo: %s has no state.cycstate\n", path);
        free(buf);
        return 0;
    }

    /* Write the state to a temp file so cyc_state_load_file can read it. */
    char dir[SDB_DEMO_PATH_LEN];
    sdb_demo_dir(dir, sizeof dir);
    char tmpstate[SDB_DEMO_PATH_LEN];
    snprintf(tmpstate, sizeof tmpstate, "%s/.demo_load.%d.cycstate",
             dir, (int)getpid());
    FILE *tf = fopen(tmpstate, "wb");
    if (!tf) { free(buf); return 0; }
    fwrite(sf->data, 1, sf->size, tf);
    fclose(tf);

    /* Restore mod state BEFORE loading the state, because the state file's
     * mod-specific data (e.g. cyc.background) must match the mod configuration
     * that will be active when the state is applied. */
    SdbDemoFile *mf = sdb_demo_find(&ar, "mods/state.toml");
    if (mf && mf->size) {
        char mpath[SDB_DEMO_PATH_LEN];
        snprintf(mpath, sizeof mpath, "%s/mods/state.toml", dir);
        FILE *wf = fopen(mpath, "wb");
        if (wf) {
            fwrite(mf->data, 1, mf->size, wf);
            fclose(wf);
        }
    }

    /* Enable background capture before loading the state. The saved state may
     * contain a cyc.background record (if the original run had background capture
     * active when the state was saved); the state loader's validate hook rejects
     * that record unless cyc_background_enabled is true, and likewise rejects a
     * missing record if cyc_background_enabled is true. So we try both ways. */
    cyc_render_capture_background(false);
    {
        char err[256];
        if (!cyc_state_load_file(tmpstate, err, sizeof err)) {
            /* The state may have a cyc.background record -- retry with capture enabled. */
            cyc_render_capture_background(true);
            if (!cyc_state_load_file(tmpstate, err, sizeof err)) {
                fprintf(stderr, "demo: cannot load state: %s\n", err);
                remove(tmpstate);
                free(buf);
                return 0;
            }
        }
    }

    /* Ensure background capture stays enabled during playback for the widescreen
     * and diorama mods that consume it. */
    cyc_render_capture_background(true);

    /* Notify the host that a state was loaded, the same way cyc_sdl.c's
     * load_state_from does: it resets the render frame-done flag and calls
     * any host extras' state_loaded callback. Without this, the rendering
     * pipeline stays in the pre-load state and the first replayed frame
     * presents a stale or corrupted picture. */
    cyc_session_state_loaded();

    /* Parse inputs. */
    SdbDemoFile *ifile = sdb_demo_find(&ar, "inputs.input");
    if (!ifile || !ifile->size) {
        fprintf(stderr, "demo: %s has no inputs.input\n", path);
        free(buf);
        return 0;
    }

    /* Write the input to a temp file so the parser can read it. */
    char tmpin[SDB_DEMO_PATH_LEN];
    snprintf(tmpin, sizeof tmpin, "%s/.demo_load.%d.input",
             dir, (int)getpid());
    tf = fopen(tmpin, "wb");
    if (!tf) { free(buf); return 0; }
    fwrite(ifile->data, 1, ifile->size, tf);
    fclose(tf);

    int n = 0;
    SdbInputStep *steps = sdb_demo_parse_input(tmpin, &n);
    remove(tmpin);
    free(buf);

    if (!steps && n > 0) {
        fprintf(stderr, "demo: cannot parse inputs from %s\n", path);
        return 0;
    }

    sdb_demo_free_steps();
    s_demo_steps = steps;
    s_demo_step_count = n;
    s_demo_step_next = 0;
    memset(s_demo_held, 0, sizeof s_demo_held);

    s_demo_state = SDB_DEMO_PLAYING;
    snprintf(s_demo_archive_path, sizeof s_demo_archive_path, "%s", path);

    fprintf(stderr, "demo: replaying \"%s\" from frame %ld (%d input steps)\n",
            path, (long)cyc_ring_frame, n);
    return 1;
}

/* ------------------------------------------------------------------------- *
 * frame begin / end
 * ------------------------------------------------------------------------- */

void sdb_demo_frame_begin(void)
{
    if (s_demo_state == SDB_DEMO_PLAYING)
        sdb_demo_feed((long)cyc_ring_frame);
    else if (s_demo_state == SDB_DEMO_PAUSED)
        /* Hold the last replay input so the host keyboard/controller can't
         * steer the paused machine. */
        sdb_demo_feed(-1);
}

void sdb_demo_frame_end(void)
{
    /* Available for future per-frame work. */
}

/* ---- public wrappers for the ImGui browser (sdb_demo_ui.cpp) ---- */

/* Full-path loader: used by the browser to load a .sdbdemo by absolute path. */
int sdb_demo_load_archive_path(const char *path)
{
    return sdb_demo_load(path);
}

/* Start recording with a given name: used by the browser's "Start Recording" button. */
int sdb_demo_start_name(const char *name)
{
    return sdb_demo_start(name);
}

/* Stop and save: used by the browser's "Stop Recording" button. */
int sdb_demo_stop_save(void)
{
    return sdb_demo_stop();
}

/* Current demo subsystem state, for the browser to check if recording is active. */
int sdb_demo_state(void)
{
    return s_demo_state;
}

/* Current emulator frame, for the browser's playback position display. */
long sdb_demo_current_frame(void)
{
    return (long)cyc_ring_frame;
}

/* ------------------------------------------------------------------------- *
 * CLI options
 * ------------------------------------------------------------------------- */

int sdb_demo_option(const char *name, const char *value)
{
    if (!strcmp(name, "--demo-record")) {
        if (!value || !*value) {
            fprintf(stderr, "--demo-record: needs a name\n");
            return 0;
        }
        if (!sdb_demo_start(value)) return 0;
        return 1;
    }
    if (!strcmp(name, "--demo-list")) {
        s_demo_list_requested = 1;
        return 1;
    }
    if (!strcmp(name, "--demo-play")) {
        if (!value || !*value) {
            fprintf(stderr, "--demo-play: needs a path\n");
            return 0;
        }
        if (!sdb_demo_load(value)) {
            fprintf(stderr, "demo: failed to load %s\n", value);
            return 0;
        }
        return 1;
    }
    return -1;   /* not ours */
}

/* ------------------------------------------------------------------------- *
 * listing
 * ------------------------------------------------------------------------- */

static void sdb_demo_list_internal(void)
{
    char dir[SDB_DEMO_PATH_LEN];
    sdb_demo_dir(dir, sizeof dir);

    DIR *d = opendir(dir);
    if (!d) {
        fprintf(stderr, "demo: no replays directory at %s\n", dir);
        return;
    }

    fprintf(stderr, "demo: replays in %s:\n", dir);
    struct dirent *de;
    int n = 0;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        size_t len = strlen(de->d_name);
        if (len < 8 || strcmp(de->d_name + len - 8, ".sdbdemo")) continue;
        char name[256];
        snprintf(name, sizeof name, "%.*s", (int)(len - 8), de->d_name);
        char full[SDB_DEMO_PATH_LEN];
        snprintf(full, sizeof full, "%s/%s", dir, de->d_name);
        /* Read meta.json from the archive for the frame count. */
        uint8_t *buf = NULL;
        size_t blen = 0;
        SdbDemoArchive ar;
        long frames = -1, anchor = -1;
        if (sdb_demo_read_archive(full, &ar, &buf, &blen)) {
            SdbDemoFile *mf = sdb_demo_find(&ar, "meta.json");
            if (mf && mf->size) {
                char *mj = (char *)malloc(mf->size + 1);
                if (mj) {
                    memcpy(mj, mf->data, mf->size);
                    mj[mf->size] = '\0';
                    char *p = strstr(mj, "anchor_frame");
                    if (p) sscanf(p, "%*[^:]:%ld", &anchor);
                    p = strstr(mj, "frame_count");
                    if (p) sscanf(p, "%*[^:]:%ld", &frames);
                    free(mj);
                }
            }
            free(buf);
        }
        {
            char a_str[48], f_str[48];
            if (anchor >= 0) snprintf(a_str, sizeof a_str, "%ld", anchor);
            else snprintf(a_str, sizeof a_str, "n/a");
            if (frames >= 0) snprintf(f_str, sizeof f_str, "%ld", frames);
            else snprintf(f_str, sizeof f_str, "n/a");
            fprintf(stderr, "  %-32s  anchor: %s, frames: %s\n", name, a_str, f_str);
        }
        n++;
    }
    closedir(d);
    fprintf(stderr, "demo: %d replay(s)\n", n);
}

void sdb_demo_power_on(void)
{
    /* --demo-list: list and exit. The flag is set by the option handler
     * (sdb_demo_option), which runs before power_on. */
    if (s_demo_list_requested) {
        sdb_demo_list_internal();
        exit(0);
    }
}

void sdb_demo_close(void)
{
    if (s_demo_state == SDB_DEMO_RECORDING) {
        fprintf(stderr, "demo: auto-saving in-progress recording\n");
        sdb_demo_stop();
    }
    if (s_demo_state == SDB_DEMO_PLAYING || s_demo_state == SDB_DEMO_PAUSED) {
        s_demo_state = SDB_DEMO_IDLE;
        memset(s_demo_held, 0, sizeof s_demo_held);
    }
    sdb_demo_free_steps();
}

/* ------------------------------------------------------------------------- *
 * TCP commands
 * ------------------------------------------------------------------------- */

/* demo_start name=...   -- start recording */
/* demo_stop             -- stop recording, save */
/* demo_list             -- list available .sdbdemo files */
/* demo_load path=...    -- load and replay a demo */
/* demo_pause            -- pause playback */
/* demo_resume           -- resume playback */
/* demo_stop             -- stop playback and return to idle */

static void sdb_demo_tcp(int id, const char *line)
{
    char op[32];
    if (!cyc_tcp_str(line, "op", op, sizeof op)) op[0] = '\0';

    if (!strcmp(op, "start")) {
        char name[SDB_DEMO_NAME_LEN];
        if (!cyc_tcp_str(line, "name", name, sizeof name)) {
            cyc_tcp_err(id, "demo_start: needs name=<name>");
            return;
        }
        if (sdb_demo_start(name))
            cyc_tcp_ok(id, "\"recording\":true");
        else
            cyc_tcp_err(id, "demo_start: failed");
        return;
    }

    if (!strcmp(op, "stop")) {
        if (s_demo_state == SDB_DEMO_RECORDING) {
            if (sdb_demo_stop())
                cyc_tcp_ok(id, "\"saved\":true");
            else
                cyc_tcp_err(id, "demo_stop: not recording or failed");
        } else {
            /* During playback, "stop" stops the replay. */
            sdb_demo_stop_playback();
            cyc_tcp_ok(id, "\"playing\":false");
        }
        return;
    }

    if (!strcmp(op, "pause")) {
        if (s_demo_state != SDB_DEMO_PLAYING) {
            cyc_tcp_err(id, "demo_pause: not playing");
            return;
        }
        sdb_demo_pause();
        cyc_tcp_ok(id, "\"paused\":true");
        return;
    }

    if (!strcmp(op, "resume")) {
        if (s_demo_state != SDB_DEMO_PAUSED) {
            cyc_tcp_err(id, "demo_resume: not paused");
            return;
        }
        sdb_demo_resume();
        cyc_tcp_ok(id, "\"playing\":true");
        return;
    }

    if (!strcmp(op, "stop_playback")) {
        sdb_demo_stop_playback();
        cyc_tcp_ok(id, "\"playing\":false");
        return;
    }

    if (!strcmp(op, "list")) {
        char dir[SDB_DEMO_PATH_LEN];
        sdb_demo_dir(dir, sizeof dir);
        DIR *d = opendir(dir);
        if (!d) {
            cyc_tcp_ok(id, "\"replays\":[]");
            return;
        }
        char buf[4096];
        size_t used = 0;
        snprintf(buf + used, sizeof buf - used, "\"replays\":[");
        used = strlen(buf);
        struct dirent *de;
        int first = 1;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            size_t len = strlen(de->d_name);
            if (len < 8 || strcmp(de->d_name + len - 8, ".sdbdemo")) continue;
            char name[256];
            snprintf(name, sizeof name, "%.*s", (int)(len - 8), de->d_name);
            char desc[256];
            cyc_tcp_quote(name, desc, sizeof desc);
            const char *comma = first ? "" : ",";
            first = 0;
            used += snprintf(buf + used, sizeof buf - used,
                             "%s\"%s\"", comma, name);
            if (used >= sizeof buf - 64) break;
        }
        snprintf(buf + used, sizeof buf - used, "]");
        closedir(d);
        cyc_tcp_ok(id, buf);
        return;
    }

    if (!strcmp(op, "load")) {
        char path[SDB_DEMO_PATH_LEN];
        if (!cyc_tcp_str(line, "path", path, sizeof path)) {
            cyc_tcp_err(id, "demo_load: needs path=<file>");
            return;
        }
        if (sdb_demo_load(path))
            cyc_tcp_ok(id, "\"playing\":true");
        else
            cyc_tcp_err(id, "demo_load: failed");
        return;
    }

    if (!strcmp(op, "browse")) {
        sdb_demo_ui_open();
        cyc_tcp_ok(id, "\"browser\":true");
        return;
    }

    if (!strcmp(op, "state")) {        const char *st;
        switch (s_demo_state) {
            case SDB_DEMO_RECORDING: st = "recording"; break;
            case SDB_DEMO_PLAYING:   st = "playing"; break;
            case SDB_DEMO_PAUSED:    st = "paused"; break;
            default:                 st = "idle"; break;
        }
        char resp[128];
        snprintf(resp, sizeof resp, "\"state\":\"%s\",\"frame\":%ld", st, (long)cyc_ring_frame);
        cyc_tcp_ok(id, resp);
        return;
    }

    cyc_tcp_err(id, "demo: op start|stop|list|load|browse|state|pause|resume|stop_playback");
}

void sdb_demo_tcp_setup(void *ctx)
{
    (void)ctx;
    cyc_tcp_register("demo",
                     "demos: op start name=...|stop|list|load path=...|browse|state|pause|resume|stop_playback",
                     sdb_demo_tcp);
}

/* ------------------------------------------------------------------------- *
 * the in-game menu: Replays section
 * ------------------------------------------------------------------------- */

/* Menu rows: Browse Replays, Start Recording, Stop Recording,
 * Pause (during playback), Resume (when paused), Stop Watching.
 * The browser overlay (sdb_demo_ui.cpp) lists .sdbdemo files dynamically --
 * it cannot be done with static menu rows, because cyc_ui_menu_create() copies
 * menu_items into a 128-entry array ONCE and never refreshes dynamic rows.
 * The playback control rows ARE static (the state machine is binary), so they
 * are declared up front and just enabled/disabled based on s_demo_state. */
#define SDB_DEMO_MAX_MENU 6
static RecompRuntimeUiItem s_demo_menu_items[SDB_DEMO_MAX_MENU];
static char s_demo_menu_labels[SDB_DEMO_MAX_MENU][128];
static char s_demo_menu_keys[SDB_DEMO_MAX_MENU][64];

static void sdb_demo_build_menu(void)
{
    /* Browse Replays */
    snprintf(s_demo_menu_keys[0], sizeof s_demo_menu_keys[0], "sdb.demo.browse");
    snprintf(s_demo_menu_labels[0], sizeof s_demo_menu_labels[0], "Browse Replays");
    RecompRuntimeUiItem *it = &s_demo_menu_items[0];
    memset(it, 0, sizeof *it);
    it->key = s_demo_menu_keys[0];
    it->section = "Replays";
    it->label = s_demo_menu_labels[0];
    it->description = "Browse and load replay captures (.sdbdemo)";
    it->type = RECOMP_RUNTIME_UI_ACTION;

    /* Start Recording */
    snprintf(s_demo_menu_keys[1], sizeof s_demo_menu_keys[0], "sdb.demo.start");
    snprintf(s_demo_menu_labels[1], sizeof s_demo_menu_labels[0], "Start Recording");
    it = &s_demo_menu_items[1];
    memset(it, 0, sizeof *it);
    it->key = s_demo_menu_keys[1];
    it->section = "Replays";
    it->label = s_demo_menu_labels[1];
    it->description = "Record this session to a .sdbdemo file";
    it->type = RECOMP_RUNTIME_UI_ACTION;

    /* Stop Recording */
    snprintf(s_demo_menu_keys[2], sizeof s_demo_menu_keys[0], "sdb.demo.stop");
    snprintf(s_demo_menu_labels[2], sizeof s_demo_menu_labels[0], "Stop Recording");
    it = &s_demo_menu_items[2];
    memset(it, 0, sizeof *it);
    it->key = s_demo_menu_keys[2];
    it->section = "Replays";
    it->label = s_demo_menu_labels[2];
    it->description = "Finish recording and save the capture";
    it->type = RECOMP_RUNTIME_UI_ACTION;

    /* Pause (during playback) */
    snprintf(s_demo_menu_keys[3], sizeof s_demo_menu_keys[0], "sdb.demo.pause");
    snprintf(s_demo_menu_labels[3], sizeof s_demo_menu_labels[0], "Pause");
    it = &s_demo_menu_items[3];
    memset(it, 0, sizeof *it);
    it->key = s_demo_menu_keys[3];
    it->section = "Replays";
    it->label = s_demo_menu_labels[3];
    it->description = "Pause the replay at the current frame (watch mode)";
    it->type = RECOMP_RUNTIME_UI_ACTION;

    /* Resume (when paused) */
    snprintf(s_demo_menu_keys[4], sizeof s_demo_menu_keys[0], "sdb.demo.resume");
    snprintf(s_demo_menu_labels[4], sizeof s_demo_menu_labels[0], "Resume");
    it = &s_demo_menu_items[4];
    memset(it, 0, sizeof *it);
    it->key = s_demo_menu_keys[4];
    it->section = "Replays";
    it->label = s_demo_menu_labels[4];
    it->description = "Resume the replay after pausing";
    it->type = RECOMP_RUNTIME_UI_ACTION;

    /* Stop Watching */
    snprintf(s_demo_menu_keys[5], sizeof s_demo_menu_keys[0], "sdb.demo.stopwatching");
    snprintf(s_demo_menu_labels[5], sizeof s_demo_menu_labels[0], "Stop Watching");
    it = &s_demo_menu_items[5];
    memset(it, 0, sizeof *it);
    it->key = s_demo_menu_keys[5];
    it->section = "Replays";
    it->label = s_demo_menu_labels[5];
    it->description = "Stop the replay and return to live input";
    it->type = RECOMP_RUNTIME_UI_ACTION;
}

int sdb_demo_menu_run_action(void *ctx, const RecompRuntimeUiItem *item)
{
    (void)ctx;
    if (!item || !item->key) return 0;

    if (!strcmp(item->key, "sdb.demo.start")) {
        char tbuf[32];
        time_t now = time(NULL);
        snprintf(tbuf, sizeof tbuf, "record_%ld", (long)now);
        if (sdb_demo_start(tbuf)) return 1;
        return 0;
    }

    if (!strcmp(item->key, "sdb.demo.stop")) {
        sdb_demo_stop();
        return 1;
    }

    if (!strcmp(item->key, "sdb.demo.pause")) {
        sdb_demo_pause();
        return 1;
    }

    if (!strcmp(item->key, "sdb.demo.resume")) {
        sdb_demo_resume();
        return 1;
    }

    if (!strcmp(item->key, "sdb.demo.stopwatching")) {
        sdb_demo_stop_playback();
        return 1;
    }

    /* Browse Replays: open the ImGui overlay. The engine's patched run_action
     * (004-game-ui-overlay-hook) calls ui_is_open() after this returns; if it
     * is true, the engine closes the runtime menu so the overlay is foreground. */
    if (!strcmp(item->key, "sdb.demo.browse")) {
        sdb_demo_ui_open();
        return 1;
    }

    return 0;
}

int sdb_demo_menu_is_enabled(void *ctx, const RecompRuntimeUiItem *item)
{
    (void)ctx;
    if (!item || !item->key) return 0;
    if (!strcmp(item->key, "sdb.demo.start")) return s_demo_state == SDB_DEMO_IDLE;
    if (!strcmp(item->key, "sdb.demo.stop"))  return s_demo_state == SDB_DEMO_RECORDING;
    /* Playback controls: pause only when playing, resume only when paused,
     * stop-watching only when playing or paused. */
    if (!strcmp(item->key, "sdb.demo.pause"))       return s_demo_state == SDB_DEMO_PLAYING;
    if (!strcmp(item->key, "sdb.demo.resume"))     return s_demo_state == SDB_DEMO_PAUSED;
    if (!strcmp(item->key, "sdb.demo.stopwatching")) return s_demo_state == SDB_DEMO_PLAYING || s_demo_state == SDB_DEMO_PAUSED;
    return 1;
}

static const RecompRuntimeUiCallbacks SDB_DEMO_MENU_CB = {
    .run_action = sdb_demo_menu_run_action,
    .is_enabled = sdb_demo_menu_is_enabled,
};

const struct RecompRuntimeUiItem *sdb_demo_menu_items(size_t *count)
{
    sdb_demo_build_menu();
    if (count) *count = SDB_DEMO_MAX_MENU;
    return s_demo_menu_items;
}

const struct RecompRuntimeUiCallbacks *sdb_demo_menu_callbacks(void)
{
    return &SDB_DEMO_MENU_CB;
}
