#include "km_suspension.h"

#include "km_memoria_fisica.h"
#include "km_segmentos.h"
#include "km_sticks.h"
#include "km_swap.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t id_segmento;
    uint32_t base_fisica;
    uint32_t limite;
} t_seg_pendiente;

typedef struct {
    t_seg_pendiente *segmentos;
    uint32_t cant;
} t_lista_seg;

static void recolectar_segmentos_fisicos(const t_info_segmento *info, void *ud) {
    t_lista_seg *lista = ud;
    t_seg_pendiente *nuevo = realloc(lista->segmentos,
                                     (lista->cant + 1) * sizeof(t_seg_pendiente));
    if (nuevo == NULL) {
        return;
    }
    lista->segmentos = nuevo;
    lista->segmentos[lista->cant].id_segmento = info->id_segmento;
    lista->segmentos[lista->cant].base_fisica = info->base_fisica;
    lista->segmentos[lista->cant].limite = info->limite;
    lista->cant++;
}

static void recolectar_segmentos_swap(const t_info_segmento *info, void *ud) {
    if (info->base_fisica == KM_BASE_EN_SWAP) {
        recolectar_segmentos_fisicos(info, ud);
    }
}

static int mover_segmento_a_swap(uint32_t pid, const t_seg_pendiente *seg,
                                 const char *estrategia, t_log *logger) {
    uint32_t tam_bloque = km_swap_tam_bloque();
    if (tam_bloque == 0) {
        return -1;
    }

    uint32_t cant_bloques = (seg->limite + tam_bloque - 1) / tam_bloque;
    uint32_t primer_bloque = km_swap_asignar_bloques(cant_bloques, logger);
    if (primer_bloque == UINT32_MAX) {
        return -1;
    }

    char *datos = malloc(seg->limite);
    if (datos == NULL) {
        km_swap_liberar_bloques(primer_bloque, cant_bloques, logger);
        return -1;
    }

    if (km_sticks_leer_rango(seg->base_fisica, seg->limite, datos, logger) != 0) {
        free(datos);
        km_swap_liberar_bloques(primer_bloque, cant_bloques, logger);
        return -1;
    }

    for (uint32_t b = 0; b < cant_bloques; b++) {
        uint32_t offset = b * tam_bloque;
        uint32_t chunk = seg->limite - offset;
        if (chunk > tam_bloque) {
            chunk = tam_bloque;
        }
        if (km_swap_escribir_bloque(primer_bloque + b, datos + offset, chunk, logger) != 0) {
            free(datos);
            km_swap_liberar_bloques(primer_bloque, cant_bloques, logger);
            return -1;
        }
    }
    free(datos);

    km_memoria_fisica_liberar(seg->base_fisica, seg->limite, logger);
    km_segmentos_marcar_en_swap(pid, seg->id_segmento, primer_bloque, cant_bloques, logger);

    log_info(logger, "## PID: %u - Segmento %u movido a SWAP (bloques [%u..%u))",
             pid, seg->id_segmento, primer_bloque, primer_bloque + cant_bloques);
    return 0;
}

static int restaurar_segmento_desde_swap(uint32_t pid, uint32_t id_segmento, uint32_t limite,
                                          uint32_t primer_bloque, uint32_t cant_bloques,
                                          const char *estrategia, t_log *logger) {
    uint32_t tam_bloque = km_swap_tam_bloque();
    uint32_t base_fisica = km_memoria_fisica_asignar(limite, estrategia, logger);
    if (base_fisica == UINT32_MAX) {
        return -1;
    }

    /* El buffer debe ser múltiplo del tamaño de bloque: km_swap_leer_bloque
     * escribe SIEMPRE un bloque completo, aunque el último esté parcialmente
     * ocupado por el segmento (limite puede no ser múltiplo de tam_bloque). */
    char *datos = calloc(1, (size_t)cant_bloques * tam_bloque);
    if (datos == NULL) {
        km_memoria_fisica_liberar(base_fisica, limite, logger);
        return -1;
    }

    for (uint32_t b = 0; b < cant_bloques; b++) {
        if (km_swap_leer_bloque(primer_bloque + b, datos + b * tam_bloque, logger) != 0) {
            free(datos);
            km_memoria_fisica_liberar(base_fisica, limite, logger);
            return -1;
        }
    }

    if (km_sticks_escribir_rango(base_fisica, limite, datos, logger) != 0) {
        free(datos);
        km_memoria_fisica_liberar(base_fisica, limite, logger);
        return -1;
    }
    free(datos);

    km_swap_liberar_bloques(primer_bloque, cant_bloques, logger);
    km_segmentos_set_base(pid, id_segmento, base_fisica, logger);

    log_info(logger, "## PID: %u - Segmento %u restaurado desde SWAP (base_fisica=%u)",
             pid, id_segmento, base_fisica);
    return 0;
}

