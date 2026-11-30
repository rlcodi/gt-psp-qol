/* SPDX-License-Identifier: MIT
 * The ad-hoc race shares the scene's 288-byte race-state struct P (scene+0x130) with the other consoles: the host's
 * 0xE1454 hands P to 0xEB2C4, which copies exactly 0x120 bytes of it into the network mirror, and every guest copies
 * the mirror back into its own P (the same 0xE1454, other branch), the three per-car byte[4] arrays field by field from
 * mirror +0x50 / +0x54 / +0x58.
 *
 * The eight-car patch (scripts/grid8/scene_patches.py) moved those three arrays out of P, to P+0x120 / +0x128 / +0x130
 * (byte[8] each, P grows to 312 bytes), and pointed the guest's copy at the new places, but the host's 0x120-byte copy
 * still sends what is left at the old offsets: nothing, zeros. A guest on a 52 MiB console then reads slot -> car-state
 * map [0, 0, 0, 0] (P+0x128, read by the car registration 0xD9144 at 0xD93A8): every slot points at the guest's own
 * car state, so the cars are registered against the wrong owners, the guest's own car ends in control mode 4 (nobody's)
 * and the input provider is never asked for it. The host's car keeps working because the host never reads the mirror.
 *
 * The mirror is the stock wire format and a race has at most four cars online, so the host puts the arrays back where
 * the stock format has them: the first four entries of each moved array, in a copy of P handed to 0xEB2C4 instead of
 * P itself. The host's P is not touched; a stock (24 MiB) guest gets exactly what a stock host sends. */
#ifndef GTC_NET_MIRROR_H
#define GTC_NET_MIRROR_H
#include <stdint.h>

#define GTC_NET_P_BYTES       0x120u   /* what 0xEB2C4 copies (stock P size) */
#define GTC_NET_P_ARRAY_OLD   0x50u    /* stock P+0x50 / +0x54 / +0x58, byte[4] each */
#define GTC_NET_P_ARRAY_NEW   0x120u   /* moved P+0x120 / +0x128 / +0x130, byte[8] each */

/* image[0x120] = the stock-format view of a moved P (at least 0x138 readable bytes). */
static inline void gtc_net_p_image(uint8_t *image, const uint8_t *p)
{
    unsigned i, k;
    for (i = 0; i < GTC_NET_P_BYTES; ++i) image[i] = p[i];
    for (k = 0; k < 3; ++k)
        for (i = 0; i < 4; ++i) image[GTC_NET_P_ARRAY_OLD + 4u * k + i] = p[GTC_NET_P_ARRAY_NEW + 8u * k + i];
}
#endif
