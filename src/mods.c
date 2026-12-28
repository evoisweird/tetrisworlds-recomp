/*
 * The Settings screen of the main menu and the settings behind it, and Quit.
 *
 * The screen itself is written in the game's own menu script and added to a copy
 * of fe.rcf by tools/make_mods.py. Its selectors are named ModXxx. The script can
 * only call functions the game registered, so the screen borrows the two that the
 * Language selector uses, and they are caught here when the argument is one of
 * ours:
 *
 *   UpdateLanguageSelection <selector>   when the screen opens: show the setting
 *   ChangeLocale <selector>              when the player changes it
 *   ChangeLocale ModQuit                 when the player picks QUIT
 *
 * Settings are kept in mods.ini beside the game folder. An environment variable
 * (RECOMP_WINDOW_SIZE, RECOMP_FULLSCREEN, ...) wins over the file at startup.
 * TW_MODS_INI names another file.
 */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "video_player.h"
#include "icons.h"
#include "mods.h"

#define SELECTED 0x55C             /* a text selector's current choice */
#define eax g_eax                  /* RECOMP_ICALL names it this way */

#define D3D_DEVICE 0x0014F1A8u     /* pointer to the D3D device */
#define SWAPS      0x2018          /* in the device: frames shown so far */
#define AFTER_TITLE 0x001E1494u    /* name of the screen START on the title opens */

enum { FULLSCREEN, WIDESCREEN, SMOOTH, RESOLUTION, FRAMERATE, LOADING,
       FPS_COUNTER, FPS_SIZE, FPS_COLOUR, BUTTONS, SETTINGS };

/* The choices of ModResolution, in the order listed in make_mods.py. */
static const struct { int w, h; } s_sizes[] = {
    { 640, 480 }, { 1280, 720 }, { 1280, 960 }, { 1920, 1080 },
    { 2560, 1080 }, { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 },
};
#define SIZES (int)(sizeof s_sizes / sizeof s_sizes[0])

/* The choices of ModFrameRate. 0 is unlimited: but the game counts its steps in
 * whole milliseconds and divides by them, so a frame must last more than one. */
static const int s_rates[] = { 30, 60, 120, 144, 0 };
#define RATES (int)(sizeof s_rates / sizeof s_rates[0])
#define SHORTEST_FRAME 1250000             /* ns */

/* value: the choice's position in the selector, as listed in make_mods.py */
static struct { const char *selector, *key; int value, count; } s_set[SETTINGS] = {
    [FULLSCREEN] = { "ModFullscreen", "fullscreen",   0, 2 },  /* off on */
    [WIDESCREEN] = { "ModWidescreen", "widescreen",   0, 2 },  /* off on */
    [SMOOTH]     = { "ModSmooth",     "smoothing",    0, 2 },  /* off on */
    [RESOLUTION] = { "ModResolution", "resolution",   2, SIZES },
    [FRAMERATE]  = { "ModFrameRate",  "fps_cap",      1, RATES },
    [LOADING]    = { "ModLoading",    "fast_loading", 0, 2 },  /* on off */
    [FPS_COUNTER] = { "ModFpsCounter", "fps_counter", 0, 2 },  /* off on */
    [FPS_SIZE]    = { "ModFpsSize",    "fps_size",    1, 3 },  /* small medium large */
    [FPS_COLOUR]  = { "ModFpsColour",  "fps_colour",  3, 4 },  /* red blue yellow green */
    [BUTTONS]     = { "ModButtons",    "button_icons", 0, 2 },  /* xbox playstation */
};
static char s_ini[4096 + 16], s_disc[4096 + 16];
static uint32_t s_changed[SETTINGS];   /* the selector, until the frame ends */

static void save(void)
{
    FILE *f = fopen(s_ini, "w");
    if (!f) {
        fprintf(stderr, "[MODS] cannot write %s: %s\n", s_ini, strerror(errno));
        return;
    }
    fprintf(f, "# Set from the game: Settings. The other numbers are the choice's position.\n");
    for (int i = 0; i < SETTINGS; i++)
        if (i == RESOLUTION)
            fprintf(f, "resolution=%dx%d\n", s_sizes[s_set[i].value].w,
                    s_sizes[s_set[i].value].h);
        else if (i == FRAMERATE)
            fprintf(f, "fps_cap=%d\n", s_rates[s_set[i].value]);     /* 0: unlimited */
        else
            fprintf(f, "%s=%d\n", s_set[i].key, s_set[i].value);
    fclose(f);
}

