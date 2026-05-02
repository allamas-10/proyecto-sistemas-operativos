#include "atencion_cliente.h"

#include "atencion_cpu/atencion_cpu.h"
#include "contexto_proceso/contexto_proceso.h"

#include <utils/hello.h>
#include <utils/protocolos.h>

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int g_fd_sch = -1;
static pthread_mutex_t g_mtx_sch = PTHREAD_MUTEX_INITIALIZER;
/** Serializa envíos hacia el scheduler (mismo FD que puede recibir en otro hilo). */
static pthread_mutex_t g_mtx_envio_sch = PTHREAD_MUTEX_INITIALIZER;

static void registrar_scheduler_fd(int fd, t_log *logger) {
    pthread_mutex_lock(&g_mtx_sch);
    if (g_fd_sch >= 0 && g_fd_sch != fd) {
        log_warning(logger, "Nueva sesión de scheduler (FD %d); cerrando la anterior (FD %d)", fd, g_fd_sch);
        close(g_fd_sch);
    }
    g_fd_sch = fd;
    pthread_mutex_unlock(&g_mtx_sch);
    log_info(logger, "## Kernel Memory: scheduler registrado para notificaciones (FD %d)", fd);
}

static void desregistrar_scheduler_fd(int fd, t_log *logger) {
    pthread_mutex_lock(&g_mtx_sch);
    if (g_fd_sch == fd) {
        g_fd_sch = -1;
    }
    pthread_mutex_unlock(&g_mtx_sch);
    log_info(logger, "## Kernel Memory: scheduler desregistrado de notificaciones (FD %d)", fd);
}

/**
 * Envía `OP_NOTIF_MEMORIA` + delta con `enviar_cod_op` / `enviar_int32` de utils (internamente `send`).
 * El scheduler aún no consume estos mensajes.
 */
static void notificar_memoria_scheduler(int32_t delta_bytes, t_log *logger) {
    pthread_mutex_lock(&g_mtx_sch);
    int sch = g_fd_sch;
    pthread_mutex_unlock(&g_mtx_sch);

    if (sch < 0) {
        log_warning(logger, "Sin scheduler conectado; se descarta OP_NOTIF_MEMORIA (%" PRId32 ")", delta_bytes);
        return;
    }

    pthread_mutex_lock(&g_mtx_envio_sch);
    if (enviar_cod_op(sch, OP_NOTIF_MEMORIA) != 0) {
        log_error(logger, "No se pudo enviar OP_NOTIF_MEMORIA al scheduler");
        pthread_mutex_unlock(&g_mtx_envio_sch);
        return;
    }
    if (enviar_int32(sch, delta_bytes) != 0) {
        log_error(logger, "No se pudo enviar delta de memoria al scheduler");
        pthread_mutex_unlock(&g_mtx_envio_sch);
        return;
    }
    pthread_mutex_unlock(&g_mtx_envio_sch);

    log_info(logger, "## OP_NOTIF_MEMORIA enviada al scheduler: %" PRId32 " bytes", delta_bytes);
}

static int32_t positivo_mem_stick(uint32_t mem_bytes, t_log *logger) {
    if (mem_bytes > (uint32_t)INT32_MAX) {
        log_warning(logger, "Memoria del stick > INT32_MAX; se notifica %" PRId32, INT32_MAX);
        return INT32_MAX;
    }
    return (int32_t)mem_bytes;
}

static int32_t negativo_mem_stick(uint32_t mem_bytes, t_log *logger) {
    if (mem_bytes > (uint32_t)INT32_MAX) {
        log_warning(logger, "Memoria a liberar > INT32_MAX; se notifica %" PRId32, INT32_MIN);
        return INT32_MIN;
    }
    return -(int32_t)mem_bytes;
}

static void atender_cpu(int fd, t_log *logger) {
    for (;;) {
        uint8_t cod8 = 0;
        ssize_t n = recv(fd, &cod8, sizeof(cod8), MSG_WAITALL);
        if (n <= 0) {
            break;
        }

        if (cod8 == (uint8_t)OP_PCB) {
            uint32_t size = 0;
            if (recv(fd, &size, sizeof(size), MSG_WAITALL) <= 0) {
                break;
            }
            t_buffer *buf = buffer_create(size);
            if (buf == NULL) {
                log_error(logger, "buffer_create falló al recibir PCB");
                break;
            }
            if (recv(fd, buf->stream, size, MSG_WAITALL) <= 0) {
                buffer_destroy(buf);
                break;
            }
            t_pcb *pcb = pcb_deserializar(buf);
            buffer_destroy(buf);
            if (pcb != NULL) {
                km_atencion_cpu_procesar_pcb(pcb, logger);
            }
            continue;
        }

        log_warning(logger, "Operación desconocida desde CPU (cod=%u); cierro conexión", (unsigned)cod8);
        break;
    }

    log_info(logger, "CPU desconectada (FD %d)", fd);
    close(fd);
}

