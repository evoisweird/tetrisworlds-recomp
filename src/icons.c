/*
 * Button pictures and texts that follow what the player is using: the keyboard,
 * or a controller with Xbox or PlayStation symbols.
 *
 * Pictures: the renderer asks for each of the game's textures whether it is a
 * button (known by a checksum of its pixels) and what to draw in its place.
 * Texts: the few that name a button are changed where the game keeps its text,
 * which it reads again for every frame.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "video_player.h"
#include "../xboxrecomp/src/input/xinput_xbox.h"
#include "icons.h"

/* ── Pictures ──────────────────────────────────────────────── */

#define PICTURES 16
static struct {
    uint32_t sum;
    int w, h;                           /* the game's own */
    XboxHostTexture art[ICONS_STYLES];  /* argb NULL: draw the game's own */
} s_pic[PICTURES];
static int s_pics;
static int s_style = ICONS_XBOX;        /* read by the drawing thread */

static int identify(const uint32_t *argb, int w, int h)
{
    uint32_t sum = 2166136261u;         /* FNV-1a, as in make_icons.py */
    int i, k, known = 0;

    for (i = 0; i < s_pics; i++)
        known |= s_pic[i].w == w && s_pic[i].h == h;
    if (!known)
        return 0;
    for (i = 0; i < w * h; i++)
        for (k = 0; k < 32; k += 8)
            sum = (sum ^ (argb[i] >> k & 0xFF)) * 16777619u;
    for (i = 0; i < s_pics; i++)
        if (s_pic[i].sum == sum && s_pic[i].w == w && s_pic[i].h == h)
            return i + 1;
    return 0;
}

static const XboxHostTexture *pick(int number)
{
    const XboxHostTexture *t =
        &s_pic[number - 1].art[__atomic_load_n(&s_style, __ATOMIC_RELAXED)];
    return t->argb ? t : NULL;
}

void icons_init(const char *path)
{
    uint32_t head[2], v[6], n;
    FILE *f = fopen(path, "rb");
    int i, ok;

    if (!f) {
        fprintf(stderr, "[ICONS] cannot read %s: %s; run tools/make_icons.py\n",
                path, strerror(errno));
        return;
    }
    ok = fread(head, sizeof head, 1, f) == 1 && head[0] == 0x43495754;     /* TWIC */
    for (n = 0; ok && n < head[1]; n++) {
        uint32_t *px;
        size_t size;
        ok = fread(v, sizeof v, 1, f) == 1 && v[3] < ICONS_STYLES
             && v[4] - 1 < 4096 && v[5] - 1 < 4096;
        if (!ok)
            break;
        size = (size_t)v[4] * v[5];
        px = malloc(size * 4);
        ok = px && fread(px, 4, size, f) == size;
        for (i = 0; i < s_pics && s_pic[i].sum != v[0]; i++)
            ;
        if (!ok || i == PICTURES) {
            free(px);
            ok = 0;
            break;
        }
        if (i == s_pics)
            s_pics++;
        s_pic[i].sum = v[0];
        s_pic[i].w = (int)v[1];
        s_pic[i].h = (int)v[2];
        s_pic[i].art[v[3]] = (XboxHostTexture){ (int)v[4], (int)v[5], px };
    }
    fclose(f);
    if (!ok)
        fprintf(stderr, "[ICONS] %s is damaged; run tools/make_icons.py\n", path);
    xbox_HostWindowTextures(identify, pick);
}

/* ── Texts ─────────────────────────────────────────────────── */

/* What to change, and to what for each style. No replacement may be longer. */
static const char *const s_words[][ICONS_STYLES] = {
    { "PRESS START BUTTON",  "PRESS START BUTTON",  "PRESS ENTER" },
    { "PRESS START\nBUTTON", "PRESS START\nBUTTON", "PRESS\nENTER" },
    { "START/PAUSE",         "START/PAUSE",         "ENTER/PAUSE" },
    { "ress START to",       "ress START to",       "ress ENTER to" },
    { "(Y Button)",          "(Triangle)",          "(V Key)" },
    { "ress A to",           "ress X to",           "ress Z to" },
    { "ress B to",           "ress O to",           "ress X to" },
    { " or B to",            " or O to",            " or X to" },
};
#define WORDS (int)(sizeof s_words / sizeof s_words[0])

