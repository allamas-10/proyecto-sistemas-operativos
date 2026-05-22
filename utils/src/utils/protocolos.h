#ifndef UTILS_PROTOCOLOS_H_
#define UTILS_PROTOCOLOS_H_

#include <commons/log.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uint32_t PC;
  uint8_t AX, BX, CX, DX;
  uint32_t EAX, EBX, ECX, EDX, SI, DI;
} t_registros;

typedef enum { NEW, READY, EXEC, BLOCK, EXIT, SUSP_READY, SUSP_BLOCK } t_estado;

typedef enum { IO_SLEEP, IO_STDIN, IO_STDOUT } io_tipo;

typedef struct {
  uint32_t pid;
  t_estado estado;
  uint32_t prioridad;
  t_registros registros;
  // mas adelante agregamos los punteros a segmentos aca
} t_pcb;

/**
 * Contexto de ejecución en Kernel Memory: registros (incluye PC) e
 * instrucciones cargadas desde el archivo de pseudocódigo del proceso.
 */
typedef struct {
  uint32_t pid;
  t_registros registros;
  char **instrucciones;
  uint32_t cant_instrucciones;
} t_ctx;

typedef struct {
  uint32_t size;
  uint32_t offset;
  void *stream;
} t_buffer;

typedef struct {
  uint8_t cod_op;
  t_buffer *buffer;
} t_paquete;

t_buffer *buffer_create(uint32_t size);
void buffer_destroy(t_buffer *buffer);
void buffer_add(t_buffer *buffer, void *data, uint32_t size);
void buffer_read(t_buffer *buffer, void *data, uint32_t size);
void buffer_add_uint32(t_buffer *buffer, uint32_t data);
uint32_t buffer_read_uint32(t_buffer *buffer);
void buffer_add_uint8(t_buffer *buffer, uint8_t data);
uint8_t buffer_read_uint8(t_buffer *buffer);
void buffer_add_string(t_buffer *buffer, uint32_t lenght, char *string);
char *buffer_read_string(t_buffer *buffer);

void registros_inicializar_cero(t_registros *regs);

void registros_serializar(t_registros regs, t_buffer *buffer);
t_registros registros_deserializar(t_buffer *buffer);
void pcb_serializar(t_pcb *pcb, t_buffer *buffer);
t_pcb *pcb_deserializar(t_buffer *buffer);

t_pcb *crear_pcb(uint32_t pid, uint32_t prioridad, t_log *logger);

t_ctx *ctx_crear(uint32_t pid);
void ctx_destruir(t_ctx *ctx);
int ctx_cargar_instrucciones_desde_archivo(t_ctx *ctx,
                                           const char *ruta_absoluta,
                                           t_log *logger);
const char *ctx_obtener_instruccion(const t_ctx *ctx, uint32_t pc);
void ctx_actualizar_registros(t_ctx *ctx, t_registros regs);

#endif