#include "km_memoria_fisica.h"

#include <commons/collections/list.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t base;
    uint32_t tam;
    bool libre;
} t_hueco;

static t_list *g_huecos = NULL;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

static bool cmp_hueco_base(void *a, void *b) {
    t_hueco *ha = a;
    t_hueco *hb = b;
    /* list_sort: true => a queda antes que b. Orden ASCENDENTE por base,
     * requisito de fusionar_huecos_libres() que compara pares adyacentes. */
    return ha->base < hb->base;
}

static void ordenar_huecos(void) {
    list_sort(g_huecos, cmp_hueco_base);
}

static void fusionar_huecos_libres(void) {
    ordenar_huecos();
    for (int i = 0; i < list_size(g_huecos) - 1; i++) {
        t_hueco *actual = list_get(g_huecos, i);
        t_hueco *siguiente = list_get(g_huecos, i + 1);
        if (actual->libre && siguiente->libre &&
            actual->base + actual->tam == siguiente->base) {
            actual->tam += siguiente->tam;
            list_remove(g_huecos, i + 1);
            free(siguiente);
            i--;
        }
    }
}

void km_memoria_fisica_init(void) {
    pthread_mutex_lock(&g_mtx);
    if (g_huecos == NULL) {
        g_huecos = list_create();
    }
    pthread_mutex_unlock(&g_mtx);
}

void km_memoria_fisica_registrar_stick(uint32_t base, uint32_t tam, t_log *logger) {
    km_memoria_fisica_init();

    t_hueco *h = malloc(sizeof(t_hueco));
    if (h == NULL) {
        log_error(logger, "Memoria física: sin memoria para registrar stick base=%u", base);
        return;
    }
    h->base = base;
    h->tam = tam;
    h->libre = true;

    pthread_mutex_lock(&g_mtx);
    list_add(g_huecos, h);
    fusionar_huecos_libres();
    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## Hueco físico registrado: base=%u tam=%u", base, tam);
}

void km_memoria_fisica_desregistrar_stick(uint32_t base, uint32_t tam, t_log *logger) {
    km_memoria_fisica_init();

    uint32_t fin = base + tam;
    pthread_mutex_lock(&g_mtx);

    for (int i = list_size(g_huecos) - 1; i >= 0; i--) {
        t_hueco *h = list_get(g_huecos, i);
        uint32_t h_fin = h->base + h->tam;
        if (h->base >= base && h_fin <= fin) {
            list_remove(g_huecos, i);
            free(h);
        }
    }

    pthread_mutex_unlock(&g_mtx);
    log_warning(logger, "## Huecos físicos removidos por desconexión de stick [%u..%u)", base, fin);
}

static t_hueco *elegir_hueco(uint32_t tam, const char *estrategia) {
    t_hueco *elegido = NULL;
    bool worst = estrategia != NULL && strcmp(estrategia, "WORST") == 0;

    for (int i = 0; i < list_size(g_huecos); i++) {
        t_hueco *h = list_get(g_huecos, i);
        if (!h->libre || h->tam < tam) {
            continue;
        }
        if (elegido == NULL) {
            elegido = h;
            continue;
        }
        if (worst) {
            if (h->tam > elegido->tam) {
                elegido = h;
            }
        } else if (h->tam < elegido->tam) {
            elegido = h;
        }
    }
    return elegido;
}

uint32_t km_memoria_fisica_asignar(uint32_t tam, const char *estrategia, t_log *logger) {
    km_memoria_fisica_init();

    pthread_mutex_lock(&g_mtx);
    t_hueco *hueco = elegir_hueco(tam, estrategia);
    if (hueco == NULL) {
        pthread_mutex_unlock(&g_mtx);
        log_error(logger, "Memoria física: sin hueco para %u bytes (estrategia=%s)",
                  tam, estrategia != NULL ? estrategia : "BEST");
        return UINT32_MAX;
    }

    uint32_t base_asignada = hueco->base;
    if (hueco->tam == tam) {
        /* El hueco se saca de la lista: si quedara marcado como ocupado,
         * quedaría intercalado entre huecos libres contiguos impidiendo que
         * fusionar_huecos_libres() los una (fragmentación fantasma). */
        list_remove_element(g_huecos, hueco);
        free(hueco);
        log_info(logger,
                 "## Memoria física: segmento ocupó hueco completo base=%u tam=%u",
                 base_asignada, tam);
    } else {
        uint32_t base_restante = hueco->base + tam;
        uint32_t tam_restante = hueco->tam - tam;
        hueco->base = base_restante;
        hueco->tam = tam_restante;
        log_info(logger,
                 "## Memoria física: segmento asignado base=%u tam=%u | hueco libre movido a base=%u tam=%u",
                 base_asignada, tam, base_restante, tam_restante);
    }
    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## Memoria física asignada: base=%u tam=%u", base_asignada, tam);
    return base_asignada;
}

