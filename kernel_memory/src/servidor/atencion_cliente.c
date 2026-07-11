#include "atencion_cliente.h"

#include "atencion_cpu/atencion_cpu.h"
#include "atencion_scheduler/atencion_scheduler.h"
#include "contexto_proceso/contexto_proceso.h"
#include "memoria/km_memoria_fisica.h"
#include "memoria/km_sticks.h"
#include "memoria/km_segmentos.h"
#include "memoria/km_swap.h"

#include <utils/hello.h>
#include <utils/protocolos.h>

#include <arpa/inet.h>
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

static void notificar_bsod_scheduler(t_log *logger) {
  pthread_mutex_lock(&g_mtx_sch);
  int sch = g_fd_sch;
  pthread_mutex_unlock(&g_mtx_sch);

  if (sch < 0) {
    log_warning(logger, "Sin scheduler conectado; se descarta OP_NOTIF_BSOD");
    return;
  }

  /* Solo op_code: el hilo de escucha del SCH no espera payload en OP_NOTIF_BSOD. */
  pthread_mutex_lock(&g_mtx_envio_sch);
  int ok = enviar_cod_op(sch, OP_NOTIF_BSOD);
  pthread_mutex_unlock(&g_mtx_envio_sch);

  if (ok == 0) {
    log_error(logger,
              "## Corrupción de memoria detectada - OP_NOTIF_BSOD enviada al Kernel Scheduler");
  } else {
    log_error(logger, "## No se pudo enviar OP_NOTIF_BSOD al Kernel Scheduler");
  }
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

static void atender_cpu(int fd, t_log *logger, configKernelMemory *cfg) {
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

    if (cod_op == OP_CPU_PIDE_CONTEXTO) {
      uint32_t pid = 0;
      if (recibir_uint32(fd, &pid) != 0) {
        log_error(logger, "CPU_PIDE_CONTEXTO: error al recibir pid");
        break;
      }
      t_ctx *ctx = km_obtener_contexto(pid);
      if (ctx == NULL) {
        log_error(logger, "CPU_PIDE_CONTEXTO: no existe contexto para pid=%u", pid);
        uint32_t size = 0;
        enviar_uint32(fd, size);
        continue;
      }
      uint32_t size = sizeof(t_registros);
      if (enviar_uint32(fd, size) != 0 ||
          send(fd, &ctx->registros, sizeof(t_registros), 0) <= 0) {
        log_error(logger, "CPU_PIDE_CONTEXTO: error al enviar registros (pid=%u)", pid);
        break;
      }
      log_info(logger, "## Contexto enviado a CPU: pid=%u PC=%u", pid, ctx->registros.PC);
      continue;
    }

    if (cod_op == OP_CPU_ACTUALIZA_CONTEXTO) {
      uint32_t pid = 0;
      if (recibir_uint32(fd, &pid) != 0) {
        log_error(logger, "CPU_ACTUALIZA_CONTEXTO: error al recibir pid");
        break;
      }
      t_registros regs;
      if (recv(fd, &regs, sizeof(t_registros), MSG_WAITALL) <= 0) {
        log_error(logger, "CPU_ACTUALIZA_CONTEXTO: error al recibir registros");
        break;
      }
      km_actualizar_registros_contexto(pid, regs, logger);
      int32_t ack = 0;
      if (send(fd, &ack, sizeof(int32_t), 0) <= 0) {
        log_error(logger, "CPU_ACTUALIZA_CONTEXTO: error al enviar ACK");
        break;
      }
      continue;
    }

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

    if (cod_op == OP_TRADUCIR_DIRECCION) {
      uint32_t pid = 0, dir_logica = 0, tam = 0;
      if (recibir_uint32(fd, &pid) != 0 || recibir_uint32(fd, &dir_logica) != 0 ||
          recibir_uint32(fd, &tam) != 0) {
        log_error(logger, "TRADUCIR_DIRECCION: error al recibir parámetros");
        break;
      }

      if (km_atencion_cpu_responder_traduccion(fd, pid, dir_logica, tam,
                                               cfg->segmentMaxSize, logger) != 0) {
        log_error(logger, "TRADUCIR_DIRECCION: error al enviar respuesta (pid=%u)", pid);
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

static void atender_kernel_scheduler(int fd, t_log *logger,
                                     configKernelMemory *cfg) {
  registrar_scheduler_fd(fd, logger);
  km_atencion_scheduler_atender(fd, cfg, logger, notificar_contexto_creado_scheduler,
                                &g_mtx_envio_sch);
  desregistrar_scheduler_fd(fd, logger);
  log_info(logger, "Kernel Scheduler desconectado (FD %d)", fd);
  close(fd);
}

static void atender_memory_stick_hasta_desconexion(int fd, t_log *logger,
                                                   uint32_t mem_bytes,
                                                   uint32_t stick_base) {
  drenar_socket_hasta_cierre(fd);
  km_memoria_fisica_desregistrar_stick(stick_base, mem_bytes, logger);
  km_sticks_desregistrar(stick_base, logger);

  /* Desconexión de un stick en ejecución = corrupción de memoria (enunciado).
   * Se notifica BSOD al Scheduler para que finalice todos los procesos y baje. */
  log_error(logger,
            "## Memory Stick desconectado (FD %d); liberados %" PRIu32
            " bytes — corrupción de memoria",
            fd, mem_bytes);
  notificar_bsod_scheduler(logger);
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
  case OP_CPU: {
    uint32_t cpu_id_numerico = 0;
    recv(fd, &cpu_id_numerico, sizeof(uint32_t), MSG_WAITALL);
    log_info(logger, "## CPU %u Conectada", cpu_id_numerico);
    atender_cpu(fd, logger, cfg);
    break;
  }

  case OP_SCH:
    log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %d", fd);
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
      log_error(logger, "Memory Stick: no se pudo leer tamaño (FD %d)", fd);
      close(fd);
      return;
    }
    uint32_t listen_port = 0;
    if (recv(fd, &listen_port, sizeof(uint32_t), MSG_WAITALL) <= 0) {
      log_error(logger, "Memory Stick: no se pudo leer listen_port (FD %d)", fd);
      close(fd);
      return;
    }

    /* Obtener IP del peer */
    struct sockaddr_in peer;
    socklen_t peer_len = sizeof(peer);
    char peer_ip[INET_ADDRSTRLEN] = "127.0.0.1";
    if (getpeername(fd, (struct sockaddr *)&peer, &peer_len) == 0) {
      inet_ntop(AF_INET, &peer.sin_addr, peer_ip, sizeof(peer_ip));
    }

    uint32_t stick_base = km_sticks_registrar(mem_bytes, listen_port, peer_ip, logger);
    km_memoria_fisica_registrar_stick(stick_base, mem_bytes, logger);

    log_info(logger, "## Memory Stick de %u bytes Conectada (FD %d): %s:%u base_fisica=%u",
             mem_bytes, fd, peer_ip, listen_port, stick_base);

    notificar_memoria_scheduler(positivo_mem_stick(mem_bytes, logger), logger);
    atender_memory_stick_hasta_desconexion(fd, logger, mem_bytes, stick_base);
    break;
  }

  case OP_SWAP: {
    uint32_t tam_swap = 0;
    uint32_t tam_bloque = 0;
    if (recv(fd, &tam_swap, sizeof(uint32_t), MSG_WAITALL) <= 0 ||
        recv(fd, &tam_bloque, sizeof(uint32_t), MSG_WAITALL) <= 0) {
      log_error(logger, "SWAP: no se pudo leer identidad (FD %d)", fd);
      close(fd);
      return;
    }
    if (km_swap_registrar(fd, tam_swap, tam_bloque, logger) != 0) {
      log_error(logger, "SWAP: registro fallido (FD %d)", fd);
      close(fd);
      return;
    }
    log_info(logger, "## SWAP conectado (FD %d): %u bytes, bloque=%u", fd, tam_swap, tam_bloque);
    break;
  }

  default:
    log_warning(
        logger,
        "Handshake con c?digo de operaci?n desconocido (%d); cierro (FD %d)",
        (int)op, fd);
    close(fd);
    break;
  }
}
