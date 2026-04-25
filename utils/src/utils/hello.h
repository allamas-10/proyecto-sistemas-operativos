#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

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
    OP_IO
}op_code;


void saludar(char* quien);
int iniciar_servidor(char* puerto);
int crear_conexion(char* ip, char* puerto);

#endif