void km_memoria_fisica_liberar(uint32_t base, uint32_t tam, t_log *logger) {
    km_memoria_fisica_init();

    t_hueco *h = malloc(sizeof(t_hueco));
    if (h == NULL) {
        log_error(logger, "Memoria física: sin memoria para liberar base=%u", base);
        return;
    }
    h->base = base;
    h->tam = tam;
    h->libre = true;

    pthread_mutex_lock(&g_mtx);
    list_add(g_huecos, h);
    fusionar_huecos_libres();
    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## Memoria física liberada: base=%u tam=%u (huecos reordenados/fusionados)", base, tam);
}

uint32_t km_memoria_fisica_total_libre(void) {
    km_memoria_fisica_init();

    pthread_mutex_lock(&g_mtx);
    uint32_t total = 0;
    for (int i = 0; i < list_size(g_huecos); i++) {
        t_hueco *h = list_get(g_huecos, i);
        if (h->libre) {
            total += h->tam;
        }
    }
    pthread_mutex_unlock(&g_mtx);
    return total;
}

uint32_t km_memoria_fisica_mayor_hueco_libre(void) {
    km_memoria_fisica_init();

    pthread_mutex_lock(&g_mtx);
    uint32_t mayor = 0;
    for (int i = 0; i < list_size(g_huecos); i++) {
        t_hueco *h = list_get(g_huecos, i);
        if (h->libre && h->tam > mayor) {
            mayor = h->tam;
        }
    }
    pthread_mutex_unlock(&g_mtx);
    return mayor;
}

void km_memoria_fisica_reconstruir_huecos(uint32_t fin_ocupado, uint32_t total_mem, t_log *logger) {
    km_memoria_fisica_init();

    pthread_mutex_lock(&g_mtx);
    while (!list_is_empty(g_huecos)) {
        t_hueco *h = list_remove(g_huecos, 0);
        free(h);
    }

    if (fin_ocupado < total_mem) {
        t_hueco *libre = malloc(sizeof(t_hueco));
        if (libre != NULL) {
            libre->base = fin_ocupado;
            libre->tam = total_mem - fin_ocupado;
            libre->libre = true;
            list_add(g_huecos, libre);
        }
    }
    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## Memoria física reconstruida: ocupado=[0..%u) libre=[%u..%u)",
             fin_ocupado, fin_ocupado, total_mem);
}

static t_hueco *elegir_hueco_simulado(t_list *huecos, uint32_t tam, const char *estrategia) {
    t_hueco *elegido = NULL;
    bool worst = estrategia != NULL && strcmp(estrategia, "WORST") == 0;

    for (int i = 0; i < list_size(huecos); i++) {
        t_hueco *h = list_get(huecos, i);
        if (!h->libre || h->tam < tam) {
            continue;
        }
        if (elegido == NULL) {
            elegido = h;
            continue;
        }
        if (worst) {
            if (h->tam > elegido->tam) {
                elegido = h;
            }
        } else if (h->tam < elegido->tam) {
            elegido = h;
        }
    }
    return elegido;
}

static bool simular_asignacion(t_list *huecos, uint32_t tam, const char *estrategia) {
    t_hueco *hueco = elegir_hueco_simulado(huecos, tam, estrategia);
    if (hueco == NULL) {
        return false;
    }

    if (hueco->tam == tam) {
        hueco->libre = false;
    } else {
        hueco->base += tam;
        hueco->tam -= tam;
    }
    return true;
}

static t_list *copiar_huecos_libres(void) {
    t_list *copia = list_create();
    for (int i = 0; i < list_size(g_huecos); i++) {
        t_hueco *orig = list_get(g_huecos, i);
        if (!orig->libre) {
            continue;
        }
        t_hueco *h = malloc(sizeof(t_hueco));
        if (h == NULL) {
            list_destroy_and_destroy_elements(copia, free);
            return NULL;
        }
        *h = *orig;
        list_add(copia, h);
    }
    return copia;
}

bool km_memoria_fisica_caben_asignaciones(const uint32_t *tams, uint32_t cant,
                                          const char *estrategia) {
    if (tams == NULL || cant == 0) {
        return true;
    }

    km_memoria_fisica_init();

    pthread_mutex_lock(&g_mtx);
    t_list *huecos = copiar_huecos_libres();
    pthread_mutex_unlock(&g_mtx);

    if (huecos == NULL) {
        return false;
    }

    bool caben = true;
    for (uint32_t i = 0; i < cant; i++) {
        if (!simular_asignacion(huecos, tams[i], estrategia)) {
            caben = false;
            break;
        }
    }

    list_destroy_and_destroy_elements(huecos, free);
    return caben;
}

void km_memoria_fisica_dump_huecos(t_log *logger) {
    km_memoria_fisica_init();
    pthread_mutex_lock(&g_mtx);
    for (int i = 0; i < list_size(g_huecos); i++) {
        t_hueco *h = list_get(g_huecos, i);
        log_info(logger, "##   hueco[%d]: base=%u tam=%u libre=%d", i, h->base, h->tam, h->libre);
    }
    pthread_mutex_unlock(&g_mtx);
}
