/* laser.c -- copper laser beams, ported from the Up Rough demo system (src/engine/):
 *   copperbars_ramp.h   cbd_fill_ramp8, cbd_ramp_extent, CBD_HALO_CLAMP, cbd_div255, cbd_halo_falloff
 *   copperbars_wave.h   cbd_wave_phase_step
 *   copperlaser_decay.h claser_decay_to_fadeshift and the blur_channel kernel's proportional fade
 *   copperbars.h        cb_fill_ramp_laser (laserOrRamp, COPPERLETTERS), and Model/Thamoz "OR-bars": colour
 *                       bars combined per scanline so overlaps go white.
 * Origin credit, kept from copperbars.h: Model/Thamoz OR-bars (amiga/vendor/model/copperbars/).
 *
 * Differences from the source, all for a 68000 with no startup code (vbcc would call __divs/__divu):
 *  - the ramp is LASER_WORDS long, not 161: a console window is a few hundred lines;
 *  - the setup divides (glow_amp / glow_w, 255 / core_w) and the bloom's lin * lin / glow_amp use udiv() below,
 *    a shift-subtract on 16 bits; the bloom is the exact floor quotient, which the source's recip24 form equals;
 *  - beams combine by saturating add (the dither laser's additive light) rather than a bitwise OR of 4-bit guns.
 * shortcut: the fog laser's vertical blur is left out (only the proportional fade); add it if the afterglow bands.
 */
#ifndef LASER_HOST
#include <exec/types.h>
#endif
#include "laser.h"

static UWORD udiv(UWORD n, UWORD d, UWORD *rem)   /* n / d, d > 0 */
{
    UWORD q = 0, r = 0;
    WORD i;
    for (i = 15; i >= 0; i--) {
        r = (UWORD)((r << 1) | ((n >> i) & 1));
        if (r >= d) { r = (UWORD)(r - d); q |= (UWORD)(1u << i); }
    }
    if (rem) *rem = r;
    return q;
}

static WORD div255(ULONG v) { return (WORD)((v + (v >> 8) + (v >> 16) + 1) >> 8); }   /* v / 255, v <= 130050 */

WORD laserExtent(WORD glow_w, WORD core_w)
{
    WORD d;
    if (glow_w < 1) glow_w = 1; if (glow_w > LASER_C) glow_w = LASER_C;
    if (core_w < 1) core_w = 1; if (core_w > LASER_C) core_w = LASER_C;
    if (glow_w < core_w) glow_w = core_w;   /* the halo is never narrower than the core */
    d = glow_w;
    if (d < 3) d = 3;                       /* the 3 white centre rows are never dark */
    if (d > LASER_C) d = LASER_C;
    return d;
}

void laserRamp(ULONG *ramp, WORD hr, WORD hg, WORD hb, WORD glow_w, WORD core_w, WORD bright, WORD glow_amp,
               WORD white_amp, WORD shape)
{
    UWORD g_sq, g_sr, c_sq, c_sr;
    WORD g_q, g_rem = 0, c_q = 255, c_rem = 0, d, dmax;
    if (glow_w < 1) glow_w = 1; if (glow_w > LASER_C) glow_w = LASER_C;
    if (core_w < 1) core_w = 1; if (core_w > LASER_C) core_w = LASER_C;
    if (glow_w < core_w) glow_w = core_w;
    if (glow_amp < 1) glow_amp = 1;
    if (shape > 255) shape = 255;
    /* Bresenham falloffs: K * (W - d) == q * W + rem, so q is the truncating divide's quotient at one divide */
    g_q = glow_amp; g_sq = udiv((UWORD)glow_amp, (UWORD)glow_w, &g_sr);
    c_sq = udiv(255, (UWORD)core_w, &c_sr);
    dmax = laserExtent(glow_w, core_w);
    for (d = dmax + 1; d <= LASER_C; d++) ramp[LASER_C - d] = ramp[LASER_C + d] = 0;
    for (d = 0; d <= dmax; d++) {
        WORD lin = d < glow_w ? g_q : 0, glow = lin, core = d < core_w ? c_q : 0, r, g, b;
        WORD wb = d == 0 ? 255 : d == 1 ? 136 : d == 2 ? 34 : 0, white = div255((ULONG)(UWORD)wb * (UWORD)white_amp);
        UWORD env;
        ULONG v;
        if (shape > 0 && lin > 0) {   /* bloom: lin + (lin * lin / glow_amp - lin) * shape / 255 */
            WORD quad = (WORD)udiv((UWORD)((UWORD)lin * (UWORD)lin), (UWORD)glow_amp, 0);
            glow = (WORD)(lin - div255((ULONG)(UWORD)(lin - quad) * (UWORD)shape));
        }
        env = (UWORD)(glow + core);   /* the core oversaturates */
        if ((r = (WORD)(div255((ULONG)(UWORD)hr * env) + white)) > 255) r = 255;
        if ((g = (WORD)(div255((ULONG)(UWORD)hg * env) + white)) > 255) g = 255;
        if ((b = (WORD)(div255((ULONG)(UWORD)hb * env) + white)) > 255) b = 255;
        r = (WORD)(((ULONG)(UWORD)r * (UWORD)bright) >> 8);
        g = (WORD)(((ULONG)(UWORD)g * (UWORD)bright) >> 8);
        b = (WORD)(((ULONG)(UWORD)b * (UWORD)bright) >> 8);
        v = ((ULONG)r << 16) | ((ULONG)g << 8) | (ULONG)b;
        ramp[LASER_C - d] = ramp[LASER_C + d] = v;
        g_q = (WORD)(g_q - g_sq); g_rem = (WORD)(g_rem - g_sr); if (g_rem < 0) { g_rem += glow_w; g_q--; }
        c_q = (WORD)(c_q - c_sq); c_rem = (WORD)(c_rem - c_sr); if (c_rem < 0) { c_rem += core_w; c_q--; }
    }
}

