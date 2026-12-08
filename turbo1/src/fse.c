/* fse.c: FSE table construction shared by the sequences encoder and decoder. */
#include "th.h"

static inline int highbit(uint32_t v) { return 31 - __builtin_clz(v); }

static void spread(const uint16_t *norm, int alpha, int tlog, uint8_t *tsym) {
    uint32_t L = 1u << tlog, mask = L - 1, step = (L >> 1) + (L >> 3) + 3, pos = 0;
    for (int s = 0; s < alpha; s++)
        for (int i = 0; i < norm[s]; i++) { tsym[pos] = (uint8_t)s; pos = (pos + step) & mask; }
}

/* k: stream (0 ll, 1 ml, 2 of). */
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int k, fd_t *dt) {
    uint64_t base[FSE_MAXALPHA]; /* per symbol: value base and extra bit count, packed like the start of an fd_t */
    for (int s = 0; s < alpha; s++) {
        uint32_t vb, xb;
        if (k == 2) { vb = of_base((uint32_t)s); xb = of_xbits((uint32_t)s); }
        else { vb = vcode_base((uint32_t)s) + (k == 1 ? TH_MINMATCH : 0); xb = vcode_xbits((uint32_t)s); } /* ml entries hold the match length base */
        base[s] = (uint64_t)vb | (uint64_t)xb << 32;
    }
    uint8_t tsym[1 << FSE_MAXLOG];
    uint16_t next[FSE_MAXALPHA];
    uint32_t L = 1u << tlog;
    spread(norm, alpha, tlog, tsym);
    memcpy(next, norm, (size_t)alpha * sizeof *norm);
    const int bias = tlog - 31;
    for (uint32_t u = 0; u < L; u++) {
        uint32_t s = tsym[u], n = next[s]++;
        uint32_t nb = (uint32_t)(__builtin_clz(n) + bias); /* tlog - highbit(n) */
        uint64_t e = base[s] | (uint64_t)nb << 40 | (uint64_t)((n << nb) - L) << 48;
        memcpy(&dt[u], &e, 8); /* little-endian layout of fd_t: vbase, xbits, nb, nstate */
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
        if (norm[s] == 0) { ct->sy[s].dnb = 0; ct->sy[s].dfs = 0; }
        else if (norm[s] == 1) { ct->sy[s].dnb = (int32_t)(((uint32_t)tlog << 16) - L); ct->sy[s].dfs = total - 1; total++; }
        else {
            uint32_t mb = (uint32_t)(tlog - highbit(norm[s] - 1u)), msp = (uint32_t)norm[s] << mb;
            ct->sy[s].dnb = (int32_t)((mb << 16) - msp); ct->sy[s].dfs = total - norm[s]; total += norm[s];
        }
    }
}
