#include "atencion_scheduler.h"

#include "contexto_proceso/contexto_proceso.h"
#include "memoria/km_compactacion.h"
#include "memoria/km_memoria_fisica.h"
#include "memoria/km_segmentos.h"
#include "memoria/km_sticks.h"
#include "memoria/km_suspension.h"

#include <utils/protocolos.h>
#include <utils/hello.h>

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void enviar_respuesta_scheduler(int fd, op_code op, t_buffer *resp,
                                       pthread_mutex_t *mtx_envio_sch);

/*
 * Payloads esperados (todos vía enviar_paquete), pid siempre al inicio:
 *
 * OP_COPY_MEM:         pid, tamanio
 * OP_MUTEX_*:          pid, string (nombre mutex)
 * OP_MEM_ALLOC:        pid, id_segmento, tamanio
 * OP_MEM_FREE:         pid, id_segmento
 * OP_SLEEP:            pid, tiempo_ms
 * OP_STDOUT / STDIN:   pid, dir_logica, tamanio
 * OP_CREAR_CONTEXTO / OP_INIT_PROC: pid, string path [, prioridad en INIT_PROC]
 * OP_FINALIZACION:     pid
 */

static t_buffer *recibir_payload_paquete(int fd, t_log *logger) {
    uint32_t size = 0;
    if (recv(fd, &size, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        log_error(logger, "Scheduler: error al recibir tamaño de paquete");
        return NULL;
    }
    t_buffer *buffer = buffer_create(size);
    if (buffer == NULL) {
        log_error(logger, "Scheduler: no se pudo crear buffer (size=%u)", size);
        return NULL;
    }
    if (recv(fd, buffer->stream, size, MSG_WAITALL) <= 0) {
        log_error(logger, "Scheduler: error al recibir payload (size=%u)", size);
        buffer_destroy(buffer);
        return NULL;
    }
    return buffer;
}

static bool leer_pid(t_buffer *buffer, uint32_t *pid, t_log *logger, const char *operacion) {
    if (buffer == NULL || pid == NULL) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < sizeof(uint32_t)) {
        log_error(logger, "%s: payload demasiado corto para pid", operacion);
        return false;
    }
    *pid = buffer_read_uint32(buffer);
    return true;
}

static void log_pendiente(t_log *logger, const char *operacion, uint32_t pid) {
    log_info(logger, "## [%s] pid=%u — recibido (implementación pendiente)", operacion, pid);
}

static bool atender_copy_mem(t_buffer *buffer, t_log *logger) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "COPY_MEM")) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < sizeof(uint32_t)) {
        log_error(logger, "COPY_MEM: falta tamaño en payload (pid=%u)", pid);
        return false;
    }
    uint32_t tamanio = buffer_read_uint32(buffer);
    log_info(logger,
             "## COPY_MEM pid=%u — tamaño=%u bytes (SI→DI, pendiente de memoria física)",
             pid, tamanio);
    log_pendiente(logger, "COPY_MEM", pid);
    return true;
}

static bool atender_mutex(t_buffer *buffer, t_log *logger, const char *operacion) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, operacion)) {
        return false;
    }
    char *nombre = buffer_read_string(buffer);
    if (nombre == NULL) {
        log_error(logger, "%s: falta nombre de mutex (pid=%u)", operacion, pid);
        return false;
    }
    log_info(logger, "## %s pid=%u — mutex=«%s» (pendiente)", operacion, pid, nombre);
    log_pendiente(logger, operacion, pid);
    free(nombre);
    return true;
}

/* Pedidos de MEM_ALLOC que no entraron en memoria: quedan en espera hasta que
 * otra operación (free / finalización / suspensión) libere espacio. Solo se
 * accede desde el hilo de atención del scheduler, por lo que no necesita mutex. */
typedef struct {
    uint32_t pid;
    uint32_t id_segmento;
    uint32_t tamanio;
} t_alloc_pendiente;

static t_list *g_allocs_pendientes = NULL;

/*
 * Intenta asignar y dejar operativo el segmento (memoria física + tabla del
 * proceso + init en el stick) y responde OP_OK_MEM_ALLOC. Devuelve true si lo
 * logró; false si no hay espacio (ni siquiera compactando).
 */
