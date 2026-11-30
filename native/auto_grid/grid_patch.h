/* SPDX-License-Identifier: MIT
 * Eight-car race grid for the 52 MiB user partition (MEMSIZE=1 on a PSP-2000/3000/Go or an emulator in those
 * models). The USA v2 engine sizes about a dozen structures for four cars; grid_table.h holds the one-instruction
 * changes that size them for eight (docs/GRID-SIZE-2026-10-05.md). Several of them change allocation sizes of
 * objects the game builds at boot, so the table goes in from module_start, before the game's own entry runs.
 *
 * All or nothing: every original word must match first, at .text or .text+0x28 like the other hooks, or nothing is
 * written. On a 24 MiB partition nothing is written at all, so a PSP-1000 runs the stock four-car engine and the
 * memory layout every gate measured. The game script learns the outcome by itself: MRaceParameter only keeps a
 * racers_max above four once the clamp at RVA 0xD1A4C is patched (bootstrap_phase2.raceGridSize). */
#ifndef GTC_GRID_PATCH_H
#define GTC_GRID_PATCH_H
#include "grid_table.h"
#include "net_mirror.h"
#include "grid_spots.h"

#define GTC_GRID_MIN_FREE (32u * 1024u * 1024u)   /* 52 MiB partition: ~44 MiB free here; 24 MiB: under 24 */

static uint32_t gtc_grid_mismatch = 0xFFFFFFFFu;   /* first table entry that did not match, for grid.log */
static uint32_t gtc_grid_free, gtc_grid_text;
static uint32_t gtc_grid_state;   /* 0 not tried, 1 applied, 2 small partition, 3 no module, 4 signature mismatch, 5 built without it;
                                     0x10 set: the grid-spot hook is in; 0x20: the start-delay accessors are bounded;
                                     0x40: the ad-hoc host sends P's per-car arrays in the stock layout */


/* Grid spots past a course's own list. Courses store 6 starting spots (54 of them), 4 (20), 5 (Smokey Mountain) or 8
 * (Trial Mountain); getGridPose (RVA 0xFA398) returns 0 past the list and the car is then dropped onto the racing line
 * some 400 m back. Its single caller (jal at RVA 0xCF478) goes through here instead: a slot past the list follows the
 * listed spot of its column along the course (grid_spots.h: arc length along the runway's checkpoint line, the
 * column's lateral offset and yaw relative to that line, height from the runway's road mesh). Until 1.1 it moved
 * along the straight line through the column's last two spots and kept their height and heading, which put the last
 * two cars of Costa di Amalfi 3.6-4.2 m under the climbing road, behind its barrier (#57, #51), and off the road on
 * nine more courses (scripts/grid_spots_check.py --old). Under four listed spots the stock answer stands.
 * The caller also skips the grid for EVERY car once the race has more cars than the course has spots
 * (`slt s0,s0,v0` at RVA 0xCF460, spots < the scene's order count) and lines the whole field up on the racing line
 * instead, one car every 130 m on High Speed Ring. With the hook every slot has a spot, so that comparison is made
 * false (`slt s0,zero,zero`) together with the call. */
#define GTC_GRID_CALL_RVA  0x0CF478u
#define GTC_GRID_SKIP_SITE_RVA 0x0CF460u
#define GTC_GRID_POSE_RVA  0x0FA398u
#define GTC_GRID_COUNT_RVA 0x0FA360u
/* Jump targets of the two `j` words the signature reads (the j after the call, the count wrapper's j to gridCount).
 * The loader relocates j like jal, so they are compared against the address in memory, not the file's word. */
#define GTC_GRID_JOIN_RVA  0x0CF494u
#define GTC_GRID_COUNT_IMPL_RVA 0x0F6EACu
typedef int (*gtc_grid_pose_fn)(void *, int, float *, float *);
typedef int (*gtc_grid_count_fn)(void *);
static gtc_grid_pose_fn g_grid_pose;
static gtc_grid_count_fn g_grid_count;
static volatile uint32_t *g_grid_call_site;
static uint32_t g_grid_call_word;

