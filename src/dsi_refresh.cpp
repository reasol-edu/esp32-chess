#include "dsi_refresh.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_intr_alloc.h>
#include <esp_memory_utils.h>
#include <soc/interrupts.h>

extern "C" {
esp_err_t __real_esp_intr_alloc_intrstatus(int source, int flags, uint32_t reg, uint32_t mask, intr_handler_t handler, void *arg, intr_handle_t *ret);
void *__real_heap_caps_calloc(size_t n, size_t size, uint32_t caps);
void mipi_dsi_dma_trans_done_cb(void);   // la rutina de esp_lcd que lanza cada fotograma: solo se usa su dirección
}

static const char *why = "el SDK no ha registrado la interrupción";
static DRAM_ATTR volatile TaskHandle_t starting = nullptr;   // la tarea que inicia el panel: solo se cambian SUS reservas
static bool missed;                                          // alguna reserva no ha cabido en la RAM interna

extern "C" void *IRAM_ATTR __wrap_heap_caps_calloc(size_t n, size_t size, uint32_t caps) {
    if (starting && caps == MALLOC_CAP_DEFAULT && n * size <= 256 && xTaskGetCurrentTaskHandle() == starting) {
        void *p = __real_heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (p) return p;
        missed = true;
    }
    return __real_heap_caps_calloc(n, size, caps);
}

// Con la caché desactivada, tocar código o datos fuera de la RAM interna reinicia la placa: solo se protege si está todo en ella.
static const char *not_internal(intr_handler_t handler, const void *chan) {
    if (!esp_ptr_in_iram((const void *)handler) || !esp_ptr_in_iram((const void *)mipi_dsi_dma_trans_done_cb)) return "la rutina está en la flash";
    if (!esp_ptr_internal(chan)) return "el canal del DMA está en la PSRAM";
    // dw_gdma_channel_t::group. Posición comprobada en IDF 5.5.4 y 5.5.5: al cambiar de plataforma, volver a mirarla
    if (!esp_ptr_internal(*(void *const *)((const char *)chan + 16))) return "el grupo del DMA está en la PSRAM";
    // Las listas del DMA se reservan después de registrar la interrupción: que les quede sitio de sobra
    if (!starting || missed || heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < 8192) return "no hay RAM interna para las listas del DMA";
    return nullptr;
}

extern "C" esp_err_t __wrap_esp_intr_alloc_intrstatus(int source, int flags, uint32_t reg, uint32_t mask, intr_handler_t handler, void *arg, intr_handle_t *ret) {
    if (source == ETS_DW_GDMA_INTR_SOURCE && !(flags & ESP_INTR_FLAG_IRAM)) {
        why = not_internal(handler, arg);
        if (!why) {
            esp_err_t e = __real_esp_intr_alloc_intrstatus(source, flags | ESP_INTR_FLAG_IRAM, reg, mask, handler, arg, ret);
            if (e == ESP_OK) return e;
            why = "el SDK ha rechazado la interrupción protegida";
        }
    }
    return __real_esp_intr_alloc_intrstatus(source, flags, reg, mask, handler, arg, ret);
}

void dsi_refresh_prepare() { starting = xTaskGetCurrentTaskHandle(); }
const char *dsi_refresh_end() { starting = nullptr; return why; }
