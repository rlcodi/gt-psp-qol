/* SPDX-License-Identifier: MIT
 * Grid spots along the course: see grid_spots.h. */
#include "grid_spots.h"

#define GTC_SPOT_FAR_M 40.0f       /* a listed spot further than this from the checkpoint line: not ours to follow */
#define GTC_SPOT_MIN_ROW 3.0f
#define GTC_SPOT_MAX_ROW 60.0f
#define GTC_SPOT_HEIGHT_M 8.0f     /* road layer search around the predicted height */
#define GTC_SPOT_HALF_L 2.3f       /* footprint of a car: 4.6 x 2.0 m */
#define GTC_SPOT_HALF_W 1.0f
#define GTC_SPOT_SLIDE_M 3.0f
#define GTC_SPOT_CREEP_M 2.0f
#define GTC_SPOT_SLIDE_MARGIN 0.3f

static float gtc_sqrt(float v)
{
    if (!(v > 0.0f)) return 0.0f;
#if defined(__mips__)
    {
        float r;
        __asm__("sqrt.s %0, %1" : "=f"(r) : "f"(v));
        return r;
    }
#else
    {
        /* Host: Newton on a bit-level guess, enough for 1e-6 relative after five steps. */
        union { float f; uint32_t u; } g;
        float r;
        int i;
        g.f = v; g.u = 0x1FBD1DF5u + (g.u >> 1);
        r = g.f;
        for (i = 0; i < 5; ++i) r = 0.5f * (r + v / r);
        return r;
    }
#endif
}

static float gtc_abs(float v) { return v < 0.0f ? -v : v; }

/* Polynomial atan2, max error about 2e-4 rad (0.01 degree): good enough for a yaw. */
float gtc_spot_atan2(float y, float x)
{
    float ax = gtc_abs(x), ay = gtc_abs(y), hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax, a, s, r;
    if (hi == 0.0f) return 0.0f;
    a = lo / hi; s = a * a;
    r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0.0f) r = 3.14159274f - r;
    return y < 0.0f ? -r : r;
}

/* sin over any angle: reduce to [-pi, pi], fold to [-pi/2, pi/2], odd Taylor to x^9 (error under 4e-6). */
float gtc_spot_sin(float a)
{
    float x2;
    while (a > 3.14159274f) a -= 6.28318548f;
    while (a < -3.14159274f) a += 6.28318548f;
    if (a > 1.57079637f) a = 3.14159274f - a;
    else if (a < -1.57079637f) a = -3.14159274f - a;
    x2 = a * a;
    return a * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
}

static const float *mid(const gtc_runway_view *rw, int i)
{
    int n = (int)rw->cp_count;
    if (rw->loop) { i %= n; if (i < 0) i += n; }
    else if (i < 0) i = 0;
    else if (i >= n) i = n - 1;
    return rw->cp + (unsigned)i * GTC_CP_FLOATS + 3u;
}

static float vcoord(const gtc_runway_view *rw, int i) { return mid(rw, i)[6]; }

/* V from checkpoint i to i+1 (wrapping past the line on a closed lap). */
static float span(const gtc_runway_view *rw, int i)
{
    float d = vcoord(rw, i + 1) - vcoord(rw, i);
    if (rw->loop && d < 0.0f) d += rw->length;
    return d;
}

static int segments(const gtc_runway_view *rw) { return rw->loop ? (int)rw->cp_count : (int)rw->cp_count - 1; }

/* dP/dV at checkpoint i: central difference over V, one-sided at the ends of a point-to-point runway. */
static void slope(const gtc_runway_view *rw, int i, float m[3])
{
    int a = i - 1, b = i + 1, k;
    float dv;
    if (!rw->loop && a < 0) a = 0;
    if (!rw->loop && b > (int)rw->cp_count - 1) b = (int)rw->cp_count - 1;
    dv = (a < i ? span(rw, a) : 0.0f) + (b > i ? span(rw, i) : 0.0f);
    for (k = 0; k < 3; ++k) m[k] = dv > 0.0f ? (mid(rw, b)[k] - mid(rw, a)[k]) / dv : 0.0f;
}

