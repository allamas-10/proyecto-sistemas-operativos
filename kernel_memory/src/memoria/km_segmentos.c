#include "km_segmentos.h"

#include <commons/collections/list.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>

typedef struct {
    uint32_t pid;
    uint32_t num_segmento;
    uint32_t base_fisica;
    uint32_t limite;       /* tamaño en bytes */
} t_segmento;

static t_list         *g_tabla = NULL;
static pthread_mutex_t g_mtx   = PTHREAD_MUTEX_INITIALIZER;

void km_segmentos_init(void) {
    pthread_mutex_lock(&g_mtx);
    if (g_tabla == NULL) {
        g_tabla = list_create();
    }
    pthread_mutex_unlock(&g_mtx);
}

static uint32_t contar_segmentos_pid_sin_lock(uint32_t pid) {
    uint32_t count = 0;
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid == pid) count++;
    }
    return count;
}

uint32_t km_segmentos_crear(uint32_t pid, uint32_t tam, uint32_t base_fisica,
                             uint32_t segment_max_size, t_log *logger) {
    km_segmentos_init();

    t_segmento *seg = malloc(sizeof(t_segmento));
    if (seg == NULL) return UINT32_MAX;

    seg->pid         = pid;
    seg->base_fisica = base_fisica;
    seg->limite      = tam;

    pthread_mutex_lock(&g_mtx);
    seg->num_segmento = contar_segmentos_pid_sin_lock(pid);
    list_add(g_tabla, seg);
    uint32_t dir_logica = seg->num_segmento * segment_max_size;
    pthread_mutex_unlock(&g_mtx);

    log_info(logger,
             "## Segmento creado: pid=%u seg=%u base_fisica=%u limite=%u dir_logica=%u",
             pid, seg->num_segmento, base_fisica, tam, dir_logica);
    return dir_logica;
}

int km_segmentos_traducir(uint32_t pid, uint32_t dir_logica, uint32_t tam_acceso,
                           uint32_t segment_max_size, uint32_t *out_dir_fisica,
                           t_log *logger) {
    km_segmentos_init();

    uint32_t num_seg = dir_logica / segment_max_size;
    uint32_t offset  = dir_logica % segment_max_size;

    pthread_mutex_lock(&g_mtx);
    t_segmento *encontrado = NULL;
    for (int i = 0; i < list_size(g_tabla); i++) {
        t_segmento *s = list_get(g_tabla, i);
        if (s->pid == pid && s->num_segmento == num_seg) {
            encontrado = s;
            break;
        }
    }

    if (encontrado == NULL) {
        pthread_mutex_unlock(&g_mtx);
        log_error(logger, "SEG_FAULT: pid=%u dir_logica=%u (segmento %u no existe)",
                  pid, dir_logica, num_seg);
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

void km_segmentos_liberar_proceso(uint32_t pid, t_log *logger) {
    km_segmentos_init();
    pthread_mutex_lock(&g_mtx);
    bool _es_del_pid(void *e) { return ((t_segmento *)e)->pid == pid; }
    list_remove_and_destroy_by_condition(g_tabla, _es_del_pid, free);
    pthread_mutex_unlock(&g_mtx);
    log_info(logger, "## Segmentos de pid=%u liberados", pid);
}
