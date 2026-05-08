#ifndef CONEXIONES_H
#define CONEXIONES_H

#include "cpu.h"

// conectar a un modulo y devolver el file descriptor
int conectar_a_modulo(char* nombre_modulo);

// identificarse ante el modulo como CPU
void enviar_handshake_cpu(int fd, char *cpu_id);

#endif