/* laser.h -- copper laser beams for SuperType (RASTERBARS and COPPERLETTERS), see laser.c */
#ifndef LASER_H
#define LASER_H

#define LASER_C 24                    /* ramp centre: one beam spans 2 * LASER_C + 1 lines */
#define LASER_WORDS (2 * LASER_C + 1)

/* One beam's ramp, 0x00RRGGBB per line from its centre: dim halo, saturated core, white centre
   (Up Rough cbd_fill_ramp8). glow_w / core_w half-widths in lines, bright of 256, glow_amp and white_amp of 255,
   shape 0 = straight halo .. 255 = full bloom. */
void laserRamp(ULONG *ramp, WORD hr, WORD hg, WORD hb, WORD glow_w, WORD core_w, WORD bright, WORD glow_amp,
               WORD white_amp, WORD shape);
WORD laserExtent(WORD glow_w, WORD core_w);   /* lit half-extent; past it the ramp is exactly 0 */
WORD laserPhaseStep(WORD rate, WORD speed);   /* wave phase per frame (cbd_wave_phase_step), 0 = defaults */
WORD laserFadeShift(WORD decay);              /* decay 0..32 to afterglow shift (claser_decay_to_fadeshift) */
void laserFade(UBYTE *field, WORD n, WORD shift);   /* proportional afterglow: v -= v >> shift */
/* add a ramp into three per-line 8-bit fields at centre line c, saturating, so overlapping beams go white */
void laserAdd(UBYTE *r, UBYTE *g, UBYTE *b, WORD n, const ULONG *ramp, WORD c);
/* 12-bit OCS colour: bg (0x00RRGGBB) plus a / 256 of the beam light, clamped per gun */
UWORD laserOver(ULONG bg, UBYTE r, UBYTE g, UBYTE b, WORD a);

/* COPPERLETTERS' OR-bar beam, 12 bits per line (R 8-11, G 4-7, B 0-3), Up Rough copperbars.h cb_fill_ramp_laser:
   a wide dim glow, a thin bright core, a white-hot centre line; hue hr/hg/hb 0..15, *_bright 0..256 */
#define LASER_OR_WORDS 61             /* lines per ramp, as Up Rough copperbars.h CB_OR_RAMP_WORDS */
void laserOrRamp(UWORD *ramp, WORD hr, WORD hg, WORD hb, WORD core_bright, WORD glow_bright, WORD glow_w,
                 WORD white_bright);

#endif
