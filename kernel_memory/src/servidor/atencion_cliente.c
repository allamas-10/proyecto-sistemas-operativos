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
/** Serializa env?os hacia el scheduler (mismo FD que puede recibir en otro
 * hilo). */
static pthread_mutex_t g_mtx_envio_sch = PTHREAD_MUTEX_INITIALIZER;

static void registrar_scheduler_fd(int fd, t_log *logger) {
  pthread_mutex_lock(&g_mtx_sch);
  if (g_fd_sch >= 0 && g_fd_sch != fd) {
    log_warning(
        logger,
        "Nueva sesi?n de scheduler (FD %d); cerrando la anterior (FD %d)", fd,
        g_fd_sch);
    close(g_fd_sch);
  }
  g_fd_sch = fd;
  pthread_mutex_unlock(&g_mtx_sch);
  log_info(logger,
           "## Kernel Memory: scheduler registrado para notificaciones (FD %d)",
           fd);
}

static void desregistrar_scheduler_fd(int fd, t_log *logger) {
  pthread_mutex_lock(&g_mtx_sch);
  if (g_fd_sch == fd) {
    g_fd_sch = -1;
  }
  pthread_mutex_unlock(&g_mtx_sch);
  log_info(
      logger,
      "## Kernel Memory: scheduler desregistrado de notificaciones (FD %d)",
      fd);
}

static void notificar_memoria_scheduler(int32_t delta_bytes, t_log *logger) {
  pthread_mutex_lock(&g_mtx_sch);
  int sch = g_fd_sch;
  pthread_mutex_unlock(&g_mtx_sch);

  if (sch < 0) {
    log_warning(
        logger,
        "Sin scheduler conectado; se descarta OP_NOTIF_MEMORIA (%" PRId32 ")",
        delta_bytes);
    return;
  }

  t_buffer *buffer = buffer_create(sizeof(int32_t));
  if (buffer == NULL) {
    log_error(logger, "No se pudo crear buffer para OP_NOTIF_MEMORIA");
    return;
  }
  buffer_add(buffer, &delta_bytes, sizeof(int32_t));

  pthread_mutex_lock(&g_mtx_envio_sch);
  enviar_paquete(sch, OP_NOTIF_MEMORIA, buffer);
  pthread_mutex_unlock(&g_mtx_envio_sch);
  buffer_destroy(buffer);

  log_info(logger,
           "## OP_NOTIF_MEMORIA enviada al scheduler: %" PRId32 " bytes",
           delta_bytes);
}

static void notificar_contexto_creado_scheduler(uint32_t pid, t_log *logger) {
  pthread_mutex_lock(&g_mtx_sch);
  int sch = g_fd_sch;
  pthread_mutex_unlock(&g_mtx_sch);

  if (sch < 0) {
    log_warning(logger,
                "Sin scheduler conectado; se descarta OP_NOTIF_CONTEXTO_CREADO (pid=%u)",
                pid);
    return;
  }

  t_buffer *buffer = buffer_create(sizeof(uint32_t));
  if (buffer == NULL) {
    log_error(logger, "No se pudo crear buffer para OP_NOTIF_CONTEXTO_CREADO");
    return;
  }
  buffer_add_uint32(buffer, pid);

  pthread_mutex_lock(&g_mtx_envio_sch);
  enviar_paquete(sch, OP_NOTIF_CONTEXTO_CREADO, buffer);
  pthread_mutex_unlock(&g_mtx_envio_sch);
  buffer_destroy(buffer);

  log_info(logger,
           "## OP_NOTIF_CONTEXTO_CREADO enviada al scheduler: pid=%u", pid);
}

static int32_t positivo_mem_stick(uint32_t mem_bytes, t_log *logger) {
  if (mem_bytes > (uint32_t)INT32_MAX) {
    log_warning(logger, "Memoria del stick > INT32_MAX; se notifica %" PRId32,
                INT32_MAX);
    return INT32_MAX;
  }
  return (int32_t)mem_bytes;
}

static int32_t negativo_mem_stick(uint32_t mem_bytes, t_log *logger) {
  if (mem_bytes > (uint32_t)INT32_MAX) {
    log_warning(logger, "Memoria a liberar > INT32_MAX; se notifica %" PRId32,
                INT32_MIN);
    return INT32_MIN;
  }
  return -(int32_t)mem_bytes;
}