static void show_counter(void)
{
    static const uint32_t rgb[] = { 0xFF3030, 0x4090FF, 0xFFDC00, 0x30E050 };
    xbox_HostWindowCounter(s_set[FPS_COUNTER].value ? s_set[FPS_SIZE].value + 1 : 0,
                           rgb[s_set[FPS_COLOUR].value]);
}

const char *mods_init(const char *game_dir)
{
    char *real = realpath(game_dir, NULL), line[128], key[64], text[24];
    int v, w, h;
    FILE *f;

    if (!real)
        return game_dir;
    if (getenv("TW_MODS_INI"))
        snprintf(s_ini, sizeof s_ini, "%s", getenv("TW_MODS_INI"));
    else
        snprintf(s_ini, sizeof s_ini, "%s/../mods.ini", real);
    snprintf(s_disc, sizeof s_disc, "%s/../mods/disc", real);
    free(real);
    if ((f = fopen(s_ini, "r"))) {
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "resolution=%dx%d", &w, &h) == 2) {
                for (int i = 0; i < SIZES; i++)
                    if (s_sizes[i].w == w && s_sizes[i].h == h)
                        s_set[RESOLUTION].value = i;
            } else if (sscanf(line, "fps_cap=%d", &v) == 1) {
                for (int i = 0; i < RATES; i++)
                    if (s_rates[i] == v)
                        s_set[FRAMERATE].value = i;
            } else if (sscanf(line, "frame_rate=%d", &v) == 1) {
                s_set[FRAMERATE].value = v == 1 ? 0 : 1;    /* before 120 and up: 60, 30 */
            } else if (sscanf(line, "%63[a-z_]=%d", key, &v) == 2)
                for (int i = 0; i < SETTINGS; i++)
                    if (i != RESOLUTION && !strcmp(key, s_set[i].key) && v >= 0 && v < s_set[i].count)
                        s_set[i].value = v;
        fclose(f);
    }
    snprintf(text, sizeof text, "%dx%d", s_sizes[s_set[RESOLUTION].value].w,
             s_sizes[s_set[RESOLUTION].value].h);
    setenv("RECOMP_WINDOW_SIZE", text, 0);
    setenv("RECOMP_WINDOW_WIDE", s_set[WIDESCREEN].value ? "1" : "0", 0);
    setenv("RECOMP_FULLSCREEN", s_set[FULLSCREEN].value ? "1" : "0", 0);
    setenv("RECOMP_WINDOW_SMOOTH", s_set[SMOOTH].value ? "1" : "0", 0);
    show_counter();
    {
        char probe[sizeof s_disc + 16];
        snprintf(probe, sizeof probe, "%s/../icons.bin", s_disc);
        icons_init(probe);
        snprintf(probe, sizeof probe, "%s/fe.rcf", s_disc);
        return access(probe, R_OK) == 0 ? s_disc : game_dir;
    }
}

/* Both functions are called as f(argc, argv) with `this` in ecx. */
static int which_setting(void)
{
    if ((int32_t)MEM32(g_esp + 4) > 0) {
        const char *name = (const char *)XBOX_PTR(MEM32(MEM32(g_esp + 8)));
        for (int i = 0; i < SETTINGS; i++)
            if (!strcmp(name, s_set[i].selector))
                return i;
    }
    return -1;
}

/* The selector called `name` (a guest string), or 0. */
static uint32_t find_selector(uint32_t name)
{
    PUSH32(g_esp, name);
    PUSH32(g_esp, 0);
    sub_000A5F90();
    g_esp += 4;
    return g_eax;
}

static void return_8(void)
{
    g_eax = 0;
    g_esp += 4 + 8;
}

