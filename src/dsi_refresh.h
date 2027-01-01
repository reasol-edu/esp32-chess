// Refresco del panel que no se detiene al escribir en la flash. Adaptado de deye-monitor (DeyeRT/src/dsi_refresh).
//
// El DMA (DW_GDMA) envía un fotograma y su interrupción de fin lanza el siguiente. El SDK precompilado de Arduino tiene esa rutina en RAM
// interna, pero registra la interrupción SIN ESP_INTR_FLAG_IRAM (CONFIG_LCD_DSI_ISR_CACHE_SAFE desactivado): espera mientras se escribe o se
// borra la flash, el fotograma no sale a tiempo y el panel enseña uno gris. Se nota sobre todo al instalar una versión.
//
// dsi_refresh.cpp intercepta ese registro al enlazar (-Wl,--wrap en platformio.ini) y añade la bandera. También lleva a RAM interna los
// objetos del DMA que lee la rutina: el SDK los deja en la PSRAM, que no se puede leer con la caché desactivada.
#pragma once

void dsi_refresh_prepare();       // justo antes de gfx->begin(), desde la misma tarea
const char *dsi_refresh_end();    // justo después: nullptr si ha quedado protegido, o por qué no (todo sigue como lo deja el SDK)
