// Las reservas fijas del controlador del C6 (esp_hosted), a la PSRAM: dos bloques de búferes, unos 86 KB, que las bibliotecas de
// Arduino reservan al arrancar en la RAM interna (CONFIG_ESP_HOSTED_MEMPOOL_PREFER_SPIRAM viene desactivada). Se enlaza con -Wl,--wrap.
#include <esp_heap_caps.h>
#include <stddef.h>

extern "C" {
// Copia de common/mempool/include/mempool.h (esp_hosted 2.12.11), que no viene con las bibliotecas: al cambiar de plataforma, compararla
typedef enum { HOSTED_MEM_CAP_NONE, HOSTED_MEM_CAP_DMA } hosted_mem_cap_t;
typedef struct {
    void *pre_allocated_mem;
    size_t pre_allocated_mem_size, num_blocks, block_size;
    int alignment_in_bytes;
    void *(*malloc)(size_t size, hosted_mem_cap_t cap);
    void *(*calloc)(size_t n, size_t size, hosted_mem_cap_t cap);
    void *(*memset)(void *s, int c, size_t n);
    void (*free)(void *ptr);
} hosted_mempool_config_t;

void *__real_hosted_mempool_create(hosted_mempool_config_t *c);

static const size_t LINE = 128;   // línea de la caché L2: el DMA de la SDIO no acepta menos en la PSRAM
static void *(*inner)(size_t, hosted_mem_cap_t);   // la reserva del SDK, la misma para los dos bloques

static void *pool_malloc(size_t size, hosted_mem_cap_t cap) {
    void *p = cap == HOSTED_MEM_CAP_DMA ? heap_caps_aligned_alloc(LINE, (size + LINE - 1) & ~(LINE - 1), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
    return p ? p : inner(size, cap);
}

void *__wrap_hosted_mempool_create(hosted_mempool_config_t *c) {
    if (c && c->malloc && !c->pre_allocated_mem) {
        c->block_size = (c->block_size + LINE - 1) & ~(LINE - 1);   // cada búfer, en sus propias líneas de caché: los de envío son de 1600 B
        inner = c->malloc;
        c->malloc = pool_malloc;
    }
    return __real_hosted_mempool_create(c);
}
}