static bool intentar_alloc_segmento(uint32_t pid, uint32_t id_segmento, uint32_t tamanio,
                                    int fd, configKernelMemory *cfg, t_log *logger,
                                    pthread_mutex_t *mtx_envio_sch) {
    uint32_t base_fisica = km_memoria_fisica_asignar(tamanio, cfg->allocationStrategy, logger);
    if (base_fisica == UINT32_MAX &&
        km_memoria_fisica_total_libre() >= tamanio &&
        km_memoria_fisica_mayor_hueco_libre() < tamanio) {
        log_info(logger, "## MEM_ALLOC: fragmentación detectada (libre=%u, mayor_hueco=%u, pedido=%u)",
                 km_memoria_fisica_total_libre(), km_memoria_fisica_mayor_hueco_libre(), tamanio);
        if (km_compactar_memoria(cfg->compactionDelay, logger, fd, mtx_envio_sch) == 0) {
            base_fisica = km_memoria_fisica_asignar(tamanio, cfg->allocationStrategy, logger);
        }
    }
    if (base_fisica == UINT32_MAX) {
        return false;
    }

    if (!km_proceso_registrar_segmento(pid, id_segmento, base_fisica, tamanio,
                                     cfg->segmentMaxSize, logger)) {
        km_memoria_fisica_liberar(base_fisica, tamanio, logger);
        return false;
    }

    /* Reservar el segmento también en el Memory Stick (inicialización en cero). */
    if (km_sticks_rango_valido(base_fisica, tamanio, logger) != 0) {
        km_proceso_liberar_segmento(pid, id_segmento, cfg->allocationStrategy, logger, true);
        return false;
    }

    void *ceros = calloc(1, tamanio);
    if (ceros != NULL) {
        if (km_sticks_escribir_rango(base_fisica, tamanio, ceros, logger) == 0) {
            log_info(logger,
                     "## PID: %u - Segmento %u inicializado en Memory Stick (base_fisica=%u tam=%u)",
                     pid, id_segmento, base_fisica, tamanio);
        } else {
            log_warning(logger,
                        "## PID: %u - Segmento %u creado en KM pero falló init en stick (base=%u)",
                        pid, id_segmento, base_fisica);
        }
        free(ceros);
    }

    uint32_t dir_logica = km_proceso_dir_logica_segmento(pid, id_segmento, cfg->segmentMaxSize);
    log_info(logger,
             "## PID: %u - Segmento Creado %u - Tamaño: %u (dir_logica=%u base_fisica=%u)",
             pid, id_segmento, tamanio, dir_logica, base_fisica);

    t_buffer *resp = buffer_create(sizeof(uint32_t));
    buffer_add_uint32(resp, pid);
    enviar_respuesta_scheduler(fd, OP_OK_MEM_ALLOC, resp, mtx_envio_sch);
    buffer_destroy(resp);

    return true;
}

/*
 * Avisa al scheduler que se liberó memoria principal (para que evalúe
 * des-suspender procesos). El payload es la memoria libre actual en bytes.
 */
static void notificar_memoria_liberada(int fd, t_log *logger, pthread_mutex_t *mtx_envio_sch) {
    int32_t libre = (int32_t)km_memoria_fisica_total_libre();
    t_buffer *resp = buffer_create(sizeof(int32_t));
    buffer_add(resp, &libre, sizeof(int32_t));
    enviar_respuesta_scheduler(fd, OP_NOTIF_MEMORIA, resp, mtx_envio_sch);
    buffer_destroy(resp);
    log_info(logger, "## Notificada memoria liberada al scheduler (libre=%d)", libre);
}

/* Reintenta los MEM_ALLOC en espera; se invoca cada vez que se libera memoria. */
static void km_reintentar_allocs_pendientes(int fd, configKernelMemory *cfg, t_log *logger,
                                            pthread_mutex_t *mtx_envio_sch) {
    if (g_allocs_pendientes == NULL || list_is_empty(g_allocs_pendientes)) {
        return;
    }
    int i = 0;
    while (i < list_size(g_allocs_pendientes)) {
        t_alloc_pendiente *p = list_get(g_allocs_pendientes, i);
        if (km_obtener_proceso(p->pid) == NULL) {
            /* El proceso terminó mientras esperaba memoria: descartar el pedido. */
            list_remove(g_allocs_pendientes, i);
            free(p);
            continue;
        }
        if (intentar_alloc_segmento(p->pid, p->id_segmento, p->tamanio, fd, cfg, logger,
                                    mtx_envio_sch)) {
            log_info(logger, "## MEM_ALLOC pid=%u resuelto tras espera de memoria", p->pid);
            list_remove(g_allocs_pendientes, i);
            free(p);
        } else {
            i++;
        }
    }
}

