/* srtest.c -- host test for the SHOWREEL switch wiring in supertype.c: the ReadArgs template, the usage line, the
   A_ enum and the 1.3 oldArgs keyword/slot tables name the same switches in the same order, SHOWREEL last */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char src[1 << 17];

/* the text between the first "from" after "key" and the next "to" */
static char *span(const char *key, const char *from, const char *to, char *buf, size_t n)
{
    char *a = strstr(src, key), *b;
    assert(a && (a = strstr(a, from)));
    a += strlen(from);
    assert((b = strstr(a, to)) && (size_t)(b - a) < n);
    memcpy(buf, a, b - a); buf[b - a] = 0;
    return buf;
}

/* comma list to keyword names: "FROM/M" -> FROM, "COLOUR=COLOR/K" -> COLOUR, "\"TO\"" -> TO, "A_TO" -> A_TO */
static int names(char *s, char out[][24], int max)
{
    int n = 0;
    char *t;
    for (t = strtok(s, ","); t; t = strtok(NULL, ",")) {
        size_t k;
        while (*t == ' ' || *t == '"') t++;
        k = strcspn(t, "/=\" ");
        assert(n < max && k < 24);
        memcpy(out[n], t, k); out[n][k] = 0; n++;
    }
    return n;
}

int main(void)
{
    char b[4][2048], tm[64][24], us[64][24], en[64][24], kw[64][24], sl[64][24];
    int nt, nu, ne, nk, ns, i, j;
    FILE *f = fopen("supertype.c", "r");
    assert(f);
    src[fread(src, 1, sizeof(src) - 1, f)] = 0;
    fclose(f);
    nt = names(span("tmpl[] =", "\"", "\";", b[0], sizeof(b[0])), tm, 64);
    nu = names(span("usage[] =", "\"SuperType ", "\\n\";", b[1], sizeof(b[1])), us, 64);
    ne = names(span("enum { A_FROM", "enum { ", ", A_N };", b[2], sizeof(b[2])), en, 64);
    nk = names(span("kw[] = {", "{ ", " };", b[3], sizeof(b[3])), kw, 64);
    ns = names(span("slot[] = {", "{ ", " };", b[0], sizeof(b[0])), sl, 64);
    assert(nt == nu && nt == ne && nk == ns && nk == nt);   /* oldArgs has COLOR for COLOUR, no FROM */
    for (i = 0; i < nt; i++) assert(!strcmp(tm[i], us[i]));
    assert(!strcmp(tm[nt - 1], "KEEP") && !strcmp(en[ne - 1], "A_KEEP"));   /* the newest switch is last */
    for (i = 0; i < nk; i++) {   /* every 1.3 keyword fills the slot of its template word */
        for (j = 0; j < ne && strcmp(en[j], sl[i]); j++) ;
        assert(j < ne);
        assert(!strcmp(kw[i], tm[j]) || (!strcmp(kw[i], "COLOR") && !strcmp(tm[j], "COLOUR")));
    }
    assert(!strcmp(kw[nk - 1], "KEEP") && !strcmp(sl[ns - 1], "A_KEEP"));
    printf("srtest: %d switches, template, usage, enum and oldArgs agree\n", nt);
    return 0;
}
