/*
 * my_mods.c -- the user's own gameplay mods.
 *
 * Damage multipliers. Every hit in the game goes through sub_001E1680 (see
 * src/cheats.c). Its target's health block is at 0x58A3A0 + 0x210 * n, where n
 * is MEM8(target + 0x27F0) (0 for Ryu):
 *   +0x184  the most each of the 8 segments can hold (0xFFFF = segment not had)
 *   +0x194  the 8 segments (damage lowers them)
 *   +0x1C6  their sum (the health the HUD shows)
 * We snapshot the segments before the game applies a hit, let the game do it,
 * then scale how much was taken.
 *
 * Settings, from mods.txt in the folder the game starts in (lines "key=value"),
 * or from environment variables of the same name in capitals with NGB_MOD_:
 *   damage_taken=0.5   Ryu takes half damage (0 = no damage)
 *   damage_dealt=2     enemies take double damage
 *   log=1              print each scaled hit to the log
 *   anim_swap=39:80    every move of Ryu's whose animation id is 39 plays 80 instead (up to 8
 *                      lines; ids as in tools/ryu_moves.py: below 10000 Ryu's own clips,
 *                      10000 + N the weapon's clip N)
 *   enemy_swap=0xE:0x44  every object spawned as type 0xE (Genin) spawns as 0x44 (white-clad
 *                      ninja) instead (up to 8 lines; types as the ShowAction title's "hit type")
 *   variant_swap=0x5C:0:1  objects of type 0x5C (SWAT) spawned as kind 0 (object +0x277A) spawn
 *                      as kind 1 (the shield soldier) instead (up to 8 lines)
 *   char_pool_extra=0x200000  move this many bytes from the big general memory pool into
 *                      character pool 0 (0xDB9A04, normally 0x226000) at startup
 *   load_chars=0x56,2:0x149  every area also loads these (type numbers; pool:key for pool 1/2 extras), as if in
 *                      its stage script load list (tools/patch_load_chars.py); load_chars_area=yasik on the
 *                      next line limits THAT load_chars line to areas whose file starts with that text
 *                      (up to 8 load_chars lines, each with its own area)
 *   char_memory=0xF00000   the general memory pool (an area's enemies and map files) this many bytes
 *                      bigger (up to 15 MB), from the GPU memory's free part
 *   load_chars_zone=27,28,29  on the next line too: THAT load_chars line only for these zones of the stage
 *                      script's per-zone load list (sub_002EE0D0's argument; up to 8 zones)
 *   load_files=0xABC,... every area's file list (0xDB5804) also gets these global file numbers
 *   drop_files=0x8A,0x8B also remove these files from that list (frees memory; only when nothing
 *                      of that kind spawns any more, e.g. all Genin swapped)
 *   load_files_when=0x8A only add them to lists that already load file 0x8A (Genin's model)
 *                      (load_img.bin ids; titan: 0xABC,0xABD,0xABE,0xAC7,0xAC8,0xAC9,0xB04,0xB16)
 *   move_swap=0x191:0x1F2  every move record of Ryu's (ryu.chr) that picks move 0x191 picks 0x1F2
 *                      instead: rewires combos (up to 8 lines; numbers as the ShowAction title
 *                      shows them, 0x prefix for hex)
 */
#define RECOMP_GENERATED_CODE
#include "recomp_funcs.h"
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "xbox_memory_layout.h"
#include "my_mods.h"

static float s_taken = 1.0f, s_dealt = 1.0f;
static int s_log;
static uint16_t s_swap_from[8], s_swap_to[8];
static int s_nswap;
static uint16_t s_mswap_from[8], s_mswap_to[8];
static int s_nmswap;
static uint16_t s_eswap_from[8], s_eswap_to[8];
static int s_neswap;
static uint16_t s_load_enemy[32];
static int s_nload;
static int s_load_when = -1;
static uint32_t s_char_pool_extra;   /* char_pool_extra */
static uint32_t s_char_memory;       /* char_memory */
/* load_chars: up to 8 lines (groups) of up to 64 entries in all; each group has its own area (load_chars_area
 * below that line), so several areas can get their own extra characters */
static uint16_t s_lchars[64]; static uint8_t s_lpool[64], s_lgrp[64]; static int s_nlchars;
static char s_lgarea[8][16]; static int s_nlgrp;
static uint16_t s_lgzone[8][8]; static int s_nlgzone[8];   /* load_chars_zone: per group, none = every zone */
static uint16_t s_lsel_key[64]; static uint8_t s_lsel_pool[64];   /* entries for the current area */
static uint16_t s_drop[16];
static int s_ndrop;   /* drop_files: file numbers removed after load_files is added */   /* load_files_when: only lists holding this file number */
static uint16_t s_vswap_type[8], s_vswap_from[8], s_vswap_to[8];
static int s_nvswap;

