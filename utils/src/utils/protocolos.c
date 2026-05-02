#include "utils/protocolos.h"

#include <string.h>

void registros_inicializar_cero(t_registros *regs) {
    if (regs == NULL) {
        return;
    }
    memset(regs, 0, sizeof(*regs));
}

t_buffer *buffer_create(uint32_t size){

  t_buffer* buffer = malloc(sizeof(t_buffer));

  buffer->size = size;
  buffer->offset = 0;
  buffer->stream = malloc(size);

  return buffer;
}

void buffer_destroy(t_buffer* buffer){
  
  if(buffer != NULL){
    free(buffer->stream);
    free(buffer);
  }

  return;
}

void buffer_add(t_buffer* buffer, void* data, uint32_t size){

  memcpy(buffer->stream + buffer->offset, data, size);
  buffer->offset += size;

  return;
}

void buffer_read(t_buffer* buffer, void* data, uint32_t size){
  
  memcpy(data, buffer->stream + buffer->offset, size);
  buffer->offset += size;

  return;
}

void buffer_add_uint32(t_buffer* buffer, uint32_t data){

  buffer_add(buffer, &data, sizeof(uint32_t));

  return;
}

uint32_t buffer_read_uint32(t_buffer* buffer){

  uint32_t data;
  buffer_read(buffer, &data, sizeof(uint32_t));

  return data;
}

void buffer_add_uint8(t_buffer* buffer, uint8_t data){

  buffer_add(buffer, &data, sizeof(uint8_t));

  return;
}

uint8_t buffer_read_uint8(t_buffer* buffer){

  uint8_t data;
  buffer_read(buffer, &data, sizeof(uint8_t));

  return data;
}

void buffer_add_string(t_buffer* buffer, uint32_t lenght, char* string){
  buffer_add(buffer, &lenght, sizeof(uint32_t));

  buffer_add(buffer, string, lenght);
  return;
}

char* buffer_read_string(t_buffer* buffer){

  uint32_t lenght = buffer_read_uint32(buffer);
  char* string = malloc(lenght);
  buffer_read(buffer, string, lenght);

  return string;
}

void registros_serializar(t_registros regs, t_buffer* buffer){

  buffer_add_uint32(buffer, regs.PC);
  buffer_add_uint8(buffer, regs.AX);
  buffer_add_uint8(buffer, regs.BX);
  buffer_add_uint8(buffer, regs.CX);
  buffer_add_uint8(buffer, regs.DX);
  buffer_add_uint32(buffer, regs.EAX);
  buffer_add_uint32(buffer, regs.EBX);
  buffer_add_uint32(buffer, regs.ECX);
  buffer_add_uint32(buffer, regs.EDX);
  buffer_add_uint32(buffer, regs.SI);
  buffer_add_uint32(buffer, regs.DI);
}

t_registros registros_deserializar(t_buffer* buffer){

  t_registros regs;
  regs.PC = buffer_read_uint32(buffer);
  regs.AX = buffer_read_uint8(buffer);
  regs.BX = buffer_read_uint8(buffer);
  regs.CX = buffer_read_uint8(buffer);
  regs.DX = buffer_read_uint8(buffer);
  regs.EAX = buffer_read_uint32(buffer);
  regs.EBX = buffer_read_uint32(buffer);
  regs.ECX = buffer_read_uint32(buffer);
  regs.EDX = buffer_read_uint32(buffer);
  regs.SI = buffer_read_uint32(buffer);
  regs.DI = buffer_read_uint32(buffer);

  return regs;
}

void pcb_serializar(t_pcb* pcb, t_buffer* buffer){

  buffer_add_uint32(buffer, pcb->pid);
  buffer_add_uint32(buffer, (uint32_t) pcb->estado);
  buffer_add_uint32(buffer, pcb->prioridad);
  registros_serializar(pcb->registros, buffer);

  return;
}

t_pcb* pcb_deserializar(t_buffer* buffer){

  t_pcb* pcb = malloc(sizeof(t_pcb));
  pcb->pid = buffer_read_uint32(buffer);
  pcb->estado = (t_estado)buffer_read_uint32(buffer);
  pcb->prioridad = buffer_read_uint32(buffer);
  pcb->registros = registros_deserializar(buffer);

  return pcb;
}

t_pcb* crear_pcb(uint32_t pid, uint32_t prioridad, t_log* logger){

  t_pcb* pcb = malloc(sizeof(t_pcb));
  pcb->pid = pid;
  pcb->prioridad = prioridad;
  pcb->estado = NEW;

  pcb->registros.PC = 0;
  pcb->registros.AX = 0;
  pcb->registros.EAX = 0;
  pcb->registros.BX = 0;
  pcb->registros.CX = 0;
  pcb->registros.ECX = 0;
  pcb->registros.DX = 0;
  pcb->registros.EDX = 0;
  pcb->registros.SI = 0;
  pcb->registros.DI = 0;

  log_info(logger, "## (%d) Se crea el proceso en Estado: NEW", pcb->pid);
  return pcb;
}