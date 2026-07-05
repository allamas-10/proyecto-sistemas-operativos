#include "km_segmentos.h"

#include "km_swap.h"

#include <commons/collections/list.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>

typedef struct {
    uint32_t pid;
    uint32_t id_segmento;
    uint32_t base_fisica;
    uint32_t limite;
    uint32_t swap_primer_bloque;
    uint32_t swap_cant_bloques;
} t_segmento;

static t_list *g_tabla = NULL;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

void km_segmentos_init(void) {
    pthread_mutex_lock(&g_mtx);
    if (g_tabla == NULL) {
        g_tabla = list_create();
    }
    pthread_mutex_unlock(&g_mtx);
}

static t_segmento *buscar_segmento_sin_lock(uint32_t pid, uint32_t id_segmento) {
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid == pid && s->id_segmento == id_segmento) {
            return s;
        }
    }
    return NULL;
}

uint32_t km_segmentos_crear(uint32_t pid, uint32_t id_segmento, uint32_t tam,
                             uint32_t base_fisica, uint32_t segment_max_size, t_log *logger) {
    km_segmentos_init();

    t_segmento *seg = malloc(sizeof(t_segmento));
    if (seg == NULL) {
        return UINT32_MAX;
    }

    seg->pid = pid;
    seg->id_segmento = id_segmento;
    seg->base_fisica = base_fisica;
    seg->limite = tam;
    seg->swap_primer_bloque = 0;
    seg->swap_cant_bloques = 0;

    pthread_mutex_lock(&g_mtx);
    if (buscar_segmento_sin_lock(pid, id_segmento) != NULL) {
        pthread_mutex_unlock(&g_mtx);
        free(seg);
        log_error(logger, "Segmento duplicado: pid=%u id=%u", pid, id_segmento);
        return UINT32_MAX;
    }

    list_add(g_tabla, seg);
    uint32_t dir_logica = id_segmento * segment_max_size;
    pthread_mutex_unlock(&g_mtx);

    log_info(logger,
             "## PID: %u - Segmento Creado %u - Tamaño: %u (base_fisica=%u dir_logica=%u)",
             pid, id_segmento, tam, base_fisica, dir_logica);
    return dir_logica;
}

int km_segmentos_traducir(uint32_t pid, uint32_t dir_logica, uint32_t tam_acceso,
                           uint32_t segment_max_size, uint32_t *out_dir_fisica,
                           t_log *logger) {
    km_segmentos_init();

    uint32_t id_seg = dir_logica / segment_max_size;
    uint32_t offset = dir_logica % segment_max_size;

    pthread_mutex_lock(&g_mtx);
    t_segmento *encontrado = buscar_segmento_sin_lock(pid, id_seg);

    if (encontrado == NULL) {
        pthread_mutex_unlock(&g_mtx);
        log_error(logger, "SEG_FAULT: pid=%u dir_logica=%u (segmento %u no existe)",
                  pid, dir_logica, id_seg);
        return -1;
    }

    if (encontrado->base_fisica == KM_BASE_EN_SWAP) {
        pthread_mutex_unlock(&g_mtx);
        log_error(logger, "SEG_FAULT: pid=%u segmento %u en SWAP (proceso suspendido)",
                  pid, id_seg);
        return -1;
    }

    if (offset + tam_acceso > encontrado->limite) {
        pthread_mutex_unlock(&g_mtx);
        log_error(logger,
                  "SEG_FAULT: pid=%u dir_logica=%u offset=%u tam=%u > limite=%u",
                  pid, dir_logica, offset, tam_acceso, encontrado->limite);
        return -1;
    }

    *out_dir_fisica = encontrado->base_fisica + offset;
    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## MMU: pid=%u logica=%u → fisica=%u", pid, dir_logica, *out_dir_fisica);
    return 0;
}

int km_segmentos_liberar(uint32_t pid, uint32_t id_segmento, uint32_t *out_base_fisica,
                          uint32_t *out_tam, t_log *logger) {
    km_segmentos_init();

    pthread_mutex_lock(&g_mtx);
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid == pid && s->id_segmento == id_segmento) {
            if (s->base_fisica == KM_BASE_EN_SWAP && s->swap_cant_bloques > 0) {
                km_swap_liberar_bloques(s->swap_primer_bloque, s->swap_cant_bloques, logger);
            } else if (out_base_fisica != NULL) {
                *out_base_fisica = s->base_fisica;
            }
            if (out_tam != NULL) {
                *out_tam = s->limite;
            }
            list_remove(g_tabla, i);
            free(s);
            pthread_mutex_unlock(&g_mtx);
            log_info(logger, "## Segmento liberado: pid=%u id=%u", pid, id_segmento);
            return 0;
        }
    }
    pthread_mutex_unlock(&g_mtx);

    log_warning(logger, "MEM_FREE: pid=%u id=%u no encontrado", pid, id_segmento);
    return -1;
}