static bool atender_mem_alloc(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                              pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "MEM_ALLOC")) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < 2 * sizeof(uint32_t)) {
        log_error(logger, "MEM_ALLOC: payload incompleto (pid=%u)", pid);
        return false;
    }
    uint32_t id_segmento = buffer_read_uint32(buffer);
    uint32_t tamanio = buffer_read_uint32(buffer);

    if (km_obtener_proceso(pid) == NULL) {
        log_error(logger, "MEM_ALLOC: proceso pid=%u inexistente", pid);
        return false;
    }

    if (tamanio == 0 || tamanio > cfg->segmentMaxSize) {
        log_error(logger, "MEM_ALLOC: tamaño %u inválido (max=%u) pid=%u",
                  tamanio, cfg->segmentMaxSize, pid);
        return false;
    }

    if (!intentar_alloc_segmento(pid, id_segmento, tamanio, fd, cfg, logger, mtx_envio_sch)) {
        /* No hay espacio ahora: el pedido queda en espera y se avisa al scheduler
         * para que bloquee al proceso y libere la CPU. Se resolverá cuando otra
         * operación libere memoria. */
        if (g_allocs_pendientes == NULL) {
            g_allocs_pendientes = list_create();
        }
        t_alloc_pendiente *p = malloc(sizeof(t_alloc_pendiente));
        p->pid = pid;
        p->id_segmento = id_segmento;
        p->tamanio = tamanio;
        list_add(g_allocs_pendientes, p);

        log_info(logger, "## MEM_ALLOC pid=%u tam=%u sin espacio: queda en espera de memoria",
                 pid, tamanio);

        t_buffer *resp = buffer_create(sizeof(uint32_t));
        buffer_add_uint32(resp, pid);
        enviar_respuesta_scheduler(fd, OP_MEM_ALLOC_ESPERA, resp, mtx_envio_sch);
        buffer_destroy(resp);
    }

    return true;
}

static bool atender_mem_free(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                             pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "MEM_FREE")) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < sizeof(uint32_t)) {
        log_error(logger, "MEM_FREE: falta id_segmento (pid=%u)", pid);
        return false;
    }
    uint32_t id_segmento = buffer_read_uint32(buffer);

    if (!km_proceso_liberar_segmento(pid, id_segmento, cfg->allocationStrategy, logger, true)) {
        return false;
    }

    log_info(logger, "## MEM_FREE OK: pid=%u id_segmento=%u", pid, id_segmento);

    t_buffer *resp = buffer_create(sizeof(uint32_t));
    buffer_add_uint32(resp, pid);
    enviar_respuesta_scheduler(fd, OP_OK_MEM_FREE, resp, mtx_envio_sch);
    buffer_destroy(resp);

    km_reintentar_allocs_pendientes(fd, cfg, logger, mtx_envio_sch);
    notificar_memoria_liberada(fd, logger, mtx_envio_sch);

    return true;
}

static bool atender_sleep(t_buffer *buffer, t_log *logger) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "SLEEP")) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < sizeof(uint32_t)) {
        log_error(logger, "SLEEP: falta tiempo (pid=%u)", pid);
        return false;
    }
    uint32_t tiempo = buffer_read_uint32(buffer);
    log_info(logger, "## SLEEP pid=%u — tiempo=%u ms (pendiente)", pid, tiempo);
    log_pendiente(logger, "SLEEP", pid);
    return true;
}

static bool atender_std_io(t_buffer *buffer, t_log *logger, const char *operacion) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, operacion)) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < 2 * sizeof(uint32_t)) {
        log_error(logger, "%s: payload incompleto (pid=%u)", operacion, pid);
        return false;
    }
    uint32_t dir_logica = buffer_read_uint32(buffer);
    uint32_t tamanio = buffer_read_uint32(buffer);
    log_info(logger,
             "## %s pid=%u — dir_logica=%u tamaño=%u (pendiente)",
             operacion, pid, dir_logica, tamanio);
    log_pendiente(logger, operacion, pid);
    return true;
}

static bool atender_suspender(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                              pthread_mutex_t *mtx_envio_sch);
static bool atender_desuspender(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                                pthread_mutex_t *mtx_envio_sch);