/* The course object getGridPose reads: course -> {runway, override list}. The runway (RNW4) is the container's block
 * after the loader's fix-up (0xFF958 turns its offsets into addresses and stores its own address at +4). */
static int gtc_grid_runway(void *course, gtc_runway_view *rw)
{
    const uint8_t *r, *const *x;
    if (!course || !(x = *(const uint8_t *const *const *)course) || !(r = x[0])) return 0;
    if (((uintptr_t)r & 3u) || *(const uint32_t *)r != 0x34574E52u || *(const uintptr_t *)(r + 4) != (uintptr_t)r) return 0;
    rw->length = *(const float *)(r + 0x14);
    rw->loop = *(const float *)(r + 0x1C) == 0.0f;
    rw->cp_count = *(const uint16_t *)(r + 0x3C); rw->cp = *(const float *const *)(r + 0x60);
    rw->vtx_count = *(const uint16_t *)(r + 0x46); rw->vtx = *(const float *const *)(r + 0x74);
    rw->tri_count = *(const uint16_t *)(r + 0x48); rw->tri = *(const uint16_t *const *)(r + 0x78);
    if (!rw->cp || ((uintptr_t)rw->cp & 3u) || !(rw->length > 0.0f)) rw->cp = 0;
    if (!rw->vtx || !rw->tri || ((uintptr_t)rw->vtx & 3u) || ((uintptr_t)rw->tri & 1u)) { rw->vtx = 0; rw->tri = 0; }
    return rw->cp != 0;
}

/* Debugger telemetry: per slot, how its spot was made (gtc_spot_* code; 0 never asked, 3 listed, -9 the straight
 * line because the course has no usable runway) and the pose handed to the game. */
typedef struct { int32_t code; float x, y, z, yaw; } gtc_grid_spot_record;
volatile gtc_grid_spot_record gtc_grid_spots[8];

/* 2 KB for grid_spots' near-triangle list, taken from the user partition the first time a slot past the list is
 * placed. That only happens on 52 MiB (the hook is installed nowhere else), and it stays for the module's life. */
static uint16_t *gtc_grid_scratch(void)
{
    static uint16_t *scratch;
    static int tried;
    if (!tried) {
        SceUID block;
        tried = 1;
        block = sceKernelAllocPartitionMemory(2, "gtcgridspots", PSP_SMEM_High, GTC_SPOT_SCRATCH * sizeof(uint16_t), 0);
        if (block >= 0) scratch = (uint16_t *)sceKernelGetBlockHeadAddr(block);
    }
    return scratch;
}

int gtc_grid_pose_hook(void *course, int slot, float *pos, float *rot)
{
    int n = g_grid_count(course), i, last, ahead, rows, code;
    float p[3], r[3];
    gtc_spot listed[GTC_SPOT_LISTED_MAX], out;
    gtc_runway_view rw;
    if (slot < n || n < 4 || n > (int)GTC_SPOT_LISTED_MAX || slot >= 8) {
        code = g_grid_pose(course, slot, pos, rot);
        if (slot >= 0 && slot < 8 && code) {
            gtc_grid_spots[slot].code = 3;
            gtc_grid_spots[slot].x = pos[0]; gtc_grid_spots[slot].y = pos[1]; gtc_grid_spots[slot].z = pos[2];
            gtc_grid_spots[slot].yaw = rot[1];
        }
        return code;
    }
    for (i = 0; i < n; ++i) {
        if (!g_grid_pose(course, i, p, r)) return 0;
        listed[i].x = p[0]; listed[i].y = p[1]; listed[i].z = p[2]; listed[i].yaw = r[1];
    }
    zero(&rw, sizeof(rw));
    gtc_grid_runway(course, &rw);
    rw.scratch = gtc_grid_scratch();
    if (!gtc_spot_column(&rw, listed, n, slot, &last, &ahead, &rows)) return 0;
    code = rw.cp ? gtc_spot_behind(&rw, &listed[last], &listed[ahead], rows, &out) : -9;
    if (code < 0) {   /* the 1.1 answer: straight on through the column's two spots, their height and heading */
        out = listed[last];
        out.x += (float)rows * (listed[last].x - listed[ahead].x);
        out.z += (float)rows * (listed[last].z - listed[ahead].z);
    }
    pos[0] = out.x; pos[1] = out.y; pos[2] = out.z;
    rot[0] = 0.0f; rot[1] = out.yaw; rot[2] = 0.0f;
    gtc_grid_spots[slot].code = code;
    gtc_grid_spots[slot].x = out.x; gtc_grid_spots[slot].y = out.y; gtc_grid_spots[slot].z = out.z;
    gtc_grid_spots[slot].yaw = out.yaw;
    return 1;
}