static void mf_add(const char *val);   /* mission_file, below */
static void set_option(const char *key, const char *val)
{
    if (!strcmp(key, "damage_taken")) s_taken = (float)atof(val);
    else if (!strcmp(key, "damage_dealt")) s_dealt = (float)atof(val);
    else if (!strcmp(key, "log")) s_log = atoi(val);
    else if (!strcmp(key, "anim_swap") && s_nswap < 8) {
        unsigned from, to;
        if (sscanf(val, "%u:%u", &from, &to) == 2) {
            s_swap_from[s_nswap] = (uint16_t)from;
            s_swap_to[s_nswap] = (uint16_t)to;
            s_nswap++;
        }
    }
    else if (!strcmp(key, "mission_file")) mf_add(val);
    else if (!strcmp(key, "char_memory")) s_char_memory = (uint32_t)strtoul(val, NULL, 0) & ~0xFFFFu;
    else if (!strcmp(key, "char_pool_extra")) s_char_pool_extra = (uint32_t)strtoul(val, NULL, 0) & ~0xFFFu;
    else if (!strcmp(key, "load_chars")) {
        const char *p = val;
        int g = s_nlgrp < 8 ? s_nlgrp++ : 7;
        while (*p && s_nlchars < 64) {
            char *e; long v = strtol(p, &e, 0), pool = 0;
            if (e == p) break;
            if (*e == ':') { pool = v; p = e + 1; v = strtol(p, &e, 0); if (e == p) break; }   /* pool:key */
            s_lpool[s_nlchars] = (uint8_t)pool; s_lgrp[s_nlchars] = (uint8_t)g;
            s_lchars[s_nlchars++] = (uint16_t)v;
            p = e; while (*p == ',' || *p == ' ') p++;
        }
    }
    else if (!strcmp(key, "load_chars_zone") && s_nlgrp > 0) {   /* applies to the load_chars line above it */
        const char *p = val; int g = s_nlgrp - 1;
        while (*p && s_nlgzone[g] < 8) {
            char *e; long v = strtol(p, &e, 0);
            if (e == p) break;
            s_lgzone[g][s_nlgzone[g]++] = (uint16_t)v;
            p = e; while (*p == ',' || *p == ' ') p++;
        }
    }
    else if (!strcmp(key, "load_chars_area") && s_nlgrp > 0) {   /* applies to the load_chars line above it */
        char *ar = s_lgarea[s_nlgrp - 1]; strncpy(ar, val, 15); ar[15] = 0;
        for (char *c = ar; *c; c++) if (*c == 13 || *c == 10 || *c == ' ') *c = 0; }
    else if (!strcmp(key, "drop_files")) {
        const char *p = val;
        while (*p && s_ndrop < 16) {
            char *e; long v = strtol(p, &e, 0);
            if (e == p) break;
            s_drop[s_ndrop++] = (uint16_t)v;
            p = e; while (*p == ',' || *p == ' ') p++;
        }
    }
    else if (!strcmp(key, "load_files_when")) {
        int v;
        if (sscanf(val, "%i", &v) == 1) s_load_when = v;
    }
    else if (!strcmp(key, "load_files")) {   /* comma separated global file numbers */
        const char *p = val;
        while (*p && s_nload < 32) {
            char *e; long v = strtol(p, &e, 0);
            if (e == p) break;
            s_load_enemy[s_nload++] = (uint16_t)v;
            p = e; while (*p == ',' || *p == ' ') p++;
        }
    }
    else if (!strcmp(key, "enemy_swap") && s_neswap < 8) {
        int from, to;
        if (sscanf(val, "%i:%i", &from, &to) == 2) {
            s_eswap_from[s_neswap] = (uint16_t)from;
            s_eswap_to[s_neswap] = (uint16_t)to;
            s_neswap++;
        }
    }
    else if (!strcmp(key, "variant_swap") && s_nvswap < 8) {
        int ty, from, to;
        if (sscanf(val, "%i:%i:%i", &ty, &from, &to) == 3) {
            s_vswap_type[s_nvswap] = (uint16_t)ty;
            s_vswap_from[s_nvswap] = (uint16_t)from;
            s_vswap_to[s_nvswap] = (uint16_t)to;
            s_nvswap++;
        }
    }
    else if (!strcmp(key, "move_swap") && s_nmswap < 8) {
        int from, to;
        if (sscanf(val, "%i:%i", &from, &to) == 2) {
            s_mswap_from[s_nmswap] = (uint16_t)from;
            s_mswap_to[s_nmswap] = (uint16_t)to;
            s_nmswap++;
        }
    }
    else return;
    if (s_taken < 0) s_taken = 0;
    if (s_dealt < 0) s_dealt = 0;
}

static void load_options(void);
/* char_memory: more memory for enemies and areas. All the game's memory pools are one block of the GPU's
 * contiguous memory, allocated once by sub_0030E530 with the size at 0xD21758 (from 0x44BA0C); sub_00167650 lays
 * the pools out in it (pool table at 0xDB98A4, 0x10 an entry, each pool ending where the next starts). An area's
 * enemies (model, motion, AI) and the area's own map files all go into the general pool, entry 27 (0xDB9A54,
 * 0x173E000 bytes; recordings/memory.txt): an area whose files no longer fit there hangs at Now Loading.
 * char_memory=N makes the block N bigger (mymod_char_block_extra, before the allocation) and the general pool
 * N bigger (mymod_general_extra, added to its size in sub_00167650, sub_0016A980 and sub_001677B0: its end and
 * the movie/menu buffers laid out at its end follow). tools/patch_char_pool.py. */
#define CHAR_MEMORY_MAX 0xF00000u   /* (16 MB+ ran the GPU memory out) */
static uint32_t s_block_extra;   /* what the block got, 0 until sub_0030E530 asked */
uint32_t mymod_char_block_extra(void)
{
    static int asked;
    if (asked++)
        return 0;
    load_options();
    s_block_extra = (s_char_memory > CHAR_MEMORY_MAX ? CHAR_MEMORY_MAX : s_char_memory) & ~0xFFFFu;
    if (s_block_extra)
        fprintf(stderr, "[MOD] char_memory: the pools' block and the general pool 0x%X bytes bigger\n", s_block_extra);
    return s_block_extra;
}
uint32_t mymod_general_extra(void) { return s_block_extra; }
void mymod_pool_relocate(void) { }   /* (an earlier layout; kept for the generated call) */

/* sub_00167650 (memory pool setup): extra bytes for character pool 0, taken from the general pool */
uint32_t mymod_char_pool_extra(void)
{
    load_options();
    if (s_char_pool_extra > 0x1000000) s_char_pool_extra = 0x1000000;
    return s_char_pool_extra;
}


/* ---- mission_file (2026-11-09): play our own mission script instead of an existing mission's.
 * mods.txt: mission_file=<mission number>:<archive>:<file inside>:<our file>
 *   e.g. mission_file=0:yasik_cmn.afs:m_00mura.sty:custom/m_00.sty
 * No game file is changed: after the game reads load_img.bin and the archive header, the mission's size is patched
 * in memory (so the game makes room for a bigger script); after it reads the mission, our file is copied over it. */
typedef struct { int mission; char arc[32], name[32]; uint8_t *data; uint32_t size; int64_t at; int idx; } MissionFile;
static MissionFile s_mf[4]; static int s_nmf;
extern void (*xbox_FileReadDoneHook)(const char *host_path, uint64_t offset, void *buffer, size_t got);
static void (*s_mf_prev)(const char *, uint64_t, void *, size_t);

static const char *mf_base(const char *p)
{
    const char *b = p + strlen(p);
    while (b > p && b[-1] != '\\' && b[-1] != '/') b--;
    return b;
}