/* Point and unit x/z direction of the checkpoint line at V. Returns 0 past the ends of a point-to-point runway. */
static int line_at(const gtc_runway_view *rw, float v, float p[3], float t[2])
{
    int i, n = segments(rw), k;
    float h = 0.0f, s = 0.0f, m0[3], m1[3], d[3], len;
    const float *p0, *p1;
    if (rw->loop) {
        while (v < 0.0f) v += rw->length;
        while (v >= rw->length) v -= rw->length;
    }
    for (i = 0; i < n; ++i) {
        float o = v - vcoord(rw, i);
        h = span(rw, i);
        if (rw->loop && o < 0.0f) o += rw->length;
        if (h > 0.0f && o >= 0.0f && o <= h) { s = o / h; break; }
    }
    if (i == n) return 0;
    p0 = mid(rw, i); p1 = mid(rw, i + 1);
    slope(rw, i, m0); slope(rw, i + 1, m1);
    for (k = 0; k < 3; ++k) {
        float s2 = s * s, s3 = s2 * s;
        p[k] = (2 * s3 - 3 * s2 + 1) * p0[k] + (s3 - 2 * s2 + s) * h * m0[k] + (-2 * s3 + 3 * s2) * p1[k] + (s3 - s2) * h * m1[k];
        d[k] = (6 * s2 - 6 * s) * p0[k] + (3 * s2 - 4 * s + 1) * h * m0[k] + (-6 * s2 + 6 * s) * p1[k] + (3 * s2 - 2 * s) * h * m1[k];
    }
    len = gtc_sqrt(d[0] * d[0] + d[2] * d[2]);
    if (len <= 0.0f) { d[0] = p1[0] - p0[0]; d[2] = p1[2] - p0[2]; len = gtc_sqrt(d[0] * d[0] + d[2] * d[2]); }
    if (len <= 0.0f) return 0;
    t[0] = d[0] / len; t[1] = d[2] / len;
    return 1;
}

/* V of the point of the checkpoint polyline nearest to `s` in 3D: picks the stretch of the lap (overpasses differ
 * in height), then project() moves it onto the curve itself. */
static float project_chords(const gtc_runway_view *rw, const gtc_spot *s)
{
    int i, n = segments(rw), k;
    float best = -1.0f, v = 0.0f;
    for (i = 0; i < n; ++i) {
        const float *a = mid(rw, i), *b = mid(rw, i + 1);
        float ab[3], ap[3], l2 = 0.0f, u = 0.0f, e = 0.0f;
        ab[0] = b[0] - a[0]; ab[1] = b[1] - a[1]; ab[2] = b[2] - a[2];
        ap[0] = s->x - a[0]; ap[1] = s->y - a[1]; ap[2] = s->z - a[2];
        for (k = 0; k < 3; ++k) { l2 += ab[k] * ab[k]; u += ap[k] * ab[k]; }
        u = l2 > 0.0f ? u / l2 : 0.0f;
        if (u < 0.0f) u = 0.0f;
        if (u > 1.0f) u = 1.0f;
        for (k = 0; k < 3; ++k) { float q = ap[k] - u * ab[k]; e += q * q; }
        if (best < 0.0f || e < best) {
            best = e; v = vcoord(rw, i) + u * span(rw, i);
            if (rw->loop && v >= rw->length) v -= rw->length;
        }
    }
    return v;
}

/* Foot of `s` on the curve: from the chord answer, three Newton steps along the curve's own direction. A spot 3 m off
 * a bend projects onto a chord tens of centimetres away from its foot on the curve, and the two columns err in
 * opposite directions, so the row spacing measured between them would carry both errors. */