static uint32_t gtc_grid_j(uintptr_t target)
{
    return 0x08000000u | (((uint32_t)target >> 2) & 0x03FFFFFFu);
}

/* Start delays (s8 seconds; 0xd7b10 releases a car at GO + delay) live in the race parameter as s8[4] at +0x58.
 * The setter 0xd0d04 is called per car by 0x5b8d0 and a script binding; the getter 0xd0d14 per car by the race-start
 * loop 0xdcfcc, the ranking 0xd8a14 / 0xd8a98 and a script binding. Neither checks the slot, so with eight cars slots
 * 4..7 read and wrote the four bytes after the array: on a career save made by 1.0.0 they held 95, 110, 44 and 118,
 * and the player, last on the grid, sat two minutes after GO. Both accessors now jump here: slots 4..7 have none. */
#define GTC_GRID_DELAY_SET_SITE_RVA 0x0D0CDCu
#define GTC_GRID_DELAY_GET_SITE_RVA 0x0D0CECu

int gtc_grid_delay_get(void *const *rp, unsigned slot)
{
    return slot < 4u ? ((const int8_t *)*rp)[0x58 + slot] : 0;
}

void gtc_grid_delay_set(void *const *rp, unsigned slot, int value)
{
    if (slot < 4u) ((int8_t *)*rp)[0x58 + slot] = (int8_t)value;
}

/* Both accessors are lw v0,0(a0) / addu a1,a1,v0 / jr ra / {sb a2 | lb v0},0x58(a1). The first two words become
 * j <ours> / nop, so a1 still holds the slot when ours starts and ra still returns to the game's caller. */
static int gtc_grid_delay_words(volatile const uint32_t *site, uint32_t last)
{
    return site[0] == 0x8C820000u && site[1] == 0x00A22821u && site[2] == 0x03E00008u && site[3] == last;
}

static int gtc_grid_delay_install(uintptr_t text, int check_only)
{
    volatile uint32_t *set = (volatile uint32_t *)(text + GTC_GRID_DELAY_SET_SITE_RVA);
    volatile uint32_t *get = (volatile uint32_t *)(text + GTC_GRID_DELAY_GET_SITE_RVA);
    if (!gtc_grid_delay_words(set, 0xA0A60058u) || !gtc_grid_delay_words(get, 0x80A20058u) ||
        (((uintptr_t)gtc_grid_delay_get ^ text) & 0xF0000000u) ||
        (((uintptr_t)gtc_grid_delay_set ^ text) & 0xF0000000u)) return 0;
    if (check_only) return 1;
    set[0] = gtc_grid_j((uintptr_t)gtc_grid_delay_set); set[1] = 0u;
    get[0] = gtc_grid_j((uintptr_t)gtc_grid_delay_get); get[1] = 0u;
    sceKernelDcacheWritebackRange((void *)set, 32);
    sceKernelIcacheInvalidateRange((void *)set, 32);
    gtc_grid_state |= 0x20u;
    return 1;
}

