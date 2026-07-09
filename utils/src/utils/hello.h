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
typedef enum{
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
    OP_MEM_ALLOC,
    OP_MEM_FREE,
    OP_IO,
    OP_FIN,
    OP_FIN_CON_DATOS,
    OP_FINALIZACION_PROCESO,
    /** Kernel Scheduler → Kernel Memory: crear contexto de ejecución (PID + ruta relativa al base). */
    OP_CREAR_CONTEXTO_PROCESO,
    /** Kernel Memory → Kernel Scheduler: variación de memoria por memory stick (`int32_t` en wire). */
    OP_NOTIF_MEMORIA,
    // Kernel Memory -> Kernel Scheduler: si hay corrupcion de memoria
    OP_NOTIF_BSOD,
    //CPU -> Kernel_Scheduler: creacion de nuevo proceso
    OP_INIT_PROC,
    /** Kernel Memory → Kernel Scheduler: contexto de ejecución listo (`uint32_t` pid en payload). */
    OP_NOTIF_CONTEXTO_CREADO,
    //kernel memory -> kernel scheduler: le envia los datos leidos en la direccion solicitada
    OP_RESPUESTA_LECTURA, 
    //kernel scheduler -> kernel memory: le envia los datos para escribir en memoria
    OP_ESCRIBIR_MEMORIA,
    //kernel memory -> kernel scheduler: le envia que pudo escribir los datos correctamente
    OP_OK_ESCRITURA,
    // Kernel scheduler -> kernel memory: operacion para leer y mandar bytes para mostrarlo por IO
    OP_LEER_MEMORIA,
    OP_FETCH_INSTRUCCION, // CPU -> Kernel Memory: hacer el fetch
    OP_MS_LEER,           // CPU -> Memory Stick: {dir_fisica uint32, tam uint32} -> responde bytes
    OP_MS_ESCRIBIR,       // CPU -> Memory Stick: {dir_fisica uint32, tam uint32, datos} -> responde OP_MS_OK_ESCRITURA
    OP_MS_OK_ESCRITURA,   // Memory Stick -> CPU: confirmacion de escritura exitosa
    OP_OK,                // confirmacion generica de conexion aceptada
    OP_CPU_PIDE_CONTEXTO, // CPU -> Kernel Memory: pide el contexto de ejecución a Memory (Registros,PC)
    OP_CPU_ACTUALIZA_CONTEXTO, // CPU -> Kernel memory: le devuelve a Memory el contexto de ejecución actualizado
    /** Kernel Memory: copia bytes entre direcciones SI→DI (pid + tamaño en payload). */
    OP_COPY_MEM,
    // CPU -> KM: pide traducir dir lógica a ip:port:offset del MS
    // Envía: [uint32 pid][uint32 dir_logica][uint32 tam]
    // Recibe: [int32 resultado (0=ok, -1=segfault)][char ip[16]][char port[8]][uint32 offset]
    OP_TRADUCIR_DIRECCION,
    OP_PROCESO_SEG_FAULT,
    // Kernel memory le responde a sch que necesita compactar la memoria
    OP_COMPACTACION_NECESARIA,
    // sch a kernel memory para avisar que ya puede realizar la compactacion
    OP_INICIAR_COMPACTACION,
    // kernel memory a sch para avisar que ya termino la compactacion
    OP_COMPACTACION_FINALIZADA,
    // kernel memory a sch para decirle que ya esta listo la operacion de alloc o free
    OP_OK_MEM_ALLOC,
    OP_OK_MEM_FREE,
    /** Kernel Memory ↔ SWAP: lectura/escritura de bloques. */
    OP_SWAP_LEER_BLOQUE,
    OP_SWAP_ESCRIBIR_BLOQUE,
    OP_SWAP_OK,
    OP_ERROR,
    //kernel scheduler a kernel memory para suspender un proceso enviandole el pid
    OP_SUSPENDER_PROCESO,
    // kernel scheduler a kernel memory para ver si un proceso entra en memoria sin necesidad de compactar
    OP_CHECK_ESPACIO_DES_SUSPENSION,
    // kernel scheduler a kernel memory para decirle que saque un proceso de swap
    OP_DES_SUSPENDER_PROCESO,
    // kernel memory a kernel scheduler para decirle si entra el proceso o no
    OP_RESPUESTA_CHECK_ESPACIO,
    // kernel memory a kernel scheduler: no hay memoria para el MEM_ALLOC ahora;
    // el pedido queda encolado y se responderá OP_OK_MEM_ALLOC cuando se libere espacio
    OP_MEM_ALLOC_ESPERA,
    // kernel memory a kernel scheduler: resultado de OP_DES_SUSPENDER_PROCESO
    // (pid + 1/0). Puede fallar si otro pedido ocupó el hueco entre el check y la orden.
    OP_RESPUESTA_DES_SUSPENSION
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
