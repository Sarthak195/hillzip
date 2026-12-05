/* fse.c: FSE table construction shared by the sequences encoder and decoder. */
#include "hf.h"
#include "fse.h"

static inline int highbit(uint32_t v) { return 31 - __builtin_clz(v); }

static void spread(const uint16_t *norm, int alpha, int tlog, uint8_t *tsym) {
    uint32_t L = 1u << tlog, mask = L - 1, step = (L >> 1) + (L >> 3) + 3, pos = 0;
    for (int s = 0; s < alpha; s++)
        for (int i = 0; i < norm[s]; i++) { tsym[pos] = (uint8_t)s; pos = (pos + step) & mask; }
}

void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int map, fd_t *dt) {
    uint8_t tsym[1 << FSE_MAXLOG];
    uint16_t next[FSE_MAXALPHA];
    uint32_t L = 1u << tlog;
    spread(norm, alpha, tlog, tsym);
    for (int s = 0; s < alpha; s++) next[s] = norm[s];
    for (uint32_t u = 0; u < L; u++) {
        uint32_t s = tsym[u], n = next[s]++;
        int nb = tlog - highbit(n);
        if (map == 2) { dt[u].vbase = s; dt[u].xbits = 0; }
        else if (map == 1) { dt[u].vbase = of_base(s); dt[u].xbits = (uint8_t)of_xbits(s); }
        else { dt[u].vbase = vcode_base(s); dt[u].xbits = (uint8_t)vcode_xbits(s); }
        dt[u].nb = (uint8_t)nb; dt[u].nstate = (uint16_t)((n << nb) - L);
    }
}

void fse_build_ct(const uint16_t *norm, int alpha, int tlog, fct_t *ct) {
    uint8_t tsym[1 << FSE_MAXLOG];
    uint32_t cumul[FSE_MAXALPHA], L = 1u << tlog, cum = 0;
    int32_t total = 0;
    spread(norm, alpha, tlog, tsym);
    for (int s = 0; s < alpha; s++) { cumul[s] = cum; cum += norm[s]; }
    for (uint32_t u = 0; u < L; u++) ct->st[cumul[tsym[u]]++] = (uint16_t)(L + u);
    for (int s = 0; s < alpha; s++) {
        if (norm[s] == 0) { ct->dnb[s] = 0; ct->dfs[s] = 0; }
        else if (norm[s] == 1) { ct->dnb[s] = (int32_t)(((uint32_t)tlog << 16) - L); ct->dfs[s] = total - 1; total++; }
        else {
            uint32_t mb = (uint32_t)(tlog - highbit(norm[s] - 1u)), msp = (uint32_t)norm[s] << mb;
            ct->dnb[s] = (int32_t)((mb << 16) - msp); ct->dfs[s] = total - norm[s]; total += norm[s];
        }
    }
}