static int gtc_grid_hook_install(uintptr_t text, int check_only)
{
    volatile uint32_t *site = (volatile uint32_t *)(text + GTC_GRID_CALL_RVA);
    volatile uint32_t *skip = (volatile uint32_t *)(text + GTC_GRID_SKIP_SITE_RVA);
    if (*skip != 0x0202802Au || site[-1] != 0x2627000Cu || site[0] != gtc_jal(text + GTC_GRID_POSE_RVA) || site[1] != 0u ||
        site[2] != gtc_grid_j(text + GTC_GRID_JOIN_RVA) || *(const uint32_t *)(text + GTC_GRID_POSE_RVA) != 0x27BDFFE0u ||
        *(const uint32_t *)(text + GTC_GRID_COUNT_RVA) != gtc_grid_j(text + GTC_GRID_COUNT_IMPL_RVA) ||
        *(const uint32_t *)(text + GTC_GRID_COUNT_RVA + 4) != 0x8C840000u ||
        (((uintptr_t)gtc_grid_pose_hook ^ text) & 0xF0000000u)) return 0;
    if (check_only) return 1;
    g_grid_pose = (gtc_grid_pose_fn)(text + GTC_GRID_POSE_RVA);
    g_grid_count = (gtc_grid_count_fn)(text + GTC_GRID_COUNT_RVA);
    g_grid_call_site = site;
    g_grid_call_word = *site;
    *site = gtc_jal((uintptr_t)gtc_grid_pose_hook);
    *skip = 0x0000802Au;
    sceKernelDcacheWritebackRange((void *)skip, (uintptr_t)(site + 1) - (uintptr_t)skip);
    sceKernelIcacheInvalidateRange((void *)skip, (uintptr_t)(site + 1) - (uintptr_t)skip);
    gtc_grid_state |= 0x10u;
    return 1;
}

/* Ad-hoc host: the network copy of the race-state struct P in the stock format (net_mirror.h). The single caller of
 * the mirror put 0xEB2C4 (jal at RVA 0xE148C, a0 = mirror, a1 = P) goes through here; the put itself, its lock and its
 * flag are the game's. */
#define GTC_GRID_MIRROR_CALL_RVA 0x0E148Cu
#define GTC_GRID_MIRROR_PUT_RVA  0x0EB29Cu
typedef void (*gtc_grid_mirror_put_fn)(void *, const uint8_t *);
static gtc_grid_mirror_put_fn g_grid_mirror_put;

void gtc_grid_mirror_hook(void *mirror, const uint8_t *p)
{
    uint32_t image[GTC_NET_P_BYTES / 4u];
    gtc_net_p_image((uint8_t *)image, p);
    g_grid_mirror_put(mirror, (const uint8_t *)image);
}

static int gtc_grid_mirror_install(uintptr_t text, int check_only)
{
    volatile uint32_t *site = (volatile uint32_t *)(text + GTC_GRID_MIRROR_CALL_RVA);
    const uint32_t *put = (const uint32_t *)(text + GTC_GRID_MIRROR_PUT_RVA);
    if (site[-1] != 0x8EA20000u || site[0] != gtc_jal(text + GTC_GRID_MIRROR_PUT_RVA) || site[1] != 0x8C440114u ||
        put[0] != 0x27BDFFF0u || put[10] != 0x26260160u || put[11] != 0x26070120u ||
        (((uintptr_t)gtc_grid_mirror_hook ^ text) & 0xF0000000u)) return 0;
    if (check_only) return 1;
    g_grid_mirror_put = (gtc_grid_mirror_put_fn)(text + GTC_GRID_MIRROR_PUT_RVA);
    *site = gtc_jal((uintptr_t)gtc_grid_mirror_hook);
    sceKernelDcacheWritebackRange((void *)site, 4);
    sceKernelIcacheInvalidateRange((void *)site, 4);
    gtc_grid_state |= 0x40u;
    return 1;
}

