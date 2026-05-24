#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

#include <netdb.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <utils/protocolos.h>

typedef enum {
  OP_CPU,
  OP_SCH,
  OP_STICK,
  OP_SWAP,
  OP_PROCESO,
  OP_INTERRUPT,
  OP_PROCESO_INTERRUPTED,
  OP_PROCESO_EXIT,
  OP_MUTEX_CREATE,
  OP_MUTEX_LOCK,
  OP_MUTEX_UNLOCK,
  OP_SLEEP,
  OP_STDOUT,
  OP_STDIN,
  OP_IO,
  OP_FIN,
  /** Kernel Memory: copia bytes entre direcciones SI→DI (pid + tamaño en payload). */
  OP_COPY_MEM,
  /** Kernel Memory: crear segmento (pid + id segmento + tamaño). */
  OP_MEM_ALLOC,
  /** Kernel Memory: liberar segmento (pid + id segmento). */
  OP_MEM_FREE,
  OP_FINALIZACION_PROCESO,
  /** Kernel Scheduler → Kernel Memory: crear contexto de ejecución (PID + ruta
     relativa al base). */
  OP_CREAR_CONTEXTO_PROCESO,
  /** Kernel Memory → Kernel Scheduler: variación de memoria por memory stick
     (`int32_t` en wire). */
  OP_NOTIF_MEMORIA,
  // Kernel Memory -> Kernel Scheduler: si hay corrupcion de memoria
  OP_NOTIF_BSOD,
  // CPU -> Kernel_Scheduler: creacion de nuevo proceso
  OP_INIT_PROC,
  /** Kernel Memory → Kernel Scheduler: contexto de ejecución listo (`uint32_t`
     pid en payload). */
  OP_NOTIF_CONTEXTO_CREADO,
  OP_FETCH_INSTRUCCION // CPU -> Kernel Memory: hacer el fetch
} op_code;

/** Valor de retorno de `recibir_handshake` si falla recv o conexión cerrada. */
#define OP_HANDSHAKE_INVALID ((op_code) - 1)

void saludar(char *quien);
int iniciar_servidor(char *puerto);
int crear_conexion(char *ip, char *puerto);
void enviar_paquete(int socket_destino, op_code cod_op, t_buffer *buffer);

/** Envía solo el código de operación (tamaño `sizeof(op_code)`), sin esperar
 * ack. */
int enviar_cod_op(int fd, op_code op);

/** Cliente: envía `op` y espera un `int32_t` de ack del servidor. Devuelve el
 * ack o -1 en error. */
int enviar_handshake(int fd, op_code op);

/** Servidor: lee el primer `op_code` del cliente. En error devuelve
 * `OP_HANDSHAKE_INVALID`. */
op_code recibir_handshake(int fd);

int enviar_ack(int fd, int32_t valor);
int recibir_ack(int fd, int32_t *out);

int enviar_uint32(int fd, uint32_t v);
int recibir_uint32(int fd, uint32_t *out);

int enviar_int32(int fd, int32_t v);
int recibir_int32(int fd, int32_t *out);

/**
 * Envía `OP_CREAR_CONTEXTO_PROCESO` + `pid` + ruta relativa (uint32 longitud +
 * bytes UTF-8, sin NUL final en wire). Orden alineado con
 * `recibir_crear_contexto_proceso_payload`.
 */
int enviar_crear_contexto_proceso(int fd, uint32_t pid,
                                  const char *ruta_relativa_instrucciones);

/**
 * Tras leer el `op_code` == `OP_CREAR_CONTEXTO_PROCESO`, recibe `pid` y ruta.
 * `*ruta_relativa_instrucciones` es `malloc`; el caller debe `free`.
 * Retorna 0 si OK, -1 si error.
 */
int recibir_crear_contexto_proceso_payload(int fd, uint32_t *pid,
                                           char **ruta_relativa_instrucciones);

/**
 * Respuesta a OP_FETCH_INSTRUCCION: `[uint32 size][uint32 str_len][bytes…]`
 * (mismo formato que espera la CPU).
 */
int enviar_respuesta_fetch_instruccion(int fd, const char *linea);

#endif