void km_segmentos_liberar_proceso(uint32_t pid, t_log *logger) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    bool _es_del_pid(void *e) { return ((t_segmento *)e)->pid == pid; }
    list_remove_and_destroy_by_condition(g_tabla, _es_del_pid, free);
    pthread_mutex_unlock(&g_mtx);
    log_info(logger, "## Segmentos de pid=%u liberados", pid);
}

void km_segmentos_liberar_proceso_fisico(uint32_t pid, t_log *logger,
                                          void (*cb)(uint32_t base, uint32_t tam, void *ud),
                                          void *ud) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    for (int i = list_size(g_tabla) - 1; i >= 0; i--) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid != pid) {
            continue;
        }
        if (s->base_fisica != KM_BASE_EN_SWAP && cb != NULL) {
            cb(s->base_fisica, s->limite, ud);
        } else if (s->base_fisica == KM_BASE_EN_SWAP && s->swap_cant_bloques > 0) {
            km_swap_liberar_bloques(s->swap_primer_bloque, s->swap_cant_bloques, logger);
        }
        list_remove(g_tabla, i);
        free(s);
    }
    pthread_mutex_unlock(&g_mtx);
    log_info(logger, "## Segmentos físicos de pid=%u liberados", pid);
}

uint32_t km_segmentos_cantidad(uint32_t pid) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    uint32_t count = 0;
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid == pid) {
            count++;
        }
    }
    pthread_mutex_unlock(&g_mtx);
    return count;
}

uint32_t km_segmentos_dir_logica(uint32_t pid, uint32_t id_segmento, uint32_t segment_max_size) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    t_segmento *s = buscar_segmento_sin_lock(pid, id_segmento);
    pthread_mutex_unlock(&g_mtx);
    return s != NULL ? id_segmento * segment_max_size : UINT32_MAX;
}

void km_segmentos_por_cada(uint32_t pid, void (*fn)(const t_info_segmento *info, void *ud), void *ud) {
    if (fn == NULL) {
        return;
    }
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid != pid) {
            continue;
        }
        t_info_segmento info = {
            .id_segmento = s->id_segmento,
            .base_fisica = s->base_fisica,
            .limite = s->limite,
        };
        fn(&info, ud);
    }
    pthread_mutex_unlock(&g_mtx);
}

void km_segmentos_por_cada_global(void (*fn)(const t_segmento_info_global *info, void *ud), void *ud) {
    if (fn == NULL) {
        return;
    }
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        t_segmento_info_global info = {
            .pid = s->pid,
            .id_segmento = s->id_segmento,
            .base_fisica = s->base_fisica,
            .limite = s->limite,
        };
        fn(&info, ud);
    }
    pthread_mutex_unlock(&g_mtx);
}

void km_segmentos_set_base(uint32_t pid, uint32_t id_segmento, uint32_t nueva_base, t_log *logger) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    t_segmento *s = buscar_segmento_sin_lock(pid, id_segmento);
    if (s != NULL) {
        log_info(logger, "## Segmento reubicado: pid=%u id=%u base %u → %u",
                 pid, id_segmento, s->base_fisica, nueva_base);
        s->base_fisica = nueva_base;
        s->swap_primer_bloque = 0;
        s->swap_cant_bloques = 0;
    }
    pthread_mutex_unlock(&g_mtx);
}

void km_segmentos_marcar_en_swap(uint32_t pid, uint32_t id_segmento,
                                  uint32_t primer_bloque, uint32_t cant_bloques,
                                  t_log *logger) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    t_segmento *s = buscar_segmento_sin_lock(pid, id_segmento);
    if (s != NULL) {
        s->base_fisica = KM_BASE_EN_SWAP;
        s->swap_primer_bloque = primer_bloque;
        s->swap_cant_bloques = cant_bloques;
        log_info(logger, "## Segmento en SWAP: pid=%u id=%u bloques [%u..%u)",
                 pid, id_segmento, primer_bloque, primer_bloque + cant_bloques);
    }
    pthread_mutex_unlock(&g_mtx);
}

bool km_segmentos_esta_en_swap(uint32_t pid, uint32_t id_segmento) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    t_segmento *s = buscar_segmento_sin_lock(pid, id_segmento);
    bool en_swap = s != NULL && s->base_fisica == KM_BASE_EN_SWAP;
    pthread_mutex_unlock(&g_mtx);
    return en_swap;
}

int km_segmentos_obtener_swap(uint32_t pid, uint32_t id_segmento,
                               uint32_t *out_primer, uint32_t *out_cant, uint32_t *out_limite) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    t_segmento *s = buscar_segmento_sin_lock(pid, id_segmento);
    if (s == NULL || s->base_fisica != KM_BASE_EN_SWAP) {
        pthread_mutex_unlock(&g_mtx);
        return -1;
    }
    if (out_primer != NULL) {
        *out_primer = s->swap_primer_bloque;
    }
    if (out_cant != NULL) {
        *out_cant = s->swap_cant_bloques;
    }
    if (out_limite != NULL) {
        *out_limite = s->limite;
    }
    pthread_mutex_unlock(&g_mtx);
    return 0;
}