static bool atender_crear_contexto(t_buffer *buffer, configKernelMemory *cfg, t_log *logger,
                                   km_on_contexto_creado_fn on_contexto_creado,
                                   const char *operacion, bool con_prioridad) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, operacion)) {
        return false;
    }
    char *ruta_rel = buffer_read_string(buffer);
    if (ruta_rel == NULL) {
        log_error(logger, "%s: falta path de instrucciones (pid=%u)", operacion, pid);
        return false;
    }

    uint32_t prioridad = 0;
    if (con_prioridad) {
        if ((size_t)(buffer->size - buffer->offset) >= sizeof(uint32_t)) {
            prioridad = buffer_read_uint32(buffer);
        } else {
            log_warning(logger, "%s pid=%u: prioridad no incluida en payload", operacion, pid);
        }
        log_info(logger, "## %s pid=%u — path=«%s» prioridad=%u", operacion, pid, ruta_rel,
                 prioridad);
    } else {
        log_info(logger, "## %s pid=%u — path=«%s»", operacion, pid, ruta_rel);
    }

    t_proceso_km *proc = km_procesar_solicitud_crear_contexto_desde_scheduler(pid, ruta_rel, cfg, logger);
    free(ruta_rel);

    if (proc == NULL) {
        log_error(logger, "%s: no se pudo crear contexto para pid=%u", operacion, pid);
        return false;
    }

    if (on_contexto_creado != NULL) {
        on_contexto_creado(pid, logger);
    }
    return true;
}

static bool atender_finalizacion(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                                 pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "EXIT")) {
        return false;
    }
    km_proceso_finalizar(pid, cfg, logger);
    log_info(logger, "## FINALIZACION OK: pid=%u", pid);

    /* La finalización liberó los segmentos del proceso: reintentar allocs en espera. */
    km_reintentar_allocs_pendientes(fd, cfg, logger, mtx_envio_sch);
    notificar_memoria_liberada(fd, logger, mtx_envio_sch);

    return true;
}

static void enviar_respuesta_scheduler(int fd, op_code op, t_buffer *resp,
                                       pthread_mutex_t *mtx_envio_sch) {
    if (mtx_envio_sch != NULL) {
        pthread_mutex_lock(mtx_envio_sch);
    }
    enviar_paquete(fd, op, resp);
    if (mtx_envio_sch != NULL) {
        pthread_mutex_unlock(mtx_envio_sch);
    }
}

static bool atender_suspender(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                              pthread_mutex_t *mtx_envio_sch) {
    (void)fd;
    (void)mtx_envio_sch;
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "SUSPENDER")) {
        return false;
    }
    if (km_obtener_proceso(pid) == NULL) {
        log_error(logger, "SUSPENDER: proceso pid=%u inexistente", pid);
        return false;
    }
    if (km_proceso_suspender(pid, cfg, logger) != 0) {
        log_error(logger, "SUSPENDER: falló para pid=%u", pid);
        return false;
    }

    /* La suspensión liberó memoria principal: reintentar allocs en espera. */
    km_reintentar_allocs_pendientes(fd, cfg, logger, mtx_envio_sch);
    notificar_memoria_liberada(fd, logger, mtx_envio_sch);

    return true;
}

static void enviar_respuesta_check_espacio(int fd, uint32_t pid, bool cabe,
                                           pthread_mutex_t *mtx_envio_sch) {
    t_buffer *resp = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_uint32(resp, pid);
    buffer_add_uint32(resp, cabe ? 1u : 0u);
    enviar_respuesta_scheduler(fd, OP_RESPUESTA_CHECK_ESPACIO, resp, mtx_envio_sch);
    buffer_destroy(resp);
}

static bool atender_check_espacio_des_suspension(t_buffer *buffer, int fd, configKernelMemory *cfg,
                                                 t_log *logger, pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "CHECK_ESPACIO_DES_SUSPENSION")) {
        return false;
    }

    bool cabe = false;
    if (km_obtener_proceso(pid) == NULL) {
        log_error(logger, "CHECK_ESPACIO_DES_SUSPENSION: proceso pid=%u inexistente", pid);
    } else {
        cabe = km_proceso_puede_desuspender_sin_compactar(pid, cfg, logger);
    }

    enviar_respuesta_check_espacio(fd, pid, cabe, mtx_envio_sch);
    return true;
}

