/* ovgeo.h -- overlay geometry, shared by overlay.c and copied unchanged into UP-Term vtcon/copper/ (copper colours):
 * which screens have a fetch slot for one more plane (ovFits), the screen's register values from its display lists
 * (ovgSysreg, ovgHwreg, ovgHwbplcon0, ovgHwfmode, from probe P1 common_fn.h) and the band plane's byte offset from a
 * bitmap row start (ovgOffx). No copper list writing here: that stays in overlay.c.
 * ovFits is plain C (host tests); the display-list readers need the Amiga headers: define OVGEO_HW before including,
 * after exec, graphics/gfxbase.h, graphics/view.h, graphics/copper.h and proto/graphics.h.
 */
#ifndef OVGEO_H
#define OVGEO_H

/* 1 = a screen of depth d (1..4) in these ViewPort modes has a fetch slot for one more plane at this FMODE: per 16
   pixels a 1x fetch has 4 slots in hires, 2 in superhires, 6 usable in lores (OCS); 2x and 4x fetch double and
   quadruple them (AGA). A hires depth-4 Workbench needs AGA 2x fetch or more. Depth 4 keeps colours 16..31 in the
   OCS registers. */
static WORD ovFits(WORD d, UWORD modes, UWORD fmode)
{
    WORD slots = (modes & 0x0020) ? 2 : (modes & 0x8000) ? 4 : 6;   /* SUPERHIRES, HIRES */
    WORD f = fmode & 3;
    slots *= f == 3 ? 4 : f ? 2 : 1;
    return (WORD)(d >= 1 && d <= 4 && d + 1 <= slots && d + 1 <= 8);
}

/* interlace: a field's plane pointer may start on bitmap row 1 (the intermediate list's first one does, V39 AGA
   rig 33), so the offset from Planes[0] is a row too much; the fetch's byte column is what is left without that row.
   Without this ovgOffx refused every interlace screen and SCANNER fell back to the 4-pixel copper band (W195) */
static LONG ovgFold(LONG offx, LONG bpr, WORD lace) { return lace && offx >= (bpr >> 1) ? offx - bpr : offx; }

#ifdef OVGEO_HW
/* the screen's own value of a custom register (offset), from its intermediate display list (P1 sysreg).
   OpCode carries field flags in its high bits on interlace (CPR_NT_LOF, CPR_NT_SHF): masked off, or no move matched there */
static LONG ovgSysreg(struct ViewPort *vp, UWORD reg)
{
    struct CopList *cl; WORD i;
    for (cl = vp->DspIns; cl; cl = cl->Next)
        for (i = 0; i < cl->Count; i++)
            if ((cl->CopIns[i].OpCode & 3) == COPPER_MOVE && (cl->CopIns[i].DESTADDR & 0x1fe) == reg)
                return cl->CopIns[i].DESTDATA;
    return -1;
}

/* bit 0 of an instruction's first word set = WAIT/SKIP, skipped: 1.3's list starts with a wait 0x??01,0xfffe that
   read as BPLCON0 = 0xfffe, so ovStart refused and SCANNER/RASTERBARS took the copper fallback (rig 34) */
/* BPLCON0 with plane bits as loaded: on OCS the DspIns copy holds only 0x200, MrgCop adds mode and depth (P1) */
static LONG ovgHwbplcon0(void)
{
    UWORD *c = GfxBase->ActiView->LOFCprList->start; WORD i, n = GfxBase->ActiView->LOFCprList->MaxCount;
    for (i = 0; i < n && c[2 * i] != 0xffff; i++)
        if (!(c[2 * i] & 1) && (c[2 * i] & 0x1fe) == 0x100 && (c[2 * i + 1] & 0x7000)) return c[2 * i + 1];
    return -1;
}

/* a register as loaded in the hardware list, -1 none */
static LONG ovgHwreg(UWORD reg)
{
    UWORD *c = GfxBase->ActiView->LOFCprList->start; WORD i, n = GfxBase->ActiView->LOFCprList->MaxCount;
    for (i = 0; i < n && c[2 * i] != 0xffff; i++)
        if (!(c[2 * i] & 1) && (c[2 * i] & 0x1fe) == reg) return c[2 * i + 1];
    return -1;
}

/* FMODE as loaded: V39 MrgCop puts it in the hardware list on AGA; none found = 1x fetch (OCS, ECS, or not set) */
static UWORD ovgHwfmode(void) { LONG f = ovgHwreg(0x1fc); return (UWORD)(f < 0 ? 0 : f); }

/* the band plane pointer is a row start + *offx (the fetch's first byte column), from the screen's plane 0 pointer;
   0 = no plane pointer in the list or the offset is a whole row or more (no band plane) */
static WORD ovgOffx(struct ViewPort *vp, struct BitMap *bm, LONG *offx)
{
    LONG hi, lo;
    if ((hi = ovgSysreg(vp, 0xe0)) < 0 || (lo = ovgSysreg(vp, 0xe2)) < 0) return 0;
    *offx = ovgFold(((hi << 16) | (lo & 0xffff)) - (LONG)bm->Planes[0] - (LONG)vp->RasInfo->RyOffset * bm->BytesPerRow,
                    bm->BytesPerRow, (WORD)((vp->Modes & LACE) != 0));
    /* V39+ hires fetches one word early: the plane pointer sits before Planes[0], so pad the buffer by that much */
    return (WORD)(*offx > -bm->BytesPerRow && *offx < bm->BytesPerRow);
}
#endif

#endif
