/* fse.c: FSE table construction shared by the sequences encoder and decoder. */
#include "hf.h"
#include "fse.h"

static inline int highbit(uint32_t v) { return 31 - __builtin_clz(v); }

static void spread(const uint16_t *norm, int alpha, int tlog, uint8_t *tsym) {
    uint32_t L = 1u << tlog, mask = L - 1, step = (L >> 1) + (L >> 3) + 3, pos = 0;
    for (int s = 0; s < alpha; s++)
        for (int i = 0; i < norm[s]; i++) { tsym[pos] = (uint8_t)s; pos = (pos + step) & mask; }
}

/* k: stream (0 ll, 1 ml, 2 of, 3 lo). The unused top bits of nstate carry what the next table choice needs, so the decoder selects a
 * context row without comparisons: ll entries hold ml_ctx(value base) in bits 11-13 and "literal length > 0" in bit 14; ml entries hold
 * the offset context part in bits 11-12 and "match length base >= 8" in bit 13. */
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int k, fd_t *dt) {
    /* per stream and symbol: value base, extra bit count and context bits, packed like the start of an fd_t (built once) */
    static uint64_t base_tab[NS][FSE_MAXALPHA];
    static int base_init;
    if (!base_init) {
        static const int alphas[NS] = { HF_LL_ALPHA, HF_ML_ALPHA, OF_ALPHA, LO_ALPHA };
        for (int kk = 0; kk < NS; kk++)
            for (int s = 0; s < alphas[kk]; s++) {
                uint32_t vb, xb, aux = 0;
                if (kk == 3) { vb = (uint32_t)s; xb = 0; }
                else if (kk == 2) { vb = of_base((uint32_t)s); xb = of_xbits((uint32_t)s); }
                else {
                    vb = vcode_base((uint32_t)s); xb = vcode_xbits((uint32_t)s);
                    if (kk == 0) aux = ml_ctx(vb) | (uint32_t)(vb != 0) << 3;
                    else aux = (vb < 2 ? vb : vb < 4 ? 2u : 3u) | (uint32_t)(vb >= 8) << 2;
                }
                base_tab[kk][s] = (uint64_t)vb | (uint64_t)xb << 32 | (uint64_t)aux << 59;
            }
        base_init = 1;
    }
    const uint64_t *base = base_tab[k];
    uint8_t symj[1 << FSE_MAXLOG];
    uint16_t next[FSE_MAXALPHA];
    uint32_t L = 1u << tlog;
    /* The symbols laid out in order j, the spread puts the j-th at state (j * step) & (L - 1); the state u therefore holds the symbol
     * with index j = (u * step^-1) & (L - 1), so no serial walk over the positions is needed. */
    for (int s = 0, j = 0; s < alpha; s++)
        for (int i = 0; i < norm[s]; i++) symj[j++] = (uint8_t)s;
    memcpy(next, norm, (size_t)alpha * sizeof *norm);
    /* The bit count and next-state base of a state depend only on the table log and the occurrence number n (< 2 * L), so they come from
     * a table built once per log. */
    static uint64_t nbst[FSE_MAXLOG + 1][2u << FSE_MAXLOG];
    static unsigned nbst_done;
    static uint32_t sinv[FSE_MAXLOG + 1];
    uint64_t *nt = nbst[tlog];
    if (!(nbst_done >> tlog & 1)) {
        uint32_t step = (L >> 1) + (L >> 3) + 3, inv = step; /* odd, so invertible mod 2^32; Newton steps double the correct bits */
        for (int i = 0; i < 5; i++) inv *= 2 - step * inv;
        sinv[tlog] = inv & (L - 1);
        const int bias = tlog - 31;
        for (uint32_t n = 1; n < 2 * L; n++) {
            uint32_t nb = (uint32_t)(__builtin_clz(n) + bias); /* tlog - highbit(n) */
            nt[n] = (uint64_t)nb << 40 | (uint64_t)((n << nb) - L) << 48;
        }
        nbst_done |= 1u << tlog;
    }
    const uint32_t inv = sinv[tlog], mask = L - 1;
    for (uint32_t u = 0, jj = 0; u < L; u++, jj = (jj + inv) & mask) {
        uint32_t s = symj[jj], n = next[s]++;
        uint64_t e = base[s] | nt[n];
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
        if (norm[s] == 0) { ct->dnb[s] = 0; ct->dfs[s] = 0; }
        else if (norm[s] == 1) { ct->dnb[s] = (int32_t)(((uint32_t)tlog << 16) - L); ct->dfs[s] = total - 1; total++; }
        else {
            uint32_t mb = (uint32_t)(tlog - highbit(norm[s] - 1u)), msp = (uint32_t)norm[s] << mb;
            ct->dnb[s] = (int32_t)((mb << 16) - msp); ct->dfs[s] = total - norm[s]; total += norm[s];
        }
    }
}