static bool atender_desuspender(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                                pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "DES_SUSPENDER")) {
        return false;
    }
    if (km_obtener_proceso(pid) == NULL) {
        log_error(logger, "DES_SUSPENDER: proceso pid=%u inexistente", pid);
        return false;
    }

    /* Puede fallar sin ser un error de protocolo: entre el CHECK_ESPACIO y esta
     * orden, otro pedido (p.ej. un MEM_ALLOC en espera) pudo ocupar el hueco.
     * Se le responde el resultado al scheduler: si falló, el proceso sigue
     * suspendido y se reintentará cuando vuelva a liberarse memoria. */
    bool exito = km_proceso_desuspender(pid, cfg, logger) == 0;
    if (!exito) {
        log_warning(logger, "DES_SUSPENDER: sin espacio para pid=%u (se reintentará)", pid);
    }

    t_buffer *resp = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_uint32(resp, pid);
    buffer_add_uint32(resp, exito ? 1u : 0u);
    enviar_respuesta_scheduler(fd, OP_RESPUESTA_DES_SUSPENSION, resp, mtx_envio_sch);
    buffer_destroy(resp);

    return true;
}

static bool atender_leer_memoria(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                                 pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "LEER_MEMORIA")) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < 2 * sizeof(uint32_t)) {
        log_error(logger, "LEER_MEMORIA: payload incompleto (pid=%u)", pid);
        return false;
    }

    uint32_t dir_logica = buffer_read_uint32(buffer);
    uint32_t tam = buffer_read_uint32(buffer);

    char *datos = malloc(tam);
    if (datos == NULL) {
        log_error(logger, "LEER_MEMORIA: sin memoria para pid=%u tam=%u", pid, tam);
        return false;
    }

    uint32_t dir_fisica = 0;
    int ok = km_segmentos_traducir(pid, dir_logica, tam, cfg->segmentMaxSize, &dir_fisica, logger);
    if (ok != 0) {
        memset(datos, 0, tam);
    } else if (km_sticks_rango_valido(dir_fisica, tam, logger) != 0) {
        log_error(logger, "LEER_MEMORIA: rango físico inválido pid=%u dir_fisica=%u tam=%u",
                  pid, dir_fisica, tam);
        memset(datos, 0, tam);
    } else {
        log_info(logger, "## PID: %u - Lectura - Dir. Física: %u - Tamaño: %u (dir_logica=%u)",
                 pid, dir_fisica, tam, dir_logica);
        if (km_sticks_leer_rango(dir_fisica, tam, datos, logger) != 0) {
            log_error(logger, "LEER_MEMORIA: fallo al leer del stick (pid=%u dir=%u)", pid, dir_logica);
            memset(datos, 0, tam);
        }
    }

    t_buffer *resp = buffer_create(sizeof(uint32_t) * 2 + tam);
    buffer_add_uint32(resp, pid);
    buffer_add_string(resp, tam, datos);
    free(datos);

    enviar_respuesta_scheduler(fd, OP_RESPUESTA_LECTURA, resp, mtx_envio_sch);
    buffer_destroy(resp);

    log_info(logger, "## OP_LEER_MEMORIA: pid=%u dir=%u tam=%u → respondido", pid, dir_logica, tam);
    return true;
}