static void mf_done_hook(const char *path, uint64_t off, void *buf, size_t got)
{
    if (s_mf_prev) s_mf_prev(path, off, buf, got);
    if (!path) return;
    const char *b = mf_base(path);
    uint8_t *B = (uint8_t *)buf;
    for (int i = 0; i < s_nmf; i++) {
        MissionFile *m = &s_mf[i];
        if (!strcmp(b, "load_img.bin") && off == 0) {          /* size table: mission N = file 0xB76 + N */
            uint32_t e = 8 + 8 * (0xB76u + (uint32_t)m->mission);
            if (e + 4 <= got) { memcpy(B + e, &m->size, 4); fprintf(stderr, "[MOD] mission_file: load_img size %u\n", m->size); }
        }
        else if (!strcmp(b, m->arc) && off == 0 && got >= 8 && !memcmp(B, "AFS", 3)) {   /* archive header */
            if (m->idx < 0) {        /* find the entry by name in the archive's name table (read from the file itself) */
                FILE *f = fopen(path, "rb");
                uint32_t n; memcpy(&n, B + 4, 4);
                if (f && 8 + 8 * n + 8 <= got) {
                    uint32_t no, ns; memcpy(&no, B + 8 + 8 * n, 4); memcpy(&ns, B + 12 + 8 * n, 4);
                    char rec[48];
                    for (uint32_t k = 0; k < n; k++) {
                        if (fseek(f, (long)(no + 48 * k), SEEK_SET) || fread(rec, 1, 48, f) != 48) break;
                        rec[31] = 0;
                        if (!strcmp(rec, m->name)) { m->idx = (int)k; uint32_t o; memcpy(&o, B + 8 + 8 * k, 4); m->at = o; break; }
                    }
                }
                if (f) fclose(f);
            }
            if (m->idx >= 0 && 8 + 8 * (uint32_t)m->idx + 8 <= got) {
                memcpy(B + 12 + 8 * m->idx, &m->size, 4);
                fprintf(stderr, "[MOD] mission_file: %s %s at 0x%llX -> %u bytes\n", m->arc, m->name, (long long)m->at, m->size);
            }
        }
        else if (m->at > 0 && !strcmp(b, m->arc) && (int64_t)off == m->at) {   /* the mission itself */
            size_t n = m->size < got ? m->size : got;
            memcpy(B, m->data, n);
            fprintf(stderr, "[MOD] mission_file: mission %d replaced (%zu of %u bytes)\n", m->mission, n, m->size);
        }
    }
}

