/* SPDX-License-Identifier: MIT
 * Grid spots past a course's own list, placed along the course instead of in a straight line.
 *
 * A course's runway (RNW4) carries the spots the engine knows (4 on most of the old tracks, 6 on most, 8 on Trial
 * Mountain) and a checkpoint list: Left / Middle / Right points and the distance V along the lap of each, 14-80 m
 * apart. An extra spot keeps what its column's last listed spot has relative to the course - its lateral offset from
 * the checkpoint line, its yaw relative to the line's direction, its height above the road - and moves back along
 * the line by whole row spacings, measured along the line from that spot to the one a row ahead of it. The line
 * between checkpoints is a cubic Hermite curve with V as its parameter (tangents by finite differences over V), so
 * the spot follows a bend between two checkpoints 60 m apart instead of cutting the chord. Height comes from the
 * runway's road mesh at the new x/z, the layer nearest the height the checkpoint line predicts (bridges and the
 * figure-eight cross themselves). Where the road narrows or forks behind the listed grid and the car would not be
 * whole on the mesh, the spot slides across the course (towards the checkpoint line first, at most 3 m) until it is.
 *
 * Pure math over plain arrays: plugin.c reads the in-memory runway and the engine's own pose for the listed spots;
 * the host test and scripts/grid_spots_check.py run this exact file on every course container of the disc. */
#ifndef GTC_GRID_SPOTS_H
#define GTC_GRID_SPOTS_H
#include <stdint.h>

#define GTC_CP_FLOATS 10u          /* Left xyz, Middle xyz, Right xyz, V */
#define GTC_TRI_HALVES 6u          /* three u16 vertex indices, then 6 bytes the spots do not read */
#define GTC_VTX_FLOATS 4u          /* x y z w */

typedef struct {
    const float *cp;               /* cp_count * GTC_CP_FLOATS */
    unsigned cp_count;
    float length;                  /* CourseLength: V wraps here on a closed lap */
    int loop;                      /* GoalVCoord == 0 */
    const float *vtx;              /* vtx_count * GTC_VTX_FLOATS, may be 0 */
    unsigned vtx_count;
    const uint16_t *tri;           /* tri_count * GTC_TRI_HALVES, may be 0 */
    unsigned tri_count;
    uint16_t *scratch;             /* GTC_SPOT_SCRATCH entries for the triangles near a spot, or 0 */
} gtc_runway_view;
#define GTC_SPOT_SCRATCH 1024u

/* Pose of a spot as the game's getGridPose returns it: position, then yaw (rot[1]; rot[0] and rot[2] are 0). */
typedef struct { float x, y, z, yaw; } gtc_spot;

/* Result codes: why a spot was or was not placed along the course (kept in grid telemetry). */
enum {
    GTC_SPOT_OK = 1,
    GTC_SPOT_SLID = 2,             /* moved across the course to keep the whole car on the road mesh */
    GTC_SPOT_UNFIT = 4,            /* along the course, but no move within reach puts the whole car on the mesh */
    GTC_SPOT_NO_LINE = -1,         /* fewer than 3 checkpoints */
    GTC_SPOT_FAR = -2,             /* a listed spot lies far from the checkpoint line */
    GTC_SPOT_SPACING = -3,         /* row spacing along the line outside 3..60 m */
    GTC_SPOT_END = -4              /* a point-to-point runway ends before the spot */
};

#define GTC_SPOT_LISTED_MAX 8u

/* Which listed spot an extra slot follows. The engine's list is not always in grid order (Test Course lists its
 * fourth row before its third, Costa di Amalfi reverse its second spot ahead of its first), so the listed spots are
 * ordered by their distance along the lap, front first; slot n + j follows the (n - 2 + j % 2)-th of that order,
 * `rows` = j / 2 + 1 rows behind it, with the spot two places ahead of it in the order as its row spacing.
 * Without a checkpoint line: the list order, as the 1.1 PRX did. Returns 0 for a slot that is listed or n < 4. */
int gtc_spot_column(const gtc_runway_view *rw, const gtc_spot *listed, int n, int slot, int *last, int *ahead, int *rows);

/* The spot `rows` row spacings behind `last` (the column's last listed spot), with `ahead` the listed spot one row in
 * front of it in the same column. Returns GTC_SPOT_OK and fills *out, or a negative code and leaves *out alone. */
int gtc_spot_behind(const gtc_runway_view *rw, const gtc_spot *last, const gtc_spot *ahead, int rows, gtc_spot *out);

/* Road surface height at x/z nearest to `near` (within +-limit); returns 1 and *height, or 0. Exposed for tests. */
int gtc_road_height(const gtc_runway_view *rw, float x, float z, float near, float limit, float *height);

float gtc_spot_atan2(float y, float x);
float gtc_spot_sin(float a);
#endif
