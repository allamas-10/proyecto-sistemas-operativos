#ifndef UTILS_PROTOCOLOS_H_
#define UTILS_PROTOCOLOS_H_


#include <stdlib.h>
#include <stdio.h>
#include <netdb.h>
#include <string.h>

typedef struct{
    uint32_t PC;
    uint8_t AX, BX, CX, DX;
    uint32_t EAX, EBX, ECX, EDX, SI, DI;
} t_registros;

typedef enum{
    NEW,
    READY,
    EXEC,
    BLOCK,
    EXIT,
    SUSP_READY,
    SUSP_BLOCK
} t_estado;


typedef enum {
    IO_SLEEP,
    IO_STDIN,
    IO_STDOUT,
    IO_FIN
} io_tipo;      // Defino tipos para conexion con KS


typedef struct{
    uint32_t pid;
    t_estado estado;
    uint32_t prioridad;
    t_registros registros;
    //mas adelante agregamos los punteros a segmentos aca
} t_pcb;

typedef struct{
    uint32_t size;
    uint32_t offset;
    void* stream;
} t_buffer;

t_buffer* buffer_create(uint32_t size);
void buffer_destroy(t_buffer* buffer);
void buffer_add(t_buffer* buffer, void* data, uint32_t size);
void buffer_read(t_buffer* buffer, void* data, uint32_t size);
void buffer_add_uint32(t_buffer* buffer, uint32_t data);
uint32_t buffer_read_uint32(t_buffer* buffer);
void buffer_add_uint8(t_buffer* buffer, uint8_t data);
uint8_t buffer_read_uint8(t_buffer* buffer);
void buffer_add_string(t_buffer* buffer, uint32_t lenght, char* string);
char* buffer_read_string(t_buffer* buffer, uint32_t lenght);

void registros_serializar(t_registros regs, t_buffer* buffer);
t_registros registros_deserializar(t_buffer* buffer);
void pcb_serializar(t_pcb* pcb, t_buffer* buffer);
t_pcb* pcb_deserializar(t_buffer* buffer);

#endif