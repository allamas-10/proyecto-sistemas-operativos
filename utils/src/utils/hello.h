#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

#include <utils/protocolos.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/socket.h>
#include <signal.h>
#include <netdb.h>
#include <string.h>
#include <unistd.h>

typedef enum{
    OP_CPU,
    OP_SCH,
    OP_STICK,
    OP_SWAP,
    OP_PCB,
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
    OP_FINALIZACION_PROCESO
}op_code;


void saludar(char* quien);
int iniciar_servidor(char* puerto);
int crear_conexion(char* ip, char* puerto);
void enviar_pcb(int fd, t_pcb* pcb, op_code cod_op);
t_pcb* recibir_pcb(int fd);

#endif
