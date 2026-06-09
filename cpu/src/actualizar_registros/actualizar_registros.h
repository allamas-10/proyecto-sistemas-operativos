#ifndef ACTUALIZAR_REGISTROS_H
#define ACTUALIZAR_REGISTROS_H

#include <utils/protocolos.h>
#include <stdint.h>
#include <commons/log.h>

extern t_log* logger;

// Pide el contexto al Memory y llena la estructura de registros
// Devuelve 0 si salió bien, -1 si hubo error
int pedir_contexto(int fd_memory, uint32_t pid, t_registros* regs);

// Envía el contexto actualizado al Memory
// Devuelve 0 si salió bien, -1 si hubo error  
int actualizar_contexto(int fd_memory, uint32_t pid, t_registros* regs);




#endif 