static float project(const gtc_runway_view *rw, const gtc_spot *s)
{
    float v = project_chords(rw, s), p[3], t[2];
    int i;
    for (i = 0; i < 3; ++i) {
        float step;
        if (!line_at(rw, v, p, t)) break;
        step = (s->x - p[0]) * t[0] + (s->z - p[2]) * t[1];
        if (step > 30.0f) step = 30.0f;
        if (step < -30.0f) step = -30.0f;
        v += step;
        if (rw->loop) { if (v < 0.0f) v += rw->length; if (v >= rw->length) v -= rw->length; }
    }
    return v;
}

/* Triangles near a spot, so the footprint tests below do not walk a 60 000-triangle mesh each time. */
#define GTC_NEAR_M 16.0f
/* The index list is the caller's (gtc_runway_view.scratch): the controls PRX allocates it only on the 52 MiB partition
 * where the grid hook runs, so a 24 MiB boot does not carry its 2 KB (Car Options headroom, 21.10). Without one
 * every query walks the whole mesh. */
typedef struct { const gtc_runway_view *rw; unsigned count, all; uint16_t *idx; } gtc_near_tris;
static gtc_near_tris g_near;

static void near_tris(gtc_near_tris *nt, const gtc_runway_view *rw, float x, float z)
{
    unsigned i;
    nt->rw = rw; nt->count = 0; nt->all = 0; nt->idx = rw->scratch;
    if (!rw->vtx || !rw->tri) return;
    if (!nt->idx) { nt->all = 1; return; }
    for (i = 0; i < rw->tri_count; ++i) {
        const uint16_t *t = rw->tri + i * GTC_TRI_HALVES;
        const float *a, *b, *c;
        if (t[0] >= rw->vtx_count || t[1] >= rw->vtx_count || t[2] >= rw->vtx_count) continue;
        a = rw->vtx + t[0] * GTC_VTX_FLOATS; b = rw->vtx + t[1] * GTC_VTX_FLOATS; c = rw->vtx + t[2] * GTC_VTX_FLOATS;
        if ((a[0] < x - GTC_NEAR_M && b[0] < x - GTC_NEAR_M && c[0] < x - GTC_NEAR_M) ||
            (a[0] > x + GTC_NEAR_M && b[0] > x + GTC_NEAR_M && c[0] > x + GTC_NEAR_M) ||
            (a[2] < z - GTC_NEAR_M && b[2] < z - GTC_NEAR_M && c[2] < z - GTC_NEAR_M) ||
            (a[2] > z + GTC_NEAR_M && b[2] > z + GTC_NEAR_M && c[2] > z + GTC_NEAR_M)) continue;
        if (nt->count == GTC_SPOT_SCRATCH) { nt->all = 1; return; }   /* too dense here: walk the whole mesh */
        nt->idx[nt->count++] = (uint16_t)i;
    }
}

static int height_in(const gtc_near_tris *nt, float x, float z, float near, float limit, float *height)
{
    const gtc_runway_view *rw = nt->rw;
    unsigned i, n = nt->all ? rw->tri_count : nt->count;
    int found = 0;
    float best = 0.0f;
    if (!rw->vtx || !rw->tri) return 0;
    for (i = 0; i < n; ++i) {
        const uint16_t *t = rw->tri + (nt->all ? i : nt->idx[i]) * GTC_TRI_HALVES;
        const float *a, *b, *c;
        float den, l1, l2, l3, h;
        if (t[0] >= rw->vtx_count || t[1] >= rw->vtx_count || t[2] >= rw->vtx_count) continue;
        a = rw->vtx + t[0] * GTC_VTX_FLOATS; b = rw->vtx + t[1] * GTC_VTX_FLOATS; c = rw->vtx + t[2] * GTC_VTX_FLOATS;
        if ((x < a[0] && x < b[0] && x < c[0]) || (x > a[0] && x > b[0] && x > c[0]) ||
            (z < a[2] && z < b[2] && z < c[2]) || (z > a[2] && z > b[2] && z > c[2])) continue;
        den = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
        if (gtc_abs(den) < 1e-9f) continue;
        l1 = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / den;
        l2 = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / den;
        l3 = 1.0f - l1 - l2;
        if (l1 < -1e-5f || l2 < -1e-5f || l3 < -1e-5f) continue;
        h = l1 * a[1] + l2 * b[1] + l3 * c[1];
        if (gtc_abs(h - near) > limit) continue;
        if (!found || gtc_abs(h - near) < gtc_abs(best - near)) { best = h; found = 1; }
    }
    if (found) *height = best;
    return found;
}