void mods_show_setting(void)
{
    int i = which_setting();
    uint32_t sel, ecx = g_ecx;

    if (i < 0) {
        sub_00065000();
        return;
    }
    sel = find_selector(MEM32(MEM32(g_esp + 8)));
    if (sel) {
        PUSH32(g_esp, (uint32_t)s_set[i].value);
        PUSH32(g_esp, 0);
        g_ecx = sel;
        RECOMP_ICALL(MEM32(MEM32(sel) + 0x54));
    }
    g_ecx = ecx;
    return_8();
}

void mods_setting_changed(void)
{
    int i = which_setting();

    if (i < 0) {
        if ((int32_t)MEM32(g_esp + 4) > 0
                && !strcmp((const char *)XBOX_PTR(MEM32(MEM32(g_esp + 8))), "ModQuit")) {
            fprintf(stderr, "[MODS] quit\n");
            xbox_HostWindowClose();
            return_8();
            return;
        }
        sub_000666E0();
        return;
    }
    /* Read at the end of the frame: the selector may call this mid-change. */
    s_changed[i] = find_selector(MEM32(MEM32(g_esp + 8)));
    return_8();
}

int mods_fast_loading(void) { return s_set[LOADING].value == 0; }

static void apply(int i)
{
    int v = s_set[i].value;
    if (i == RESOLUTION) xbox_HostWindowConfigure(s_sizes[v].w, s_sizes[v].h, -1, -1, -1);
    if (i == FULLSCREEN) xbox_HostWindowConfigure(-1, -1, v, -1, -1);
    if (i == SMOOTH)     xbox_HostWindowConfigure(-1, -1, -1, v, -1);
    if (i == WIDESCREEN) xbox_HostWindowConfigure(-1, -1, -1, -1, v);
    if (i >= FPS_COUNTER && i <= FPS_COLOUR) show_counter();
}

void mods_frame(int loading)
{
    static struct timespec next;
    static uint32_t last_swaps;
    uint32_t swaps, device = MEM32(D3D_DEVICE);
    struct timespec now;
    int i, v, dirty = 0;

    /* That screen asks whether to sign in to Xbox Live. Go where NO leads. */
    if (!strcmp((const char *)XBOX_PTR(AFTER_TITLE), "LiveStart"))
        strcpy((char *)XBOX_PTR(AFTER_TITLE), "MainMenu");

    for (i = 0; i < SETTINGS; i++) {
        if (!s_changed[i])
            continue;
        v = (int)MEM32(s_changed[i] + SELECTED);
        s_changed[i] = 0;
        if (v < 0 || v >= s_set[i].count || v == s_set[i].value)
            continue;
        s_set[i].value = v;
        fprintf(stderr, "[MODS] %s=%d\n", s_set[i].key, v);
        apply(i);
        dirty = 1;
    }
    if (dirty)
        save();
    icons_frame(s_set[BUTTONS].value ? ICONS_PLAYSTATION : ICONS_XBOX);

    /* The game itself waits for nothing, and draws hundreds a second. */
    if (loading) {
        next.tv_sec = 0;
        return;
    }
    /* The game comes through here several times for each frame it draws. */
    swaps = device ? MEM32(device + SWAPS) : 0;
    if (swaps == last_swaps)
        return;
    last_swaps = swaps;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (next.tv_sec) {
        int rate = s_rates[s_set[FRAMERATE].value];
        next.tv_nsec += rate ? 1000000000 / rate : SHORTEST_FRAME;
        if (next.tv_nsec >= 1000000000) { next.tv_nsec -= 1000000000; next.tv_sec++; }
    }
    if (now.tv_sec > next.tv_sec
            || (now.tv_sec == next.tv_sec && now.tv_nsec > next.tv_nsec))
        next = now;                    /* first frame, or behind: no catching up */
    else
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR)
            ;
}

/* ── Widescreen ────────────────────────────────────────────── */

/*
 * The game draws everything for a 4:3 screen, and the window stretches the
 * picture to its own shape. To keep the proportions right, the board, the menus,
 * the text and the movies are drawn that much narrower, so they stay whole in the
 * middle. The scenery has nothing painted past the old edges: it is drawn that
 * much taller instead, which fills the screen from side to side and cuts off some
 * of its top and bottom.
 */