WORD laserPhaseStep(WORD rate, WORD speed)
{
    WORD r = rate ? rate : 24, s = speed ? speed : 128;
    return (WORD)(((LONG)r * s) >> 7);   /* r * s / 128; both positive */
}

WORD laserFadeShift(WORD decay)
{
    WORD s;
    if (decay <= 0) return 0;
    s = (WORD)(8 - ((decay + 3) >> 2));   /* decay 1 -> 7, 8 -> 6, 16 -> 4, 24 -> 2, 28 -> 1 */
    if (s < 1) s = 1;
    if (s > 7) s = 7;
    return s;
}

void laserFade(UBYTE *field, WORD n, WORD shift)
{
    WORD i;
    if (shift <= 0) return;
    for (i = 0; i < n; i++) {   /* the source's dst -= dst >> shift, plus 1 so tails under 2^shift reach 0 */
        UBYTE v = field[i], d = (UBYTE)(v >> shift);
        field[i] = (UBYTE)(v - (d ? d : v ? 1 : 0));
    }
}

void laserAdd(UBYTE *r, UBYTE *g, UBYTE *b, WORD n, const ULONG *ramp, WORD c)
{
    WORD d, y;
    for (d = -LASER_C; d <= LASER_C; d++) {
        ULONG v = ramp[LASER_C + d];
        UWORD t;
        if (!v || (y = (WORD)(c + d)) < 0 || y >= n) continue;
        t = (UWORD)(r[y] + ((v >> 16) & 255)); r[y] = (UBYTE)(t > 255 ? 255 : t);
        t = (UWORD)(g[y] + ((v >> 8) & 255));  g[y] = (UBYTE)(t > 255 ? 255 : t);
        t = (UWORD)(b[y] + (v & 255));         b[y] = (UBYTE)(t > 255 ? 255 : t);
    }
}

/* the beam colour over bg by its own strength k (brightest gun): bg * (256 - k) + beam, so a full beam shows its
   own colour on any background instead of adding up to white on a light one (grey Workbench) */
UWORD laserOver(ULONG bg, UBYTE r, UBYTE g, UBYTE b, WORD a)
{
    UWORD lr = (UWORD)(((UWORD)r * (UWORD)a) >> 8), lg = (UWORD)(((UWORD)g * (UWORD)a) >> 8);
    UWORD lb = (UWORD)(((UWORD)b * (UWORD)a) >> 8), k = lr > lg ? lr : lg, cr, cg, cb;
    if (lb > k) k = lb;
    k = (UWORD)(256 - k);
    cr = (UWORD)(lr + ((((bg >> 16) & 255) * k) >> 8));
    cg = (UWORD)(lg + ((((bg >> 8) & 255) * k) >> 8));
    cb = (UWORD)(lb + (((bg & 255) * k) >> 8));
    if (cr > 255) cr = 255; if (cg > 255) cg = 255; if (cb > 255) cb = 255;
    return (UWORD)(((cr & 0xf0) << 4) | (cg & 0xf0) | (cb >> 4));
}

/* cb_fill_ramp_laser unchanged but for the divides (udiv: the same floor quotient, operands non-negative) */
void laserOrRamp(UWORD *ramp, WORD hr, WORD hg, WORD hb, WORD core_bright, WORD glow_bright, WORD glow_w,
                 WORD white_bright)
{
    const WORD c = LASER_OR_WORDS / 2;
    WORD i, d, glow, core, white, env, r, g, b;
    if (glow_w < 1) glow_w = 1;
    if (glow_w > c) glow_w = c;
    for (i = 0; i < LASER_OR_WORDS; i++) {
        d = i - c; if (d < 0) d = -d;
        glow = (d < glow_w) ? (WORD)udiv((UWORD)(6 * (glow_w - d)), (UWORD)glow_w, 0) : 0;
        core = (d <= 5) ? (WORD)udiv((UWORD)(15 * (5 - d)), 5, 0) : 0;
        white = (d == 0) ? 15 : (d == 1) ? 8 : (d == 2) ? 2 : 0;
        glow = (glow * glow_bright) >> 8;
        core = (core * core_bright) >> 8;
        white = (white * white_bright) >> 8;
        env = glow + core;
        r = (WORD)udiv((UWORD)(hr * env), 15, 0) + white; if (r > 15) r = 15;
        g = (WORD)udiv((UWORD)(hg * env), 15, 0) + white; if (g > 15) g = 15;
        b = (WORD)udiv((UWORD)(hb * env), 15, 0) + white; if (b > 15) b = 15;
        ramp[i] = (UWORD)((r << 8) | (g << 4) | b);
    }
}
