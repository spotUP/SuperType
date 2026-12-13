/* rbtest.c -- host test for rasterbars.c (sine table, beam paths against the draft) and laser.c (Up Rough ramp, fade) */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef short WORD; typedef unsigned short UWORD; typedef long LONG; typedef unsigned long ULONG; typedef unsigned char UBYTE;
#define LASER_HOST
#include "../rasterbars.c"
#include "../laser.c"

int main(void)
{
    LONG f;
    WORD i, k, swing;
    double worst = 0;
    for (i = 0; i <= 64; i++) assert(Q[i] == (WORD)floor(1024.0 * sin(i * M_PI / 128) + 0.5));
    for (i = 0; i < 256; i++) {   /* full wave from the quarter */
        LONG want = (LONG)floor(1024.0 * sin(i * M_PI / 128) + 0.5), got = sin10((UWORD)i);
        assert(got - want <= 1 && want - got <= 1);
    }
    /* draft: mid + swing * sin(f * 0.031 + k * 2.09); our phase is 81/64 units of 256 per frame, k a third turn */
    for (swing = 0; swing <= 252; swing += 6)
        for (k = 0; k < 3; k++)
            for (f = 0; f < 4000; f++) {
                double want = 128 + swing * sin(f * 81.0 / 64 * 2 * M_PI / 256 + k * 2 * M_PI / 3);
                WORD got = rbCentre((UWORD)(f * 81), k, 128, swing);
                double e = fabs(got - want);
                if (e > worst) worst = e;
                assert(got >= 128 - swing && got <= 128 + swing);   /* never leaves the swing */
            }
    assert(worst <= 1.5);   /* rounding plus the table steps between the interpolated points */
    assert(fabs(81.0 / 64 * 2 * M_PI / 256 - 0.031) < 0.031 * 0.003);   /* step = draft's 0.031 rad */
    assert(fabs(2 * M_PI / 3 - 2.09) < 2.09 * 0.003);                    /* k offset = draft's 2.09 rad */
    for (f = 65530; f < 65536; f++)   /* the frame counter wraps without a jump: at most 120 * 0.031 = 3.7 lines a frame, as everywhere */
        for (k = 0; k < 3; k++) assert(abs(rbCentre((UWORD)(f * 81), k, 128, 120) - rbCentre((UWORD)((f + 1) * 81), k, 128, 120)) <= 4);
    {   /* W248: the bars run on black. At full level a grey Workbench paper is black between the beams, at 0 it is itself */
        WORD ink = -1, paper = 1;
        assert(rbGround(0xaaaaaa, 0) == 0xaaaaaa && rbGround(0xaaaaaa, 256) == 0 && rbGround(0xffffff, 128) == 0x7f7f7f);
        assert(laserOver(rbGround(0xaaaaaa, 256), 0, 0, 0, 256) == 0x000);
        /* white on black set by escape (2.x: ink 2, paper 1), window just cleared: no ink measured, the measured paper stays */
        rbPens(&ink, &paper, 2, 1, 4); assert(ink == 2 && paper == 1);
        ink = 15; paper = -1; rbPens(&ink, &paper, 1, 0, 16); assert(ink == 15 && paper == 0);
        ink = 3; paper = 2; rbPens(&ink, &paper, 1, 0, 4); assert(ink == 3 && paper == 2);
    }
    {   /* laser ramp: oracle = Up Rough cbd_fill_ramp8 with plain divides (its 161 words cut to our extent) */
        static ULONG ramp[LASER_WORDS];
        WORD gw, cw, sh, ga, d;
        assert(laserPhaseStep(0, 0) == 24 && laserPhaseStep(81, 128) == 81 && laserPhaseStep(24, 256) == 48);
        assert(laserFadeShift(0) == 0 && laserFadeShift(1) == 7 && laserFadeShift(16) == 4 && laserFadeShift(32) == 1);
        for (gw = 1; gw <= LASER_C; gw += 1) for (cw = 1; cw <= 8; cw++) for (sh = 0; sh <= 255; sh += 85)
            for (ga = 40; ga <= 255; ga += 31) {
                int dmax = laserExtent(gw, cw), g = gw < cw ? cw : gw;
                laserRamp(ramp, 255, 120, 30, gw, cw, 256, ga, 255, sh);
                for (d = 0; d <= LASER_C; d++) {
                    int lin = d < g ? ga * (g - d) / g : 0, glow = lin, core = d < cw ? 255 * (cw - d) / cw : 0, env, wh, c[3], j;
                    int hc[3] = { 255, 120, 30 };
                    ULONG want = 0;
                    if (sh > 0 && lin > 0) glow = lin - (lin - lin * lin / ga) * sh / 255;
                    env = glow + core; wh = d == 0 ? 255 : d == 1 ? 136 : d == 2 ? 34 : 0;
                    for (j = 0; j < 3; j++) { c[j] = hc[j] * env / 255 + wh; if (c[j] > 255) c[j] = 255; }
                    if (d <= dmax) want = ((ULONG)c[0] << 16) | ((ULONG)c[1] << 8) | (ULONG)c[2];
                    assert(ramp[LASER_C + d] == want && ramp[LASER_C - d] == want);
                }
            }
    }
    {   /* fade reaches 0; add saturates to white; colour 4 is 12 bits */
        UBYTE r[4] = { 255, 15, 1, 0 }, g[4] = { 0 }, b[4] = { 0 };
        static ULONG white[LASER_WORDS];
        WORD n;
        for (n = 0; n < 200; n++) laserFade(r, 4, 4);
        assert(!r[0] && !r[1] && !r[2] && !r[3]);
        white[LASER_C] = 0xc0c0c0;
        laserAdd(r, g, b, 4, white, 1); laserAdd(r, g, b, 4, white, 1);
        assert(r[1] == 255 && g[1] == 255 && b[1] == 255 && !r[0] && !r[2]);
        assert(laserOver(0x102030, 255, 0, 0, 256) == 0xf00 && laserOver(0x102030, 255, 0, 0, 0) == 0x123);
        /* bars keep their colour on the grey Workbench: a full red beam is red, a half one red-tinted grey */
        assert(laserOver(0xaaaaaa, 255, 0, 0, 256) == 0xf00 && laserOver(0xaaaaaa, 128, 0, 0, 256) == 0xd55);
        assert(laserOver(0, 128, 0, 0, 256) == 0x800 && laserOver(0xaaaaaa, 255, 255, 255, 256) == 0xfff);
        assert(rbLight(0xaaa) && rbLight(0xfff) && rbLight(0x0f0) && !rbLight(0) && !rbLight(0xf00) && !rbLight(0x00f) && !rbLight(0x05a));
    }
    {   /* washout: 183 rows, 150 frames to steady state, on grey AAA and black; no row may turn white unless the
           beam field itself is white, and the text pen (rbLight of the row at full level) never matches its row */
        static ULONG ramp[3][LASER_WORDS];
        static UBYTE r[183], g[183], b[183];
        static const ULONG bgs[2] = { 0xaaaaaa, 0 };
        WORD rows = 183, mid = rows >> 1, swing = mid - 4, sh = laserFadeShift(16), i, k, j, fr;
        for (i = 0; i < 3; i++) laserRamp(ramp[i], i == 0 ? 255 : 0, i == 1 ? 255 : 0, i == 2 ? 255 : 0, 12, 3, 256, 102, 255, 160);
        for (j = 0; j < 2; j++) {
            UWORD f = 0, pen; int white = 0, beamWhite = 0, same = 0, minC = 999;
            memset(r, 0, sizeof r); memset(g, 0, sizeof g); memset(b, 0, sizeof b);
            for (fr = 0; fr < 150; fr++) {
                f = (UWORD)(f + laserPhaseStep(81, 128));
                laserFade(r, rows, sh); laserFade(g, rows, sh); laserFade(b, rows, sh);
                for (k = 0; k < 3; k++) laserAdd(r, g, b, rows, ramp[k], rbCentre(f, k, mid, swing));
            }
            for (i = 0; i < rows; i++) {
                UWORD o = laserOver(bgs[j], r[i], g[i], b[i], 256);
                pen = rbLight(o) ? 0 : 0xfff;   /* the row's pen at full level: mix(fg, black or white, 256) */
                int lo = ((o >> 8) * 77 + ((o >> 4) & 15) * 150 + (o & 15) * 29) * 17 >> 8;
                int lp = ((pen >> 8) * 77 + ((pen >> 4) & 15) * 150 + (pen & 15) * 29) * 17 >> 8;
                int c = lo > lp ? lo - lp : lp - lo;
                if (o == 0xfff) white++;
                if ((r[i] & g[i] & b[i]) >= 0xf0) beamWhite++;
                if (o == pen) same++;
                if (c < minC) minC = c;
            }
            printf("washout bg %06lx: %d of %d rows FFF (beam field white on %d), pen equals its row %d times, min luma gap %d of 255\n",
                   bgs[j], white, rows, beamWhite, same, minC);
            assert(white <= beamWhite && !same);
        }
    }
    printf("rbtest: OK (sine table, 3 bar paths x 43 swings x 4000 frames, worst %.2f lines off the draft, wrap; laser ramp bit-identical to the Up Rough oracle, fade, add, 12-bit)\n", worst);
    return 0;
}
