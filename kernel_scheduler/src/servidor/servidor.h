#ifndef SERVIDOR_H_
#define SERVIDOR_H_

#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include <pthread.h>
#include <sys/socket.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>

extern volatile sig_atomic_t seguir_corriendo;

typedef enum{
    OP_MENSAJE,
    OP_PAQUETE,
    OP_CPU,
    OP_IO
} op_code;

typedef struct{
    int fd_cliente;
    int fd_kernelmemory;
    t_log* log_sc;
    t_config* config_sc;
} atender_cliente_args;

void sc_servidor_espera(int fd_escucha, int fd_Kernelmemory, t_log* log_sc, t_config* config_sc);
void atender_cliente(void* args);
void gestionar_cpu(int socket, int socket_memory, t_log* logger, t_config* config, op_code cod_op);
void gestionar_io(int socket, int socket_memory, t_log* logger, op_code cod_op);
void capturar_sigint(int señal);

#endif