static void atender_cpu(int fd, t_log *logger) {
  while (1) {
    op_code cod_op = 0;
    if (recv(fd, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0) {
      break;
    }

    /*if (cod_op == OP_PCB) {
      uint32_t size = 0;
      if (recv(fd, &size, sizeof(size), MSG_WAITALL) <= 0) {
        break;
      }
      t_buffer *buf = buffer_create(size);
      if (buf == NULL) {
        log_error(logger, "buffer_create fall? al recibir PCB");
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
        free(pcb);
      }
      continue;
    }*/

    if (cod_op == OP_FETCH_INSTRUCCION) {
      uint32_t pid = 0;
      uint32_t pc = 0;
      if (recibir_uint32(fd, &pid) != 0 || recibir_uint32(fd, &pc) != 0) {
        log_error(logger, "FETCH: error al recibir pid/pc");
        break;
      }

      uint32_t delay = km_get_instruction_delay_ms();
      if (delay > 0) {
        usleep((useconds_t)delay * 1000U);
      }

      const char *linea = km_fetch_instruccion_linea(pid, pc, logger);
      if (enviar_respuesta_fetch_instruccion(fd, linea) != 0) {
        log_error(logger, "FETCH: error al enviar instrucci?n (pid=%u pc=%u)", pid, pc);
        break;
      }
      continue;
    }

    log_warning(logger,
                "Operaci?n desconocida desde CPU (cod=%d); cierro conexi?n",
                (int)cod_op);
    break;
  }

  log_info(logger, "CPU desconectada (FD %d)", fd);
  close(fd);
}

static void drenar_socket_hasta_cierre(int fd) {
  while (1) {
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

static void atender_kernel_scheduler(int fd, t_log *logger,
                                     configKernelMemory *cfg) {
  registrar_scheduler_fd(fd, logger);

  while (1) {
    op_code op;
    if (recv(fd, &op, sizeof(op_code), MSG_WAITALL) <= 0) {
      break;
    }

    if (op == OP_CREAR_CONTEXTO_PROCESO) {
      uint32_t size = 0;
      if (recv(fd, &size, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        log_error(logger, "Error al recibir size de OP_CREAR_CONTEXTO_PROCESO");
        break;
      }

      t_buffer *buffer = buffer_create(size);
      if (buffer == NULL) {
        log_error(logger,
                  "No se pudo crear buffer para OP_CREAR_CONTEXTO_PROCESO");
        break;
      }
      if (recv(fd, buffer->stream, size, MSG_WAITALL) <= 0) {
        buffer_destroy(buffer);
        log_error(logger,
                  "Error al recibir payload de OP_CREAR_CONTEXTO_PROCESO");
        break;
      }

      uint32_t pid = buffer_read_uint32(buffer);
      char *ruta_rel = buffer_read_string(buffer);
      buffer_destroy(buffer);

      t_ctx *ctx = km_procesar_solicitud_crear_contexto_desde_scheduler(
          pid, ruta_rel, cfg, logger);
      free(ruta_rel);

      if (ctx == NULL) {
        log_error(logger, "No se pudo crear contexto para pid=%u", pid);
      } else {
        notificar_contexto_creado_scheduler(pid, logger);
      }
      continue;
    }

    log_warning(
        logger,
        "Operaci?n desde Kernel Scheduler no soportada (op=%d); cierro sesi?n",
        (int)op);
    break;
  }

  desregistrar_scheduler_fd(fd, logger);
  log_info(logger, "Kernel Scheduler desconectado (FD %d)", fd);
  close(fd);
}

static void atender_memory_stick_hasta_desconexion(int fd, t_log *logger,
                                                   uint32_t mem_bytes) {
  drenar_socket_hasta_cierre(fd);
  notificar_memoria_scheduler(negativo_mem_stick(mem_bytes, logger), logger);
  log_info(
      logger,
      "## Memory Stick desconectado (FD %d); notificada liberaci?n de %" PRIu32
      " bytes",
      fd, mem_bytes);
  close(fd);
}

void km_procesar_conexion_cliente(int fd, t_log *logger,
                                  configKernelMemory *cfg) {
  op_code op = 0;
  if (recv(fd, &op, sizeof(op_code), MSG_WAITALL) <= 0) {
    log_error(logger, "Handshake inv?lido o conexi?n cerrada (FD %d)", fd);
    close(fd);
    return;
  }

  int32_t ack = 0;
  if (send(fd, &ack, sizeof(int32_t), 0) <= 0) {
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
      log_error(logger,
                "Sin configuraci?n cargada; no se puede atender al scheduler");
      close(fd);
      return;
    }
    atender_kernel_scheduler(fd, logger, cfg);
    break;

  case OP_STICK: {
    uint32_t mem_bytes = 0;
    if (recv(fd, &mem_bytes, sizeof(uint32_t), MSG_WAITALL) <= 0) {
      log_error(logger,
                "Memory Stick: no se pudo leer cantidad de memoria (FD %d)",
                fd);
      close(fd);
      return;
    }
    log_info(logger, "## Memory Stick conectado (FD %d), aporta %u bytes", fd,
             mem_bytes);
    notificar_memoria_scheduler(positivo_mem_stick(mem_bytes, logger), logger);
    atender_memory_stick_hasta_desconexion(fd, logger, mem_bytes);
    break;
  }

  case OP_SWAP:
    log_info(logger, "## SWAP conectado (FD %d)", fd);
    bucle_hasta_cierre(fd, logger, "SWAP");
    break;

  default:
    log_warning(
        logger,
        "Handshake con c?digo de operaci?n desconocido (%d); cierro (FD %d)",
        (int)op, fd);
    close(fd);
    break;
  }
}