static void drenar_socket_hasta_cierre(int fd) {
    for (;;) {
        char tmp[256];
        ssize_t r = recv(fd, tmp, sizeof(tmp), 0);
        if (r <= 0) {
            break;
        }
    }
}

static void bucle_hasta_cierre(int fd, t_log *logger, const char *rol) {
    drenar_socket_hasta_cierre(fd);
    log_info(logger, "%s desconectado (FD %d)", rol, fd);
    close(fd);
}

static void atender_kernel_scheduler(int fd, t_log *logger, t_config *cfg) {
    registrar_scheduler_fd(fd, logger);

    for (;;) {
        op_code op;
        ssize_t n = recv(fd, &op, sizeof(op), MSG_WAITALL);
        if (n <= 0) {
            break;
        }

        if (op == OP_CREAR_CONTEXTO_PROCESO) {
            uint32_t pid = 0;
            char *ruta_rel = NULL;
            if (recibir_crear_contexto_proceso_payload(fd, &pid, &ruta_rel) != 0) {
                log_error(logger, "Error al recibir payload de OP_CREAR_CONTEXTO_PROCESO");
                break;
            }

            t_pcb *pcb = km_procesar_solicitud_crear_contexto_desde_scheduler(pid, ruta_rel, cfg, logger);
            free(ruta_rel);

            if (pcb != NULL) {
                km_destruir_contexto_proceso(pcb);
            }
            continue;
        }

        log_warning(logger, "Operación desde Kernel Scheduler no soportada (op=%d); cierro sesión", (int)op);
        break;
    }

    desregistrar_scheduler_fd(fd, logger);
    log_info(logger, "Kernel Scheduler desconectado (FD %d)", fd);
    close(fd);
}

static void atender_memory_stick_hasta_desconexion(int fd, t_log *logger, uint32_t mem_bytes) {
    drenar_socket_hasta_cierre(fd);
    notificar_memoria_scheduler(negativo_mem_stick(mem_bytes, logger), logger);
    log_info(logger, "## Memory Stick desconectado (FD %d); notificada liberación de %" PRIu32 " bytes", fd,
             mem_bytes);
    close(fd);
}

void km_procesar_conexion_cliente(int fd, t_log *logger, t_config *cfg) {
    op_code op = recibir_handshake(fd);
    if (op == OP_HANDSHAKE_INVALID) {
        log_error(logger, "Handshake inválido o conexión cerrada (FD %d)", fd);
        close(fd);
        return;
    }

    if (enviar_ack(fd, 0) != 0) {
        log_error(logger, "No se pudo enviar ACK de handshake (FD %d)", fd);
        close(fd);
        return;
    }

    switch (op) {
        case OP_CPU:
            log_info(logger, "## CPU conectada (FD %d)", fd);
            atender_cpu(fd, logger);
            break;

        case OP_SCH:
            log_info(logger, "## Kernel Scheduler conectado (FD %d)", fd);
            if (cfg == NULL) {
                log_error(logger, "Sin configuración cargada; no se puede atender al scheduler");
                close(fd);
                return;
            }
            atender_kernel_scheduler(fd, logger, cfg);
            break;

        case OP_STICK: {
            uint32_t mem_bytes = 0;
            if (recibir_uint32(fd, &mem_bytes) != 0) {
                log_error(logger, "Memory Stick: no se pudo leer cantidad de memoria (FD %d)", fd);
                close(fd);
                return;
            }
            log_info(logger, "## Memory Stick conectado (FD %d), aporta %u bytes", fd, mem_bytes);
            notificar_memoria_scheduler(positivo_mem_stick(mem_bytes, logger), logger);
            atender_memory_stick_hasta_desconexion(fd, logger, mem_bytes);
            break;
        }

        case OP_SWAP:
            log_info(logger, "## SWAP conectado (FD %d)", fd);
            bucle_hasta_cierre(fd, logger, "SWAP");
            break;

        default:
            log_warning(logger, "Handshake con código de operación desconocido (%d); cierro (FD %d)", (int)op, fd);
            close(fd);
            break;
    }
}
