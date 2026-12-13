/* BORDER=ON|OFF: the UP-Term (vtcon) window's border while SuperType runs. Sent as vtcon's own /border slash
   command (ACTION_VTCON_COMMAND, vtcon handler/upcmd.h, as C:UPTerm sends it); the window's state before is put
   back at the end. Plain C, no Amiga headers: make bdtest checks it on the host. */
#ifndef BORDER_H
#define BORDER_H

/* 1 for ON, 0 for OFF (any case), -1 for anything else */
static int bdWant(const char *s)
{
    if (!s || (s[0] | 32) != 'o') return -1;
    if ((s[1] | 32) == 'n' && !s[2]) return 1;
    if ((s[1] | 32) == 'f' && (s[2] | 32) == 'f' && !s[3]) return 0;
    return -1;
}

/* the slash line that sets the border: on = 1 */
static const char *bdLine(int on) { return on ? "/border on" : "/border off"; }

/* the window has a border now (borderless = its WFLG_BORDERLESS bit): a command only when it differs */
static int bdNeed(int want, int borderless) { return want >= 0 && want != !borderless; }

#endif