int gtc_road_height(const gtc_runway_view *rw, float x, float z, float near, float limit, float *height)
{
    near_tris(&g_near, rw, x, z);
    return height_in(&g_near, x, z, near, limit, height);
}

/* The whole car on road: a 5 x 3 lattice over a 4.6 x 2.0 m footprint and over the same footprint grown by `margin`
 * on every side, each point with road between 6 m below and 3 m above the spot (the race lifts the car 3 m and drops
 * it onto what is under it). Road meshes end in jagged diagonal edges, so one lattice alone can straddle a notch. */
static int fits(const gtc_near_tris *nt, const gtc_spot *s, float margin)
{
    float f0 = gtc_spot_sin(s->yaw), f1 = gtc_spot_sin(s->yaw + 1.57079637f), h;
    int a, b, m;
    for (m = 0; m < 2; ++m) {
        float hl = GTC_SPOT_HALF_L + (m ? margin : 0.0f), hw = GTC_SPOT_HALF_W + (m ? margin : 0.0f);
        for (a = -2; a <= 2; ++a)
            for (b = -1; b <= 1; ++b) {
                float x = s->x + 0.5f * a * hl * f0 + b * hw * f1, z = s->z + 0.5f * a * hl * f1 - b * hw * f0;
                if (!height_in(nt, x, z, s->y - 1.5f, 4.5f, &h)) return 0;
            }
    }
    return 1;
}

/* Height of a spot at x/z: the road layer nearest `expect`, plus the listed spot's own height above its road. */
static void settle(const gtc_near_tris *nt, gtc_spot *s, float expect, float off)
{
    float h;
    s->y = height_in(nt, s->x, s->z, expect - off, GTC_SPOT_HEIGHT_M, &h) ? h + off : expect;
}

int gtc_spot_column(const gtc_runway_view *rw, const gtc_spot *listed, int n, int slot, int *last, int *ahead, int *rows)
{
    float v[GTC_SPOT_LISTED_MAX];
    int order[GTC_SPOT_LISTED_MAX], i, j, k;
    if (n < 4 || n > (int)GTC_SPOT_LISTED_MAX || slot < n) return 0;
    if (!rw->cp || rw->cp_count < 3) {
        *last = n - 2 + ((slot - n) & 1); *ahead = *last - 2; *rows = (slot - *last) / 2;
        return 1;
    }
    /* Distance of every listed spot ahead of spot 0 along the lap, in (-L/2, L/2]. */
    for (i = 0; i < n; ++i) {
        float d = project(rw, &listed[i]) - (i ? project(rw, &listed[0]) : 0.0f);
        if (i == 0) d = 0.0f;
        if (rw->loop) {
            if (d > 0.5f * rw->length) d -= rw->length;
            if (d <= -0.5f * rw->length) d += rw->length;
        }
        v[i] = d;
        /* insertion by distance, front first; equal distances keep index order */
        for (j = i; j > 0 && v[order[j - 1]] < d; --j) order[j] = order[j - 1];
        order[j] = i;
    }
    k = n - 2 + ((slot - n) & 1);
    *last = order[k]; *ahead = order[k - 2]; *rows = (slot - n) / 2 + 1;
    return 1;
}