/* The game's table of texts: [0] the characters, 32 bits each, [3] the array of
 * pointers to every text, [5] how many. */
#define TEXT_OWNER 0x00255FC0u
#define MAX_TEXT   512
#define MAX_TEXTS  64

static struct { uint32_t at; uint32_t *own; int length; } s_text[MAX_TEXTS];
static int s_texts;

/* The place of `word` in a text of 32-bit characters, or -1. */
static int find_word(const uint32_t *text, int length, const char *word)
{
    int n = (int)strlen(word), i, k;

    for (i = 0; i + n <= length; i++) {
        for (k = 0; k < n && text[i + k] == (unsigned char)word[k]; k++)
            ;
        if (k == n)
            return i;
    }
    return -1;
}

static void collect_texts(uint32_t table)
{
    uint32_t array = MEM32(table + 12), count = MEM32(table + 20), i;

    while (s_texts)
        free(s_text[--s_texts].own);
    for (i = 0; i < count && s_texts < MAX_TEXTS; i++) {
        uint32_t at = MEM32(array + i * 4);
        const uint32_t *text = (const uint32_t *)XBOX_PTR(at);
        int length = 0, w;

        while (length < MAX_TEXT && text[length])
            length++;
        if (length == MAX_TEXT)
            continue;
        for (w = 0; w < WORDS && find_word(text, length, s_words[w][ICONS_XBOX]) < 0; w++)
            ;
        if (w == WORDS)
            continue;
        s_text[s_texts].own = malloc((size_t)(length + 1) * 4);
        if (!s_text[s_texts].own)
            return;
        memcpy(s_text[s_texts].own, text, (size_t)(length + 1) * 4);
        s_text[s_texts].at = at;
        s_text[s_texts++].length = length;
    }
}

static void write_texts(int style)
{
    for (int i = 0; i < s_texts; i++) {
        uint32_t text[MAX_TEXT];
        int length = s_text[i].length;

        memcpy(text, s_text[i].own, (size_t)(length + 1) * 4);
        for (int w = 0; w < WORDS; w++) {
            const char *from = s_words[w][ICONS_XBOX], *to = s_words[w][style];
            int n = (int)strlen(from), m = (int)strlen(to), at;
            if (!strcmp(from, to) || (at = find_word(text, length, from)) < 0)
                continue;
            for (int k = 0; k < m; k++)
                text[at + k] = (unsigned char)to[k];
            memmove(text + at + m, text + at + n, (size_t)(length - at - n + 1) * 4);
            length += m - n;
        }
        memcpy((void *)XBOX_PTR(s_text[i].at), text, (size_t)(length + 1) * 4);
    }
}

/* Whether the game has loaded its texts, or loaded them again (as for another
 * language): *stamp then differs. */
static uint32_t text_table(uint32_t *stamp)
{
    uint32_t owner = MEM32(TEXT_OWNER), table = owner ? MEM32(owner + 0x34) : 0;

    if (!table || !MEM32(table) || !MEM32(table + 12) || MEM32(table + 20) - 1 >= 0x1000)
        return 0;
    *stamp = (table ^ MEM32(table) * 31 ^ MEM32(table + 12) * 961) + MEM32(table + 8)
             + (MEM32(table + 20) << 20);
    return table;
}

void icons_frame(int pad)
{
    static uint32_t seen;
    static int shown = -1;
    int style = xbox_InputLastUsed() == XBOX_INPUT_PAD ? pad : ICONS_KEYBOARD;
    uint32_t stamp, table = text_table(&stamp);

    if (table && stamp != seen) {
        collect_texts(table);
        seen = stamp;
        shown = -1;
    }
    if (style == shown)
        return;
    __atomic_store_n(&s_style, style, __ATOMIC_RELAXED);
    write_texts(style);
    if (getenv("TW_ICONS_LOG"))
        fprintf(stderr, "[ICONS] style %d, %d texts\n", style, s_texts);
    shown = style;
}
