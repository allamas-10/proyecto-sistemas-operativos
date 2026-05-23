#ifndef COMUNICACION_MEMORIA_H_
#define COMUNICACION_MEMORIA_H_

#include <utils/protocolos.h>
#include <commons/log.h>
#include <utils/hello.h>

typedef struct{
    t_log* log_sc;
    int socket;
} kernel_memory_args;

void notificar_creacion_a_memoria(int socket, uint32_t pid, char* path);
void* hilo_escucha_memoria(void* args);

#endif