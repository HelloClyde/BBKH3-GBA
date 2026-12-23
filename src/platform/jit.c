#include "device.h"
#include "diagnostics.h"
#include "jit.h"

static void *allocation, *cache;
static unsigned capacity, publishes;

void *map_jit_block(unsigned size)
{
    if (allocation || !size || size > 0x0fffffe0u) return NULL;
    void *raw = h3_malloc(size + 31u);
    uintptr_t start = ((uintptr_t)raw + 31u) & ~31u;
    /* MIPS J/JAL share the upper four PC bits with the destination. */
    if (!raw || ((start ^ (uintptr_t)&map_jit_block) >> 28) ||
        ((start ^ (start + size - 1)) >> 28)) {
        h3_free(raw);
        h1_diag("JIT_FALLBACK allocation or jump range");
        return NULL;
    }
    void *reserve = h3_malloc(1152u * 1024);
    if (!reserve) {
        h3_free(raw);
        h1_diag("JIT_FALLBACK ROM cache");
        return NULL;
    }
    h3_free(reserve);
    allocation = raw;
    cache = (void *)start;
    capacity = size;
    publishes = 0;
    return cache;
}

void unmap_jit_block(void *p, unsigned size)
{
    if (!cache || p != cache || capacity != size) return;
    h1_diag("JIT_FREE publishes=%u", publishes);
    h3_free(allocation);
    allocation = cache = NULL;
    capacity = 0;
}

int h1_jit_ready(void) { return cache != NULL; }
int h1_jit_active(void)
{
    extern int dynarec_enable;
    return cache && dynarec_enable && publishes;
}
void h1_jit_report(void)
{
    extern int dynarec_enable;
    h1_diag("JIT_STATE enabled=%d cache=%p bytes=%u syncs=%u",dynarec_enable,cache,capacity,publishes);
}

void h1_jit_cache_sync(void *start, void *end)
{
    if ((uintptr_t)start >= (uintptr_t)end) return;
    h3_dcache_writeback();
    h3_icache_invalidate();
    ++publishes;
}