static void mf_add(const char *val)
{
    if (s_nmf >= 4) return;
    MissionFile *m = &s_mf[s_nmf];
    char host[200] = "";
    if (sscanf(val, "%d:%31[^:]:%31[^:]:%199[^\r\n]", &m->mission, m->arc, m->name, host) != 4) {
        fprintf(stderr, "[MOD] mission_file: bad line '%s'\n", val); return;
    }
    FILE *f = fopen(host, "rb");
    if (!f) { fprintf(stderr, "[MOD] mission_file: cannot open %s\n", host); return; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    m->data = (uint8_t *)malloc((size_t)n);
    if (!m->data || fread(m->data, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(m->data); return; }
    fclose(f);
    m->size = (uint32_t)n; m->idx = -1; m->at = 0;
    s_nmf++;
    if (!s_mf_prev && xbox_FileReadDoneHook != mf_done_hook) { s_mf_prev = xbox_FileReadDoneHook; xbox_FileReadDoneHook = mf_done_hook; }
    fprintf(stderr, "[MOD] mission_file: mission %d = %s (%ld bytes)\n", m->mission, host, n);
}

static void load_options(void)
{
    static int loaded;
    if (loaded)
        return;
    loaded = 1;
    FILE *f = fopen("mods.txt", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            char *eq = strchr(line, '=');
            if (line[0] == '#' || !eq)
                continue;
            *eq = 0;
            char *val = eq + 1;
            val[strcspn(val, "\r\n")] = 0;
            char *key = line + strspn(line, " \t");
            key[strcspn(key, " \t")] = 0;
            set_option(key, val);
        }
        fclose(f);
    }
    const char *e;
    if ((e = getenv("NGB_MOD_DAMAGE_TAKEN"))) set_option("damage_taken", e);
    if ((e = getenv("NGB_MOD_DAMAGE_DEALT"))) set_option("damage_dealt", e);
    if ((e = getenv("NGB_MOD_LOG"))) set_option("log", e);
    fprintf(stderr, "[MOD] damage taken x%.2f, damage dealt x%.2f, %d animation swaps\n",
            s_taken, s_dealt, s_nswap);
}

static uint32_t health_block(uint32_t target)
{
    return MEM8(target + 0x27F0) * 0x210u + 0x58A3A0;
}

void mymod_hit_begin(struct mymod_hit *h, uint32_t target)
{
    load_options();
    h->target = target;
    h->block = health_block(target);
    h->ryu = (target == 0x4B4E50 || h->block == 0x58A3A0);
    for (int i = 0; i < 8; i++)
        h->seg[i] = MEM16(h->block + 0x194 + 2 * i);
}

float ngb_damage_mult(void);   /* src/cheats.c: the Damage Multiplier cheat (1 when off) */

void mymod_hit_end(struct mymod_hit *h)
{
    float scale = h->ryu ? s_taken : s_dealt * ngb_damage_mult();
    if (scale == 1.0f || health_block(h->target) != h->block)
        return;
    uint32_t b = h->block;
    int taken = 0, before_sum = 0;
    for (int i = 0; i < 8; i++) {
        uint16_t now = MEM16(b + 0x194 + 2 * i);
        if (h->seg[i] == 0xFFFF || now == 0xFFFF)
            continue;
        before_sum += h->seg[i];
        if (now < h->seg[i])
            taken += h->seg[i] - now;
    }
    if (taken <= 0)
        return;                                   /* no damage: guarded, a miss */
    int want = (int)(taken * scale + 0.5f);
    if (want == 0 && scale > 0)
        want = 1;                                 /* a scaled hit still does something */
    if (want == taken)
        return;
    uint16_t sum_before_write = MEM16(b + 0x1C6);

    if (want < taken) {                           /* give back health, to the segments that lost it */
        int back = taken - want;
        for (int i = 7; i >= 0 && back > 0; i--) {
            uint16_t now = MEM16(b + 0x194 + 2 * i);
            if (h->seg[i] == 0xFFFF || now >= h->seg[i])
                continue;
            int add = h->seg[i] - now < back ? h->seg[i] - now : back;
            MEM16(b + 0x194 + 2 * i) = (uint16_t)(now + add);
            back -= add;
        }
    } else {                                      /* take more, from the last segments with health */
        int more = want - taken;
        for (int i = 7; i >= 0 && more > 0; i--) {
            uint16_t now = MEM16(b + 0x194 + 2 * i);
            if (now == 0xFFFF || now == 0)
                continue;
            int sub = now < more ? now : more;
            MEM16(b + 0x194 + 2 * i) = (uint16_t)(now - sub);
            more -= sub;
        }
    }
    int sum = 0;
    for (int i = 0; i < 8; i++) {
        uint16_t s = MEM16(b + 0x194 + 2 * i);
        if (s != 0xFFFF)
            sum += s;
    }
    MEM16(b + 0x1C6) = (uint16_t)sum;
    /* an enemy's on-screen health bar, when it showed this enemy's health */
    if (!h->ryu && MEM8(0xD7D2B0) && MEM16(0xD7D2B2) == MEM16(h->target + 0x2774)
        && MEM16(0xD7D2B6) == sum_before_write)
        MEM16(0xD7D2B6) = (uint16_t)sum;
    SET_LO8(eax, sum == 0 ? 1 : 0);               /* sub_001E1680 returns 1 when the hit killed */
    for (uint32_t a = 0x7F1A94; a < 0x7F1A94 + 24; a++)
        MEM8(a) = 1;                              /* the game's checksums retaken (see src/cheats.c) */
    if (s_log)
        fprintf(stderr, "[MOD] %s hit: %d -> %d (health %d -> %d)\n", h->ryu ? "Ryu" : "enemy",
                taken, want, before_sum, sum);
}

/* ---- Animation swaps (anim_swap=FROM:TO) ----
 *
 * Ryu's moves are ryu.mtn (cmn.afs #22, docs/function_map.md "From action to animation"): a
 * "chr_dat" file of 0x143DA0 bytes, 3 sections; section 1 is a table of 2296 move entries, each
 * u16 3, u16 animation id, then a script. It is found in guest memory by its header, the table's
 * entries taken as offsets from the section or as addresses, whichever they are once loaded. */

#define MTN_SIZE 0x143DA0u
static uint32_t s_mtn;                    /* guest address of the loaded ryu.mtn, 0 none */

static int mtn_at(uint32_t va)
{
    return MEM32(va) == 0x5F726863u /* "chr_" */ && MEM32(va + 4) == 0x00746164u /* "dat\0" */
        && MEM32(va + 0x0C) == MTN_SIZE && MEM32(va + 0x10) == 3;
}

static uint32_t mtn_find(void)
{
    static const uint32_t ranges[][2] = { { 0x00010000u, 0x04000000u }, { 0x80000000u, 0x88000000u } };
    for (int r = 0; r < 2; r++)
        for (uint32_t va = ranges[r][0]; va < ranges[r][1] - 0x20; va += 0x10)
            if (mtn_at(va))
                return va;
    return 0;
}

static void mtn_apply(uint32_t base)
{
    uint32_t first = MEM32(base + 0x18);
    uint32_t s1 = MEM32(base + first + 4), s2 = MEM32(base + first + 8);
    /* loaded files may hold their offsets turned into addresses */
    uint32_t sec1 = s1 < MTN_SIZE ? base + s1 : s1;
    uint32_t end = s2 < MTN_SIZE ? base + s2 : s2;
    int changed = 0;
    for (uint32_t i = 0; i < 2296 && sec1 + 4 * i < end; i++) {
        uint32_t e = MEM32(sec1 + 4 * i);
        uint32_t entry = e < MTN_SIZE ? sec1 + e : e;
        if (entry < base || entry >= base + MTN_SIZE || MEM16(entry) != 3)
            continue;
        uint16_t anim = MEM16(entry + 2);
        for (int k = 0; k < s_nswap; k++)
            if (anim == s_swap_from[k]) {
                MEM16(entry + 2) = s_swap_to[k];
                changed++;
                break;
            }
    }
    fprintf(stderr, "[MOD] ryu.mtn at %08X: %d moves' animations swapped\n", base, changed);
}

/* ---- Move swaps (move_swap=FROM:TO) ----
 *
 * The game picks Ryu's next move by choosing one of his move records in ryu.chr (sub_00034A10,
 * called from sub_000345F0, which writes the record's move to his current move at object +
 * 0x2788). Editing the loaded ryu.chr made the game report a disc error, so instead the
 * generated sub_000345F0 (src/recomp/gen/recomp_0001.c, edited by hand: redo it after a
 * regeneration) passes the move it read through here. It runs for every character that uses
 * this code, so only the moves listed change. */
uint16_t mymod_move_pick(uint16_t move)
{
    load_options();
    for (int k = 0; k < s_nmswap; k++)
        if (move == s_mswap_from[k])
            return s_mswap_to[k];
    return move;
}

/* ---- Enemy swaps (enemy_swap=FROM:TO) ----
 * Objects are spawned from spawn records: +0x40 position, +0x50 u16 type (the object's +0x2774).
 * The spawn functions (sub_00153100, sub_002CD040, sub_002F2CC0; generated code edited by
 * tools/patch_enemy_pick.py) read the type through here. The new type's data must be loaded in
 * that area: swap between enemies of the same chapter. */
/* NGB_SPAWN_LOG=1: every type read by the spawn functions goes to recordings/spawns.txt with
 * the frame number and Ryu's position (when it is read during startup, the frame is 0). */
unsigned mymod_frames;
uint16_t mymod_enemy_pick(uint16_t type)
{
    load_options();
    static int log = -1;
    if (log < 0)
        log = getenv("NGB_SPAWN_LOG") != NULL;
    if (log) {
        static FILE *f;
        if (!f) {
#ifdef _WIN32
            _mkdir("recordings");
#else
            mkdir("recordings", 0755);
#endif
            f = fopen("recordings/spawns.txt", "w");
        }
        if (f) {
            fprintf(f, "frame %6u type %04X ryu %.1f %.1f %.1f\n", mymod_frames, type,
                    MEMF(0x4B5710), MEMF(0x4B5714), MEMF(0x4B5718));
            fflush(f);
        }
    }
    /* Not at boot: the game reads some types then (a swap there gave a disc error). Only once
     * Ryu stands in a level (his position is no longer 0, 0, 0). */
    if (MEMF(0x4B5710) == 0.0f && MEMF(0x4B5714) == 0.0f && MEMF(0x4B5718) == 0.0f)
        return type;
    for (int k = 0; k < s_neswap; k++)
        if (type == s_eswap_from[k])
            return s_eswap_to[k];
    return type;
}

/* The other places that write an object's type (+0x2774): 1 sub_00168EC0 (object reset),
 * 2 sub_002F2780 (type passed through sub_002FE290), 3 sub_002F7020 (copied from another
 * object). Logged with their number in spawns.txt ("write N"); swapped like the spawn reads. */
uint16_t mymod_type_write(uint16_t type, int site)
{
    load_options();
    static int log = -1;
    if (log < 0)
        log = getenv("NGB_SPAWN_LOG") != NULL;
    int ingame = !(MEMF(0x4B5710) == 0.0f && MEMF(0x4B5714) == 0.0f && MEMF(0x4B5718) == 0.0f);
    uint16_t out = type;
    if (ingame)
        for (int k = 0; k < s_neswap; k++)
            if (type == s_eswap_from[k]) {
                out = s_eswap_to[k];
                break;
            }
    if (log && type) {
        FILE *f = fopen("recordings/spawns.txt", "a");
        if (f) {
            fprintf(f, "frame %6u write %d type %04X -> %04X\n", mymod_frames, site, type, out);
            fclose(f);
        }
    }
    return out;
}

/* ---- Kind swaps (variant_swap=TYPE:FROM:TO) ----
 * sub_002F2CC0 copies a spawn record's kind (+0x52) to object +0x277A, then its partner (+0x5B) to
 * +0x2791; it has already written the type (+0x2774). For SWAT soldiers the partner is 0x81 + the
 * kind, so it is moved by the same amount when it matches. */
uint32_t mymod_variant(uint32_t obj, int field, uint32_t value)
{
    load_options();
    if (!s_nvswap || (MEMF(0x4B5710) == 0.0f && MEMF(0x4B5714) == 0.0f && MEMF(0x4B5718) == 0.0f))
        return value;
    uint16_t type = MEM16(obj + 0x2774);
    for (int k = 0; k < s_nvswap; k++) {
        if (type != s_vswap_type[k])
            continue;
        if (field == 0 && value == s_vswap_from[k])
            return s_vswap_to[k];
        if (field == 1 && value == 0x81u + s_vswap_from[k] && MEM16(obj + 0x277A) == s_vswap_to[k])
            return 0x81u + s_vswap_to[k];
    }
    return value;
}

/* Kind swaps for objects spawned elsewhere: the first frame an object slot holds a new object
 * (its character data pointer changed), its kind is swapped there too. */
static void variant_frame(void)
{
    static uint32_t seen[48];
    if (!s_nvswap)
        return;
    int ingame = !(MEMF(0x4B5710) == 0.0f && MEMF(0x4B5714) == 0.0f && MEMF(0x4B5718) == 0.0f);
    for (int i = 1; i < 48; i++) {
        uint32_t o = 0x4B4E50u + 0x2800u * i, cd = MEM32(o + 0x26D8);
        if (cd == seen[i])
            continue;
        seen[i] = cd;
        if (!cd || !ingame)
            continue;
        uint16_t type = MEM16(o + 0x2774), kind = MEM16(o + 0x277A);
        for (int k = 0; k < s_nvswap; k++)
            if (type == s_vswap_type[k] && kind == s_vswap_from[k]) {
                MEM16(o + 0x277A) = s_vswap_to[k];
                if (MEM8(o + 0x2791) == 0x81u + s_vswap_from[k])
                    MEM8(o + 0x2791) = (uint8_t)(0x81u + s_vswap_to[k]);
                break;
            }
    }
}

/* Once a frame on the game's thread (src/cheats.c, ngb_frame_tick). */
extern ptrdiff_t g_xbox_mem_offset;
static void needed_dump(const char *why);
void mymod_load_enemies(void);
/* Auto Block hit log (2026-12-04, to find attacks that still hit Ryu): while the cheat is on, everything about
 * hits on Ryu goes to recordings/hits.txt -- the hit function's answer and reaction (src/intercept.c), the
 * damage calls (src/cheats.c), and each frame Ryu's action (0x4968B4) and health (0x58A3A0 + 0x1C6) when they
 * change, with the move number (+0x2788) of every Murai-type (0x15) object, 0x2800 apart from 0x4B4E50. */
#include <stdarg.h>
int ngb_cheat(int which);
void mymod_hitlog(const char *fmt, ...)
{
    static FILE *f;
    if (!f) {
#ifdef _WIN32
        _mkdir("recordings");
#else
        mkdir("recordings", 0755);
#endif
        f = fopen("recordings/hits.txt", "w");
        if (!f)
            return;
    }
    va_list ap;
    va_start(ap, fmt);
    fprintf(f, "frame %6u  ", mymod_frames);
    vfprintf(f, fmt, ap);
    fputc(10, f);
    va_end(ap);
    fflush(f);
}
/* (2026-12-04: a grab trace -- every function entry through g_recomp_entry_hook -- found Murai's grab:
 * sub_000299D0 -> sub_0002B6E0 forces Ryu's move. Removed again: it slowed the game.) */

/* Auto Block: Ryu loses no health. Hits are stopped in sub_001E1680 (src/cheats.c) and grabs in
 * ngb_auto_block_grab (src/intercept.c); anything else that still takes health (the player's health block
 * 0x58A3A0: +0x194 eight segments, +0x1C6 their sum) is put back here each frame -- only a drop of up to
 * 500 with the same segments in use (a level start or a loaded save sets the health too). */
static void health_keep(void)
{
    static uint16_t seg[8], sum = 0xFFFF;
    uint16_t now = MEM16(0x58A3A0 + 0x1C6);
    int same_bar = 1;   /* a load or a new level sets other segments: that is not a hit */
    for (int i = 0; i < 8; i++)
        same_bar &= (seg[i] == 0xFFFF) == (MEM16(0x58A3A0 + 0x194 + 2 * i) == 0xFFFF);
    if (sum != 0xFFFF && now < sum && now && sum - now <= 500 && same_bar) {
        mymod_hitlog("HEALTH put back %u -> %u", now, sum);
        for (int i = 0; i < 8; i++)
            MEM16(0x58A3A0 + 0x194 + 2 * i) = seg[i];
        MEM16(0x58A3A0 + 0x1C6) = sum;
        return;
    }
    for (int i = 0; i < 8; i++)
        seg[i] = MEM16(0x58A3A0 + 0x194 + 2 * i);
    sum = now;
}

static void hit_watch(void)
{
    if (!ngb_cheat(10))
        return;
    health_keep();
    static uint8_t act = 0xFF;
    static uint16_t hp = 0xFFFF;
    if (!ngb_cheat(10))
        return;
    uint8_t a = MEM8(0x4968B4);
    uint16_t h = MEM16(0x58A3A0 + 0x1C6);
    if (a == act && h == hp)
        return;
    char mv[160] = "";
    int n = 0;
    for (int i = 0; i < 0x40 && n < (int)sizeof mv - 24; i++) {
        uint32_t o = 0x4B4E50 + 0x2800u * i;
        if (MEM16(o + 0x2774) == 0x15)
            n += snprintf(mv + n, sizeof mv - n, " murai%d move %04X", i, MEM16(o + 0x2788));
    }
    mymod_hitlog("ryu action %02X -> %02X  health %u -> %u |%s", act, a, hp, h, mv);
    act = a, hp = h;
}

void mymod_frame(void)
{
    load_options();       /* installs the mission_file hook before any mission is loaded */
    mymod_frames++;
    hit_watch();
    needed_dump("frame");
    load_options();
    variant_frame();
    if (!s_nswap)
        return;
    static unsigned tick;
    if (s_mtn && mtn_at(s_mtn))
        return;                           /* still there and already changed */
    s_mtn = 0;
    if (++tick % 120)                     /* look for it every two seconds or so */
        return;
    uint32_t va = mtn_find();
    if (va) {
        mtn_apply(va);
        s_mtn = va;
    }
}

/* Spawn functions call this with the spawn record (generated code, tools/patch_enemy_pick.py).
 * With NGB_SPAWN_LOG it writes recordings/spawn_records.txt: the record's guest address and its
 * first 0x60 bytes, to find which loaded file the records come from (see all_loads.txt bufs). */
uint16_t mymod_enemy_pick_rec(uint32_t rec)
{
    if (getenv("NGB_SPAWN_LOG")) {
        static FILE *f;
        if (!f) f = fopen("recordings/spawn_records.txt", "w");
        if (f) {
            fprintf(f, "rec %08X type %04X :", rec, MEM16(rec + 0x50));
            for (uint32_t q = 0; q < 0x60; q += 4) fprintf(f, " %08X", MEM32(rec + q));
            fprintf(f, " | stack");
            for (uint32_t q = 0; q < 0x2000; q += 4) {
                uint32_t v = MEM32(esp + q);
                if (v >= 0x11000 && v < 0x329000) fprintf(f, " %X@%X", v, q);
            }
            fputc(10, f); fflush(f);
        }
    }
    return mymod_enemy_pick(MEM16(rec + 0x50));
}

/* load_enemy=TYPE: make every area also load TYPE's chr_*.afs, so enemy_swap can use enemies from
 * other chapters. Called (tools/patch_load_enemy.py) each time the game's area setup
 * (sub_002E1C80) adds a type to its needed-types list (u16 at 0xDB5804, count byte 0xDB5A02);
 * the loader (sub_0016CC60 etc.) then loads a file for every listed type. */

/* Debug (NGB_SPAWN_LOG): recordings/needed.txt, the game's needed-types list when it changes. */
const char *tn_name_at(uint32_t va);   /* action_log.c */
const char *tn_area_file(void);
/* recordings/area_chars.txt: area file + room + chr archives in the loaded-file table, on change */
static void area_chars_dump(void)
{
    static FILE *f; static char last[512];
    char cur[512]; size_t n = 0; char seen[64][16]; int ns = 0;
    n += snprintf(cur + n, sizeof cur - n, "%s room %u:", tn_area_file(), MEM16(0xDB9AC2));
    for (uint32_t sl = 0; sl < 64; sl++) {
        uint32_t a = 0xDB33E0 + sl * 0x20;
        if (!MEM32(a) || MEM16(a + 0x14) == 0xFFFF) continue;
        const char *nm = tn_name_at(MEM32(a));
        if (!nm) continue;
        int dup = 0;
        for (int k = 0; k < ns; k++) if (!strcmp(seen[k], nm)) dup = 1;
        if (dup || ns >= 64) continue;
        strncpy(seen[ns], nm, 15); seen[ns][15] = 0; ns++;
        if (n < sizeof cur - 20) n += snprintf(cur + n, sizeof cur - n, " %s", nm);
    }
    if (!strcmp(cur, last)) return;
    strcpy(last, cur);
    if (!f) f = fopen("recordings/area_chars.txt", "w");
    if (f) { fprintf(f, "frame %u %s%c", mymod_frames, cur, 10); fflush(f); }
}

/* recordings/load_keys.txt: character load keys set per room by sub_002ED290 from the stage script:
 * 0xD52D00 (4 bytes each: u16 value, u8 pool, u8 extra; pool 0xFF = unused) and 0xD69F80 (6 bytes each). */
static void load_keys_dump(void)
{
    static FILE *f; static uint32_t last;
    uint32_t h = MEM32(0xDB9350);
    for (uint32_t q = 0; q < 0x80; q += 4) h = h * 33 + MEM32(0xD52D00 + q);
    for (uint32_t q = 0; q < 0x60; q += 4) h = h * 33 + MEM32(0xD69F80 + q);
    if (h == last) return;
    last = h;
    if (!f) f = fopen("recordings/load_keys.txt", "w");
    if (!f) return;
    uint32_t ctx = MEM32(0xDB9350);
    fprintf(f, "frame %u %s room %u ctx %08X +20=%08X | A:", mymod_frames, tn_area_file(), MEM16(0xDB9AC2), ctx,
            ctx >= 0x10000 && ctx < 0x8000000 ? MEM32(ctx + 0x20) : 0);
    for (uint32_t k = 0; k < 32; k++) {
        uint32_t a = 0xD52D00 + k * 4;
        if (MEM8(a + 2) != 0xFF) fprintf(f, " %X/%X/%X", MEM8(a + 2), MEM16(a), MEM8(a + 3));
    }
    fprintf(f, " | B:");
    for (uint32_t k = 0; k < 16; k++) {
        uint32_t a = 0xD69F80 + k * 6;
        if (MEM8(a + 4) != 0xFF) fprintf(f, " %X/%X/%X", MEM8(a + 4), MEM16(a), MEM8(a + 5));
    }
    fputc(10, f); fflush(f);
}

/* recordings/ai_snap.bin (NGB_SPAWN_LOG): every 30 frames, the whole 0x2800-byte object of each enemy
 * whose type (+0x2774) is in NGB_SNAP_TYPES (default 0x55 cat and 0x44 Jonin), plus Ryu (slot 0).
 * Record: u32 frame, u32 slot, u32 type, then 0x2800 bytes. Used to find AI state fields. */
static void ai_snap_dump(void)
{
    static FILE *f; static unsigned tick;
    if (++tick % 30) return;
    uint32_t want[8] = {0x55, 0x44}; int nw = 2;
    const char *e = getenv("NGB_SNAP_TYPES");
    if (e) { nw = 0; while (*e && nw < 8) { char *x; want[nw++] = (uint32_t)strtoul(e, &x, 0); if (x == e) break; e = x; while (*e == ',') e++; } }
    for (uint32_t sl = 0; sl < 128; sl++) {
        uint32_t o = 0x4B4E50u + 0x2800u * sl, cd = MEM32(o + 0x26D8);
        if (cd < 0x10000 || cd >= 0x88000000u || (cd >= 0x04000000 && cd < 0x80000000u)) continue;
        if (MEM32(cd) != 0x5F726863u) continue;   /* chr_ */
        uint32_t t = MEM16(o + 0x2774); int ok = sl == 0;
        for (int k = 0; k < nw; k++) if (t == want[k]) ok = 1;
        if (!ok) continue;
        if (!f) f = fopen("recordings/ai_snap.bin", "wb");
        if (!f) return;
        uint32_t h[3] = {mymod_frames, sl, t};
        fwrite(h, 4, 3, f);
        fwrite((const void *)(intptr_t)(g_xbox_mem_offset + (ptrdiff_t)o), 1, 0x2800, f);
    }
    if (f) fflush(f);
}

/* recordings/memory.txt (NGB_SPAWN_LOG): on every change of the loaded-file table (0xDB33E0, 255 slots of 0x20:
 * +0 start, +4 end, +0x14 u16 file number), each memory pool of the pool table (0xDB98A4, 0x10 an entry, a pool
 * ending where the next starts): bytes used, the largest free gap, and the slots in use -- what runs out first. */
static void memory_dump(void)
{
    static FILE *f; static uint32_t last;
    uint32_t h = 0, used_slots = 0;
    for (uint32_t s = 0; s < 255; s++) {
        uint32_t a = 0xDB33E0 + s * 0x20;
        h = h * 33 + MEM32(a) + MEM32(a + 4) * 7;
        if (MEM32(a)) used_slots++;
    }
    if (h == last) return;
    last = h;
    if (!f) f = fopen("recordings/memory.txt", "w");
    if (!f) return;
    fprintf(f, "frame %u %s: %u of 255 file slots used\n", mymod_frames, tn_area_file(), used_slots);
    for (int p = 0; p < 34; p++) {
        uint32_t ps = MEM32(0xDB98A4 + 0x10 * p), pe = MEM32(0xDB98B4 + 0x10 * p);
        if (!ps || pe <= ps || pe - ps > 0x4000000) continue;
        uint32_t st[255], en[255], k = 0, used = 0;
        for (uint32_t s = 0; s < 255; s++) {
            uint32_t a = 0xDB33E0 + s * 0x20, b = MEM32(a), e = MEM32(a + 4);
            if (b >= ps && b < pe && e > b) { st[k] = b; en[k] = e > pe ? pe : e; used += en[k] - b; k++; }
        }
        for (uint32_t i = 1; i < k; i++)          /* by start */
            for (uint32_t j = i; j > 0 && st[j - 1] > st[j]; j--) {
                uint32_t t = st[j]; st[j] = st[j - 1]; st[j - 1] = t;
                t = en[j]; en[j] = en[j - 1]; en[j - 1] = t;
            }
        uint32_t gap = 0, at = ps;
        for (uint32_t i = 0; i < k; i++) {
            if (st[i] > at && st[i] - at > gap) gap = st[i] - at;
            if (en[i] > at) at = en[i];
        }
        if (pe > at && pe - at > gap) gap = pe - at;
        fprintf(f, "   pool %2d %08X-%08X %7.2f MB: %3u files %7.2f MB used, largest gap %7.2f MB\n", p, ps, pe,
                (pe - ps) / 1048576.0, k, used / 1048576.0, gap / 1048576.0);
    }
    fflush(f);
}

static void needed_dump(const char *why)
{
    static FILE *f; static uint32_t last;
    if (!getenv("NGB_SPAWN_LOG")) return;
    area_chars_dump();
    ai_snap_dump();
    load_keys_dump();
    {   /* also recordings/chr_slots.txt: the loaded chr table at 0xDB33E0 (0x20 bytes a slot) */
        static FILE *sf; static uint32_t sl;
        uint32_t hh = 0;
        for (uint32_t q = 0; q < 64 * 0x20; q += 4) hh = hh * 33 + MEM32(0xDB33E0 + q);
        if (hh != sl) {
            sl = hh;
            if (!sf) sf = fopen("recordings/chr_slots.txt", "w");
            if (sf) {
                fprintf(sf, "== frame %u\n", mymod_frames);
                for (uint32_t s = 0; s < 64; s++) {
                    uint32_t a = 0xDB33E0 + s * 0x20, nz = 0;
                    for (uint32_t q = 0; q < 0x20; q += 4) nz |= MEM32(a + q);
                    if (!nz) continue;
                    fprintf(sf, "%2u", s);
                    for (uint32_t q = 0; q < 0x20; q += 4) fprintf(sf, " %08X", MEM32(a + q));
                    uint32_t d = MEM32(a);
                    if (d >= 0x10000 && d < 0x8000000) fprintf(sf, "  [%.8s]", (const char *)(intptr_t)(g_xbox_mem_offset + (ptrdiff_t)d));
                    fputc(10, sf);
                }
                fflush(sf);
            }
        }
    }
    memory_dump();
    unsigned n = MEM8(0xDB5A02);
    uint32_t h = n * 7 + MEM8(0xDA4FC2);
    for (unsigned i = 0; i < MEM8(0xDA4FC2); i++) h = h * 31 + MEM16(0xDA4DC4 + i * 2);
    for (unsigned i = 0; i < n; i++) h = h * 31 + MEM16(0xDB5804 + i * 2);
    if (h == last && why[0] == 'f') return;
    last = h;
    if (!f) f = fopen("recordings/needed.txt", "w");
    if (!f) return;
    fprintf(f, "frame %u %s A(DA4DC4) n %u:", mymod_frames, why, MEM8(0xDA4FC2));
    for (unsigned i = 0; i < MEM8(0xDA4FC2); i++) fprintf(f, " %04X", MEM16(0xDA4DC4 + i * 2));
    fprintf(f, "\n   B n %u:", n);
    for (unsigned i = 0; i < n; i++) fprintf(f, " %04X", MEM16(0xDB5804 + i * 2));
    fputc(10, f); fflush(f);
}

static void load_files_in(uint32_t L)
{
    unsigned n = MEM8(L + 0x602), i;
    if (!s_nload || n == 0) return;
    if (s_load_when >= 0) {   /* only a list that already loads this file (e.g. 0x156 Jonin) */
        for (i = 0; i < n; i++)
            if (MEM16(L + 0x404 + i * 2) == (uint16_t)s_load_when) break;
        if (i == n) return;
    }
    else if (s_ndrop) {   /* no load_files_when: only lists holding one of drop_files */
        int hit = 0;
        for (i = 0; i < n && !hit; i++)
            for (int k = 0; k < s_ndrop; k++)
                if (MEM16(L + 0x404 + i * 2) == s_drop[k]) { hit = 1; break; }
        if (!hit) return;
    }
    int d = 0;   /* next drop_files entry whose place a loaded file takes (no shifting) */
    for (int k = 0; k < s_nload; k++) {
        n = MEM8(L + 0x602);
        for (i = 0; i < n; i++)
            if (MEM16(L + 0x404 + i * 2) == s_load_enemy[k]) break;
        if (i < n) continue;               /* already listed */
        unsigned at = n;
        for (; d < s_ndrop && at == n; d++)
            for (i = 0; i < n; i++)
                if (MEM16(L + 0x404 + i * 2) == s_drop[d]) { at = i; break; }
        if (at == n) {
            if (n >= 0xFF) return;
            MEM8(L + 0x602) = (uint8_t)(n + 1);
        }
        MEM16(L + 0x404 + at * 2) = s_load_enemy[k];
        MEM32(L + at * 4) = 0;
    }
}

/* Two file lists share one layout (u32[255] at +0, u16 file numbers at +0x404, count byte at
 * +0x602): 0xDB5400 (marks loaded slots, sub_0016CC60...) and 0xDA49C0. */
void mymod_load_enemies(void)
{
    load_options();
    /* list B (0xDB5400) is per area: adding there did not load the files and broke areas */
    load_files_in(0xDA49C0);
}

/* Called by the file-list workers (tools/patch_load_list.py) with the list they process. Logs each
 * new list (recordings/lists.txt, NGB_SPAWN_LOG) and adds load_files when load_files_when is in it. */
void mymod_list_tick(uint32_t L)
{
    load_options();
    if (getenv("NGB_SPAWN_LOG")) {
        static FILE *f; static uint32_t last;
        unsigned n = MEM8(L + 0x602);
        uint32_t h = L * 7 + n;
        for (unsigned i = 0; i < n; i++) h = h * 31 + MEM16(L + 0x404 + i * 2);
        if (h != last) {
            last = h;
            if (!f) f = fopen("recordings/lists.txt", "w");
            if (f) {
                fprintf(f, "frame %u list %08X n %u:", mymod_frames, L, n);
                for (unsigned i = 0; i < n; i++) fprintf(f, " %04X", MEM16(L + 0x404 + i * 2));
                fputc(10, f); fflush(f);
            }
        }
    }
    /* Add once per filling of a list: the workers cross off loaded files from the end (0xFFFF,
     * then count - 1), so re-checking would add them again forever (the game hung loading). */
    static uint32_t done[64];   /* lists already given load_files (exact addresses) */
    unsigned k, n = MEM8(L + 0x602);
    for (k = 0; k < 64 && done[k] != L; k++) ;
    if (n == 0) { if (k < 64) done[k] = 0; return; }
    if (k < 64 || L < 0x1000 || L >= 0x4000000) return;
    unsigned before = n;
    load_files_in(L);
    if (MEM8(L + 0x602) != before || MEM16(L + 0x404) != 0xFFFF) {
        for (k = 0; k < 64 && done[k]; k++) ;
        if (k < 64) done[k] = L;
    }
}

/* recordings/load_trace.txt (NGB_SPAWN_LOG): character-load calls, see tools/patch_load_trace.py */
void mymod_load_trace(uint32_t fn, uint32_t sp, uint32_t r_eax, uint32_t r_ecx, uint32_t r_esi)
{
    static FILE *f; static int on = -1;
    if (on < 0) on = getenv("NGB_SPAWN_LOG") != 0;
    if (!on) return;
    if (!f) f = fopen("recordings/load_trace.txt", "w");
    if (!f) return;
    fprintf(f, "frame %u %s ", mymod_frames, tn_area_file());
    if (fn == 0x173880)
        fprintf(f, "LOADCHR from %08X list %08X pool %u key %X extra %X  a4 %X%c", MEM32(sp), MEM32(sp + 4), MEM32(sp + 8),
                MEM32(sp + 0xC), r_eax & 0xFF, MEM32(sp + 0x10), 10);
    else if (fn == 0x2ED940) {
        uint32_t k = MEM32(sp + 4);
        fprintf(f, "KEYS from %08X keys %X %X %X %X%c", MEM32(sp), MEM16(k), MEM16(k + 2), MEM16(k + 4), MEM16(k + 6), 10);
    } else
        fprintf(f, "ADD from %08X list %08X file %04X%c", MEM32(sp), r_ecx, r_esi & 0xFFFF, 10);
    fflush(f);
}

/* load_chars (tools/patch_load_chars.py): extra characters for sub_002EE0D0's area load list */
const char *tn_area_file(void);
uint32_t mymod_load_chars_n(uint32_t zone)   /* zone: the load list's (sub_002EE0D0's argument) */
{
    load_options();
    const char *af = tn_area_file();
    uint32_t n = 0;
    for (int i = 0; i < s_nlchars; i++) {
        const char *ar = s_lgarea[s_lgrp[i]];
        if (ar[0] && strncmp(af, ar, strlen(ar))) continue;
        int g = s_lgrp[i], zok = !s_nlgzone[g];
        for (int z = 0; z < s_nlgzone[g]; z++) zok |= s_lgzone[g][z] == (uint16_t)zone;
        if (!zok) continue;
        s_lsel_key[n] = s_lchars[i]; s_lsel_pool[n++] = s_lpool[i];
    }
    return n;
}
uint32_t mymod_load_chars_key(uint32_t i) { return i < 64 ? s_lsel_key[i] : 0; }
uint32_t mymod_load_chars_pool(uint32_t i) { return i < 64 ? s_lsel_pool[i] : 0; }
