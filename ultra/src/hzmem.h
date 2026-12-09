/* hzmem.h: big buffers for the decoder. A 4 MiB or larger buffer is 2 MiB aligned and asks for transparent huge pages;
 * a mid-size one is one populated mapping (the decoder touches every page anyway, so one call replaces a page fault per
 * page). Smaller sizes, and every other OS, use malloc. hz_big_free must get the same size as hz_big_alloc. */
#ifndef HZ_MEM_H
#define HZ_MEM_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif

#define HZ_HUGE_MIN ((size_t)4 << 20)
#define HZ_POP_MIN ((size_t)128 << 10)
#define HZ_HUGE_ALIGN ((size_t)2 << 20)

static inline void *hz_big_alloc(size_t n) {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    if (n >= HZ_HUGE_MIN && n <= SIZE_MAX - HZ_HUGE_ALIGN) {
        void *q = aligned_alloc(HZ_HUGE_ALIGN, (n + HZ_HUGE_ALIGN - 1) & ~(HZ_HUGE_ALIGN - 1));
        if (q) { madvise(q, (n + HZ_HUGE_ALIGN - 1) & ~(HZ_HUGE_ALIGN - 1), MADV_HUGEPAGE); return q; }
    } else if (n >= HZ_POP_MIN && n < HZ_HUGE_MIN) {
        void *q = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
        return q == MAP_FAILED ? NULL : q; /* not malloc: hz_big_free of this size munmaps */
    }
#endif
    return malloc(n ? n : 1);
}

static inline void hz_big_free(void *p, size_t n) {
    if (!p) return;
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    if (n >= HZ_POP_MIN && n < HZ_HUGE_MIN) { munmap(p, n); return; }
#endif
    (void)n;
    free(p);
}
#endif