static int gtc_grid_matches(uintptr_t text)
{
    unsigned i;
    for (i = 0; i < GTC_GRID_IMM_COUNT; ++i)
        if ((*(const uint32_t *)(text + gtc_grid_imm[i][0]) & 0xFFFFu) != (gtc_grid_imm[i][1] >> 16)) { gtc_grid_mismatch = i; return 0; }
    for (i = 0; i < GTC_GRID_WORD_COUNT; ++i)
        if (*(const uint32_t *)(text + gtc_grid_word[i][0]) != gtc_grid_word[i][1]) { gtc_grid_mismatch = 0x1000u + i; return 0; }
    return gtc_grid_hook_install(text, 1) &&
           gtc_grid_delay_install(text, 1) &&
           gtc_grid_mirror_install(text, 1);
}

static void gtc_grid_apply(uintptr_t text)
{
    unsigned i;
    uint32_t lo = 0xFFFFFFFFu, hi = 0;
    for (i = 0; i < GTC_GRID_IMM_COUNT; ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(text + gtc_grid_imm[i][0]);
        *site = (*site & 0xFFFF0000u) | (gtc_grid_imm[i][1] & 0xFFFFu);
        if (gtc_grid_imm[i][0] < lo) lo = gtc_grid_imm[i][0];
        if (gtc_grid_imm[i][0] > hi) hi = gtc_grid_imm[i][0];
    }
    for (i = 0; i < GTC_GRID_WORD_COUNT; ++i) {
        *(volatile uint32_t *)(text + gtc_grid_word[i][0]) = gtc_grid_word[i][2];
        if (gtc_grid_word[i][0] < lo) lo = gtc_grid_word[i][0];
        if (gtc_grid_word[i][0] > hi) hi = gtc_grid_word[i][0];
    }
    sceKernelDcacheWritebackRange((void *)(text + lo), hi - lo + 4);
    sceKernelIcacheInvalidateRange((void *)(text + lo), hi - lo + 4);
}

static void gtc_grid_install(void)
{
    SceUID ids[64];
    int count = 0, i;
#ifdef GTC_NO_GRID
    gtc_grid_state = 5; return;   /* diagnostic build: the engine stays stock */
#endif
    gtc_grid_free = (uint32_t)sceKernelTotalFreeMemSize();
    if (gtc_grid_free < GTC_GRID_MIN_FREE) { gtc_grid_state = 2; return; }
    gtc_grid_state = 3;
    if (sceKernelGetModuleIdList(ids, sizeof(ids), &count) < 0) return;
    if (count > 64) count = 64;
    for (i = 0; i < count; ++i) {
        SceKernelModuleInfo info;
        uintptr_t text;
        zero(&info, sizeof(info)); info.size = sizeof(info);
        if (sceKernelQueryModuleInfo(ids[i], &info) < 0 || !name_matches(info.name)) continue;
        text = info.text_addr; gtc_grid_text = (uint32_t)text;
        if (!mapped(&info, text, 0x4767B4u)) { gtc_grid_state = 4; return; }
        if (gtc_grid_matches(text)) {
            gtc_grid_apply(text); gtc_grid_state = 1; gtc_grid_hook_install(text, 0);
            gtc_grid_delay_install(text, 0); gtc_grid_mirror_install(text, 0); return;
        }
        if (mapped(&info, text + 0x28, 0x4767B4u) && gtc_grid_matches(text + 0x28)) {
            gtc_grid_apply(text + 0x28); gtc_grid_state = 1; gtc_grid_hook_install(text + 0x28, 0);
            gtc_grid_delay_install(text + 0x28, 0); gtc_grid_mirror_install(text + 0x28, 0); return;
        }
        gtc_grid_state = 4;
        return;
    }
}
#endif
