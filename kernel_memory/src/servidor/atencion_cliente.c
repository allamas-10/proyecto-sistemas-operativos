#include "atencion_cliente.h"

#include "contexto_proceso/contexto_proceso.h"

#include <utils/hello.h>
#include <utils/protocolos.h>

#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint64_t g_mock_memoria_total_bytes = 0;
static pthread_mutex_t g_mock_mem_mtx = PTHREAD_MUTEX_INITIALIZER;

/** Mock: el scheduler no recibe tráfico real; solo se registra en log. */
static void mock_scheduler_conectado(int fd, t_log *logger) {
    log_info(logger, "## (mock) Kernel Memory: Kernel Scheduler conectado (FD %d) — sin envío real al planificador",
             fd);
}

/**
 * Mock: en lugar de enviar `OP_STICK_MEM_ADDED` por socket al scheduler,
 * acumula bytes y lo deja trazado en log (reemplazo temporal del canal KM→SCH).
 */
static void mock_notificar_memoria_al_scheduler(uint32_t bytes, t_log *logger) {
    pthread_mutex_lock(&g_mock_mem_mtx);
    g_mock_memoria_total_bytes += (uint64_t)bytes;
    uint64_t total = g_mock_memoria_total_bytes;
    pthread_mutex_unlock(&g_mock_mem_mtx);

    log_info(logger,
             "## (mock) Kernel Memory: se notificaría al scheduler memoria extra de %" PRIu32
             " bytes (total acumulado mock: %" PRIu64 ")",
             bytes, total);
}

/** Mock: al desconectar el stick, resta su aporte del total (nunca baja de 0). */
static void mock_memory_stick_desconectado(int fd, uint32_t bytes, t_log *logger) {
    pthread_mutex_lock(&g_mock_mem_mtx);
    uint64_t antes = g_mock_memoria_total_bytes;
    if (antes >= (uint64_t)bytes) {
        g_mock_memoria_total_bytes = antes - (uint64_t)bytes;
    } else {
        log_warning(logger, "(mock) Total mock (%" PRIu64 ") menor que bytes a restar (%" PRIu32 "); se deja en 0",
                    antes, bytes);
        g_mock_memoria_total_bytes = 0;
    }
    uint64_t total = g_mock_memoria_total_bytes;
    pthread_mutex_unlock(&g_mock_mem_mtx);

    log_info(logger,
             "## Memory Stick desconectado (FD %d): se liberan %" PRIu32
             " bytes del total mock (total ahora: %" PRIu64 ")",
             fd, bytes, total);
}

/** `enviar_pcb` serializa `cod_op` como 1 byte + uint32 size + stream. */
static void atender_cpu_mock(int fd, t_log *logger) {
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
                log_info(logger, "## (mock) PCB recibido desde CPU: pid=%u estado=%d prioridad=%u", pcb->pid,
                         (int)pcb->estado, pcb->prioridad);
                free(pcb);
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

/**
 * Tras handshake OP_SCH: recibe mensajes del planificador.
 * Hoy: `OP_CREAR_CONTEXTO_PROCESO` (PID + ruta relativa al base configurado).
 */
static void atender_kernel_scheduler(int fd, t_log *logger, t_config *cfg) {
    mock_scheduler_conectado(fd, logger);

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

    log_info(logger, "Kernel Scheduler desconectado (FD %d)", fd);
    close(fd);
}

/** Sesión Memory Stick: al cerrar el socket resta la memoria aportada del mock. */
static void atender_memory_stick_hasta_desconexion(int fd, t_log *logger, uint32_t mem_bytes) {
    drenar_socket_hasta_cierre(fd);
    mock_memory_stick_desconectado(fd, mem_bytes, logger);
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
            atender_cpu_mock(fd, logger);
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
            mock_notificar_memoria_al_scheduler(mem_bytes, logger);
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