int gtc_spot_behind(const gtc_runway_view *rw, const gtc_spot *last, const gtc_spot *ahead, int rows, gtc_spot *out)
{
    gtc_near_tris *const nt = &g_near;
    float va, vp, d, v, ca[3], ta[2], c[3], t[2], dx, dz, lat, lon, ye, off = 0.0f, h;
    gtc_spot s, best;
    if (!rw->cp || rw->cp_count < 3) return GTC_SPOT_NO_LINE;
    va = project(rw, last); vp = project(rw, ahead);
    d = vp - va;
    if (rw->loop) {
        if (d < -0.5f * rw->length) d += rw->length;
        if (d > 0.5f * rw->length) d -= rw->length;
    }
    if (d < GTC_SPOT_MIN_ROW || d > GTC_SPOT_MAX_ROW) return GTC_SPOT_SPACING;
    if (!line_at(rw, va, ca, ta)) return GTC_SPOT_END;
    dx = last->x - ca[0]; dz = last->z - ca[2];
    if (dx * dx + dz * dz > GTC_SPOT_FAR_M * GTC_SPOT_FAR_M) return GTC_SPOT_FAR;
    /* x/z basis at the listed spot: t along the lap, n = t turned a quarter (t.z, -t.x). */
    lat = dx * ta[1] - dz * ta[0];
    lon = dx * ta[0] + dz * ta[1];
    v = va - (float)rows * d;
    if (!rw->loop && v < vcoord(rw, 0)) return GTC_SPOT_END;
    if (!line_at(rw, v, c, t)) return GTC_SPOT_END;
    near_tris(nt, rw, last->x, last->z);
    if (height_in(nt, last->x, last->z, last->y, GTC_SPOT_HEIGHT_M, &h)) off = last->y - h;
    s.x = c[0] + lat * t[1] + lon * t[0];
    s.z = c[2] - lat * t[0] + lon * t[1];
    s.yaw = last->yaw + gtc_spot_atan2(ta[1] * t[0] - ta[0] * t[1], ta[0] * t[0] + ta[1] * t[1]);
    /* Keep the listed spot's height above its road; the road under the new spot is the layer nearest to the
     * height the checkpoint line predicts there (bridges, the figure-eight). */
    ye = last->y + (c[1] - ca[1]);
    near_tris(nt, rw, s.x, s.z);
    settle(nt, &s, ye, off);
    best = s;
    /* Where the road narrows or forks behind the listed grid, the column's offset can put a wheel off the mesh.
     * Then move the spot the least it takes: across the course by up to GTC_SPOT_SLIDE_M (towards the checkpoint
     * line first) and forward by up to GTC_SPOT_CREEP_M while a metre stays free to the car a row ahead, until the
     * car has GTC_SPOT_SLIDE_MARGIN of road around it. Never backwards: that is where the next row stands.
     * No fit at all: the plain spot, as placed along the course. */
    if (!fits(nt, &s, 0.0f)) {
        float creep_max = d - 2.0f * GTC_SPOT_HALF_L - 1.0f, cost;
        if (creep_max > GTC_SPOT_CREEP_M) creep_max = GTC_SPOT_CREEP_M;
        if (creep_max < 0.0f) creep_max = 0.0f;
        for (cost = 0.25f; cost <= GTC_SPOT_SLIDE_M + GTC_SPOT_CREEP_M + 0.01f; cost += 0.25f) {
            float fwd;
            for (fwd = 0.0f; fwd <= creep_max + 0.01f && fwd <= cost + 0.01f; fwd += 0.25f) {
                float across = cost - fwd;
                int side;
                if (across > GTC_SPOT_SLIDE_M + 0.01f) continue;
                for (side = 0; side < (across > 0.0f ? 2 : 1); ++side) {
                    float shift = across * ((lat > 0.0f) == (side == 0) ? -1.0f : 1.0f);
                    gtc_spot q = s;
                    q.x = s.x + shift * t[1] + fwd * t[0];
                    q.z = s.z - shift * t[0] + fwd * t[1];
                    settle(nt, &q, ye, off);
                    if (fits(nt, &q, GTC_SPOT_SLIDE_MARGIN)) { *out = q; return GTC_SPOT_SLID; }
                }
            }
        }
        *out = best;
        return GTC_SPOT_UNFIT;
    }
    *out = best;
    return GTC_SPOT_OK;
}