static int s_scenery;           /* drawing scenery now */

static float widen(void)
{
    float a = xbox_HostWindowAspect(), k;

    if (!s_set[WIDESCREEN].value)
        return 1.0f;
    if (a <= 0.0f)                          /* no window: go by the setting */
        a = (float)s_sizes[s_set[RESOLUTION].value].w / s_sizes[s_set[RESOLUTION].value].h;
    k = a * 0.75f;
    return k < 1.0f ? 1.0f : k > 2.7f ? 2.7f : k;
}

/* sub_001201E0, which works out the projection and hands it to Direct3D: do so
 * again, narrower or taller. That holds for all its kinds: perspective, flat (menus
 * and text) and in pixels (movies). */
void mods_projection(void)
{
    uint32_t from, to;
    float k = widen(), x = s_scenery ? 1.0f : 1.0f / k, y = s_scenery ? k : 1.0f;

    sub_001201E0();
    if (k == 1.0f)
        return;
    from = MEM32(D3D_DEVICE) + 0x810 + 0x40;    /* Direct3D's copy of it */
    g_esp -= 0x40;
    to = g_esp;
    for (int i = 0; i < 16; i++)
        MEMF(to + i * 4) = MEMF(from + i * 4) * (i % 4 == 0 ? x : i % 4 == 1 ? y : 1.0f);
    PUSH32(g_esp, to);
    PUSH32(g_esp, 1);
    PUSH32(g_esp, 0);
    sub_0013ECF0();
    g_esp += 0x40;
}

/* Switch between scenery and the rest in the middle of a camera's drawing. */
static void scenery(int on)
{
    uint32_t ecx = g_ecx;

    if (on == s_scenery)
        return;
    s_scenery = on;
    g_ecx = MEM32(0x00257C30);              /* the game's renderer */
    PUSH32(g_esp, 0);
    mods_projection();
    g_ecx = ecx;
}

/* sub_0006B430 draws a round in seven steps. The first and the last are the
 * world; the others are the board, its pieces and what is set around it. */
void mods_draw_round(void)
{
    static const struct { uint32_t owner; void (*draw)(void); int world; } step[] = {
        { 0x002551B8, sub_0004DC20, 1 }, { 0x002551B8, sub_0004DC30, 0 },
        { 0x002551B8, sub_0004DC40, 0 }, { 0x0025499C, sub_0003E600, 0 },
        { 0x00254A58, sub_00044060, 0 }, { 0x002551B8, sub_0004DC50, 0 },
        { 0x002551B8, sub_0004DC60, 1 },
    };
    int i;

    /* It makes an owner that does not exist yet: leave that to it. */
    for (i = 0; i < 7; i++)
        if (!MEM32(step[i].owner))
            break;
    if (i < 7 || widen() == 1.0f) {
        sub_0006B430();
        return;
    }
    for (i = 0; i < 7; i++) {
        scenery(step[i].world);
        g_ecx = MEM32(step[i].owner);
        PUSH32(g_esp, 0);
        step[i].draw();
    }
    scenery(0);
    g_esp += 4;
}

/* sub_000C7C00 draws one scene of the front end. Its backdrops are the four
 * kept at +0x3458. */
void mods_draw_scene(void)
{
    uint32_t front_end = MEM32(0x00257790);
    int backdrop = 0;

    for (int i = 0; front_end && i < 4; i++)
        backdrop |= MEM32(front_end + 0x3458 + i * 4) == g_ecx;
    if (!backdrop || widen() == 1.0f) {
        sub_000C7C00();
        return;
    }
    scenery(1);
    sub_000C7C00();
    scenery(0);
}

/* sub_0006AC90 draws a frame of a movie. The color it clears the screen with was
 * never seen behind one: make it black, for the sides. */
void mods_draw_movie(void)
{
    uint32_t color = MEM32(0x00257C44) + 0xD4, before = MEM32(color);

    if (widen() != 1.0f)
        MEM32(color) = 0xFF000000u;
    sub_0006AC90();
    MEM32(color) = before;
}