static bool atender_escribir_memoria(t_buffer *buffer, int fd, configKernelMemory *cfg, t_log *logger,
                                     pthread_mutex_t *mtx_envio_sch) {
    uint32_t pid = 0;
    if (!leer_pid(buffer, &pid, logger, "ESCRIBIR_MEMORIA")) {
        return false;
    }
    if ((size_t)(buffer->size - buffer->offset) < 2 * sizeof(uint32_t)) {
        log_error(logger, "ESCRIBIR_MEMORIA: payload incompleto (pid=%u)", pid);
        return false;
    }

    uint32_t dir_logica = buffer_read_uint32(buffer);
    uint32_t tam = buffer_read_uint32(buffer);
    if ((size_t)(buffer->size - buffer->offset) < tam) {
        log_error(logger, "ESCRIBIR_MEMORIA: faltan datos (pid=%u tam=%u)", pid, tam);
        return false;
    }

    char *datos = malloc(tam);
    if (datos == NULL) {
        log_error(logger, "ESCRIBIR_MEMORIA: sin memoria para pid=%u tam=%u", pid, tam);
        return false;
    }
    buffer_read(buffer, datos, tam);

    uint32_t dir_fisica = 0;
    int ok = km_segmentos_traducir(pid, dir_logica, tam, cfg->segmentMaxSize, &dir_fisica, logger);
    if (ok == 0 && km_sticks_rango_valido(dir_fisica, tam, logger) == 0) {
        log_info(logger, "## PID: %u - Escritura - Dir. Física: %u - Tamaño: %u (dir_logica=%u)",
                 pid, dir_fisica, tam, dir_logica);
        if (km_sticks_escribir_rango(dir_fisica, tam, datos, logger) != 0) {
            log_error(logger, "ESCRIBIR_MEMORIA: fallo al escribir en stick (pid=%u dir=%u)", pid, dir_logica);
        }
    } else if (ok != 0) {
        log_error(logger, "ESCRIBIR_MEMORIA: SEG_FAULT pid=%u dir_logica=%u", pid, dir_logica);
    } else {
        log_error(logger, "ESCRIBIR_MEMORIA: rango físico inválido pid=%u dir_fisica=%u tam=%u",
                  pid, dir_fisica, tam);
    }
    free(datos);

    t_buffer *resp = buffer_create(sizeof(uint32_t));
    buffer_add_uint32(resp, pid);
    enviar_respuesta_scheduler(fd, OP_OK_ESCRITURA, resp, mtx_envio_sch);
    buffer_destroy(resp);

    log_info(logger, "## OP_ESCRIBIR_MEMORIA: pid=%u dir=%u tam=%u → confirmado", pid, dir_logica, tam);
    return true;
}

static bool procesar_operacion_scheduler(op_code op, t_buffer *buffer, int fd, configKernelMemory *cfg,
                                         t_log *logger, km_on_contexto_creado_fn on_contexto_creado,
                                         pthread_mutex_t *mtx_envio_sch) {
    switch (op) {
    case OP_LEER_MEMORIA:
        return atender_leer_memoria(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_ESCRIBIR_MEMORIA:
        return atender_escribir_memoria(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_COPY_MEM:
        return atender_copy_mem(buffer, logger);
    case OP_MUTEX_CREATE:
        return atender_mutex(buffer, logger, "MUTEX_CREATE");
    case OP_MUTEX_LOCK:
        return atender_mutex(buffer, logger, "MUTEX_LOCK");
    case OP_MUTEX_UNLOCK:
        return atender_mutex(buffer, logger, "MUTEX_UNLOCK");
    case OP_MEM_ALLOC:
        return atender_mem_alloc(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_MEM_FREE:
        return atender_mem_free(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_SLEEP:
        return atender_sleep(buffer, logger);
    case OP_STDOUT:
        return atender_std_io(buffer, logger, "STDOUT");
    case OP_STDIN:
        return atender_std_io(buffer, logger, "STDIN");
    case OP_INIT_PROC:
        return atender_crear_contexto(buffer, cfg, logger, on_contexto_creado, "INIT_PROC", true);
    case OP_CREAR_CONTEXTO_PROCESO:
        return atender_crear_contexto(buffer, cfg, logger, on_contexto_creado,
                                      "CREAR_CONTEXTO_PROCESO", false);
    case OP_FINALIZACION_PROCESO:
        return atender_finalizacion(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_SUSPENDER_PROCESO:
        return atender_suspender(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_CHECK_ESPACIO_DES_SUSPENSION:
        return atender_check_espacio_des_suspension(buffer, fd, cfg, logger, mtx_envio_sch);
    case OP_DES_SUSPENDER_PROCESO:
        return atender_desuspender(buffer, fd, cfg, logger, mtx_envio_sch);
    default:
        log_warning(logger, "Operación desde Kernel Scheduler no soportada (op=%d)", (int)op);
        return false;
    }
}

void km_atencion_scheduler_atender(int fd, configKernelMemory *cfg, t_log *logger,
                                   km_on_contexto_creado_fn on_contexto_creado,
                                   pthread_mutex_t *mtx_envio_sch) {
    while (1) {
        op_code op = 0;
        if (recv(fd, &op, sizeof(op_code), MSG_WAITALL) <= 0) {
            break;
        }

        t_buffer *buffer = recibir_payload_paquete(fd, logger);
        if (buffer == NULL) {
            break;
        }

        if (!procesar_operacion_scheduler(op, buffer, fd, cfg, logger, on_contexto_creado,
                                          mtx_envio_sch)) {
            buffer_destroy(buffer);
            break;
        }

        buffer_destroy(buffer);
    }
}
