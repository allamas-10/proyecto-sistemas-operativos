#include "km_compactacion.h"

#include "km_memoria_fisica.h"
#include "km_segmentos.h"
#include "km_sticks.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    uint32_t pid;
    uint32_t id_segmento;
    uint32_t base_fisica;
    uint32_t limite;
} t_seg_orden;

typedef struct {
    t_seg_orden *items;
    uint32_t cant;
} t_lista_segmentos;

static int cmp_segmento_base(const void *a, const void *b) {
    const t_seg_orden *sa = a;
    const t_seg_orden *sb = b;
    if (sa->base_fisica < sb->base_fisica) return -1;
    if (sa->base_fisica > sb->base_fisica) return 1;
    return 0;
}

static void recolectar_segmento_cb(const t_segmento_info_global *info, void *ud) {
    t_lista_segmentos *lista = ud;
    if (info == NULL || lista == NULL) {
        return;
    }

    t_seg_orden *nuevo = realloc(lista->items, sizeof(t_seg_orden) * (lista->cant + 1));
    if (nuevo == NULL) {
        return;
    }
    lista->items = nuevo;
    lista->items[lista->cant].pid = info->pid;
    lista->items[lista->cant].id_segmento = info->id_segmento;
    lista->items[lista->cant].base_fisica = info->base_fisica;
    lista->items[lista->cant].limite = info->limite;
    lista->cant++;
}

int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger) {
    t_lista_segmentos lista = {0};
    km_segmentos_por_cada_global(recolectar_segmento_cb, &lista);

    if (lista.cant == 0) {
        free(lista.items);
        uint32_t total = km_sticks_total_bytes();
        km_memoria_fisica_reconstruir_huecos(0, total, logger);
        return 0;
    }

    qsort(lista.items, lista.cant, sizeof(t_seg_orden), cmp_segmento_base);

    log_info(logger, "## Inicio compactación: %u segmento(s)", lista.cant);

    uint32_t destino = 0;
    for (uint32_t i = 0; i < lista.cant; i++) {
        t_seg_orden *s = &lista.items[i];
        if (s->base_fisica != destino) {
            if (km_sticks_mover_rango(s->base_fisica, destino, s->limite, logger) != 0) {
                log_error(logger, "## Compactación falló moviendo pid=%u seg=%u", s->pid, s->id_segmento);
                free(lista.items);
                return -1;
            }
            km_segmentos_set_base(s->pid, s->id_segmento, destino, logger);
        }
        destino += s->limite;
    }

    free(lista.items);

    if (compaction_delay_ms > 0) {
        usleep((useconds_t)compaction_delay_ms * 1000U);
    }

    uint32_t total = km_sticks_total_bytes();
    km_memoria_fisica_reconstruir_huecos(destino, total, logger);

    log_info(logger, "## Compactación finalizada: memoria ocupada hasta %u", destino);
    return 0;
}
