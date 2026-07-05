#include "km_swap.h"

#include <utils/hello.h>
#include <utils/protocolos.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int g_fd_swap = -1;
static uint32_t g_tam_swap = 0;
static uint32_t g_tam_bloque = 0;
static uint32_t g_total_bloques = 0;
static bool *g_bitmap = NULL;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

void km_swap_init(void) {
    /* lazy init en registrar */
}

static int recibir_respuesta_swap(op_code *out_op, t_buffer **out_payload) {
    if (g_fd_swap < 0) {
        return -1;
    }
    op_code op = 0;
    if (recv(g_fd_swap, &op, sizeof(op_code), MSG_WAITALL) <= 0) {
        return -1;
    }
    uint32_t size = 0;
    if (recv(g_fd_swap, &size, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return -1;
    }
    t_buffer *payload = buffer_create(size);
    if (payload == NULL) {
        return -1;
    }
    if (size > 0 && recv(g_fd_swap, payload->stream, size, MSG_WAITALL) <= 0) {
        buffer_destroy(payload);
        return -1;
    }
    *out_op = op;
    *out_payload = payload;
    return 0;
}

int km_swap_registrar(int fd, uint32_t tam_swap, uint32_t tam_bloque, t_log *logger) {
    if (tam_bloque == 0 || tam_swap == 0 || tam_swap % tam_bloque != 0) {
        log_error(logger, "SWAP: parámetros inválidos tam=%u bloque=%u", tam_swap, tam_bloque);
        return -1;
    }

    pthread_mutex_lock(&g_mtx);
    if (g_fd_swap >= 0) {
        log_warning(logger, "SWAP: reemplazando conexión anterior (FD %d)", g_fd_swap);
        close(g_fd_swap);
    }
    g_fd_swap = fd;
    g_tam_swap = tam_swap;
    g_tam_bloque = tam_bloque;
    g_total_bloques = tam_swap / tam_bloque;

    free(g_bitmap);
    g_bitmap = calloc(g_total_bloques, sizeof(bool));
    if (g_bitmap == NULL) {
        close(g_fd_swap);
        g_fd_swap = -1;
        pthread_mutex_unlock(&g_mtx);
        return -1;
    }

    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## SWAP registrado: %u bytes, bloque=%u, total_bloques=%u",
             tam_swap, tam_bloque, g_total_bloques);
    return 0;
}

void km_swap_desregistrar(t_log *logger) {
    pthread_mutex_lock(&g_mtx);
    if (g_fd_swap >= 0) {
        close(g_fd_swap);
        g_fd_swap = -1;
    }
    free(g_bitmap);
    g_bitmap = NULL;
    g_total_bloques = 0;
    g_tam_swap = 0;
    g_tam_bloque = 0;
    pthread_mutex_unlock(&g_mtx);
    log_info(logger, "## SWAP desregistrado");
}

bool km_swap_disponible(void) {
    pthread_mutex_lock(&g_mtx);
    bool ok = g_fd_swap >= 0 && g_bitmap != NULL;
    pthread_mutex_unlock(&g_mtx);
    return ok;
}

uint32_t km_swap_tam_bloque(void) {
    return g_tam_bloque;
}

uint32_t km_swap_total_bloques(void) {
    return g_total_bloques;
}

uint32_t km_swap_asignar_bloques(uint32_t cant, t_log *logger) {
    if (cant == 0) {
        return UINT32_MAX;
    }

    pthread_mutex_lock(&g_mtx);
    if (g_bitmap == NULL || cant > g_total_bloques) {
        pthread_mutex_unlock(&g_mtx);
        return UINT32_MAX;
    }

    uint32_t primer = UINT32_MAX;
    for (uint32_t i = 0; i + cant <= g_total_bloques; i++) {
        bool libre = true;
        for (uint32_t j = 0; j < cant; j++) {
            if (g_bitmap[i + j]) {
                libre = false;
                break;
            }
        }
        if (libre) {
            for (uint32_t j = 0; j < cant; j++) {
                g_bitmap[i + j] = true;
            }
            primer = i;
            break;
        }
    }
    pthread_mutex_unlock(&g_mtx);

    if (primer == UINT32_MAX) {
        log_error(logger, "SWAP: sin espacio para %u bloques consecutivos", cant);
    } else {
        log_info(logger, "## SWAP: asignados bloques [%u..%u)", primer, primer + cant);
    }
    return primer;
}

void km_swap_liberar_bloques(uint32_t primer_bloque, uint32_t cant, t_log *logger) {
    pthread_mutex_lock(&g_mtx);
    if (g_bitmap == NULL) {
        pthread_mutex_unlock(&g_mtx);
        return;
    }
    for (uint32_t i = 0; i < cant && primer_bloque + i < g_total_bloques; i++) {
        g_bitmap[primer_bloque + i] = false;
    }
    pthread_mutex_unlock(&g_mtx);
    log_info(logger, "## SWAP: liberados bloques [%u..%u)", primer_bloque, primer_bloque + cant);
}

int km_swap_leer_bloque(uint32_t nro_bloque, void *out, t_log *logger) {
    if (out == NULL || g_tam_bloque == 0) {
        return -1;
    }

    pthread_mutex_lock(&g_mtx);
    if (g_fd_swap < 0) {
        pthread_mutex_unlock(&g_mtx);
        return -1;
    }

    t_buffer *req = buffer_create(sizeof(uint32_t));
    buffer_add_uint32(req, nro_bloque);
    enviar_paquete(g_fd_swap, OP_SWAP_LEER_BLOQUE, req);
    buffer_destroy(req);

    op_code op = 0;
    t_buffer *resp = NULL;
    int rc = recibir_respuesta_swap(&op, &resp);
    pthread_mutex_unlock(&g_mtx);

    if (rc != 0 || op != OP_SWAP_LEER_BLOQUE || resp == NULL) {
        log_error(logger, "SWAP: fallo lectura bloque %u (op=%d)", nro_bloque, (int)op);
        if (resp != NULL) {
            buffer_destroy(resp);
        }
        return -1;
    }

    uint32_t copiar = resp->size < g_tam_bloque ? resp->size : g_tam_bloque;
    memcpy(out, resp->stream, copiar);
    if (copiar < g_tam_bloque) {
        memset((char *)out + copiar, 0, g_tam_bloque - copiar);
    }
    buffer_destroy(resp);
    return 0;
}

int km_swap_escribir_bloque(uint32_t nro_bloque, const void *data, uint32_t tam, t_log *logger) {
    if (data == NULL || tam == 0 || tam > g_tam_bloque) {
        return -1;
    }

    pthread_mutex_lock(&g_mtx);
    if (g_fd_swap < 0) {
        pthread_mutex_unlock(&g_mtx);
        return -1;
    }

    t_buffer *req = buffer_create(sizeof(uint32_t) * 2 + tam);
    buffer_add_uint32(req, nro_bloque);
    buffer_add_uint32(req, tam);
    buffer_add(req, (void *)data, tam);
    enviar_paquete(g_fd_swap, OP_SWAP_ESCRIBIR_BLOQUE, req);
    buffer_destroy(req);

    op_code op = 0;
    t_buffer *resp = NULL;
    int rc = recibir_respuesta_swap(&op, &resp);
    pthread_mutex_unlock(&g_mtx);

    if (resp != NULL) {
        buffer_destroy(resp);
    }

    if (rc != 0 || op != OP_SWAP_OK) {
        log_error(logger, "SWAP: fallo escritura bloque %u (op=%d)", nro_bloque, (int)op);
        return -1;
    }
    return 0;
}