int km_proceso_suspender(uint32_t pid, configKernelMemory *cfg, t_log *logger) {
    if (!km_swap_disponible()) {
        log_error(logger, "SUSPENDER: SWAP no disponible (pid=%u)", pid);
        return -1;
    }

    t_lista_seg lista = {0};
    km_segmentos_por_cada(pid, recolectar_segmentos_fisicos, &lista);

    for (uint32_t i = 0; i < lista.cant; i++) {
        if (lista.segmentos[i].base_fisica == KM_BASE_EN_SWAP) {
            continue;
        }
        if (mover_segmento_a_swap(pid, &lista.segmentos[i], cfg->allocationStrategy, logger) != 0) {
            free(lista.segmentos);
            return -1;
        }
    }

    free(lista.segmentos);
    log_info(logger, "## PID: %u - Proceso suspendido (segmentos en SWAP)", pid);
    return 0;
}

int km_proceso_desuspender(uint32_t pid, configKernelMemory *cfg, t_log *logger) {
    if (!km_swap_disponible()) {
        log_error(logger, "DESUSPENDER: SWAP no disponible (pid=%u)", pid);
        return -1;
    }

    t_lista_seg lista = {0};
    km_segmentos_por_cada(pid, recolectar_segmentos_swap, &lista);

    for (uint32_t i = 0; i < lista.cant; i++) {
        uint32_t primer = 0;
        uint32_t cant = 0;
        uint32_t limite = 0;
        if (km_segmentos_obtener_swap(pid, lista.segmentos[i].id_segmento,
                                      &primer, &cant, &limite) != 0) {
            continue;
        }
        if (restaurar_segmento_desde_swap(pid, lista.segmentos[i].id_segmento, limite,
                                          primer, cant, cfg->allocationStrategy, logger) != 0) {
            free(lista.segmentos);
            return -1;
        }
    }

    free(lista.segmentos);
    log_info(logger, "## PID: %u - Proceso des-suspendido (segmentos en memoria principal)", pid);
    return 0;
}

bool km_proceso_puede_desuspender_sin_compactar(uint32_t pid, configKernelMemory *cfg,
                                                t_log *logger) {
    t_lista_seg lista = {0};
    km_segmentos_por_cada(pid, recolectar_segmentos_swap, &lista);

    if (lista.cant == 0) {
        free(lista.segmentos);
        log_info(logger, "## CHECK_ESPACIO pid=%u: sin segmentos en SWAP → entra", pid);
        return true;
    }

    if (!km_swap_disponible()) {
        log_error(logger, "CHECK_ESPACIO: SWAP no disponible (pid=%u)", pid);
        free(lista.segmentos);
        return false;
    }

    uint32_t *tams = malloc(lista.cant * sizeof(uint32_t));
    if (tams == NULL) {
        free(lista.segmentos);
        return false;
    }

    uint32_t total = 0;
    for (uint32_t i = 0; i < lista.cant; i++) {
        tams[i] = lista.segmentos[i].limite;
        total += lista.segmentos[i].limite;
    }

    bool cabe = km_memoria_fisica_caben_asignaciones(tams, lista.cant, cfg->allocationStrategy);

    uint32_t cant_seg = lista.cant;
    log_info(logger, "## CHECK_ESPACIO pid=%u: %u segmento(s), %u bytes → %s",
             pid, cant_seg, total, cabe ? "ENTRA sin compactar" : "NO entra sin compactar");
    if (!cabe) {
        km_memoria_fisica_dump_huecos(logger);
    }

    free(tams);
    free(lista.segmentos);
    return cabe;
}
