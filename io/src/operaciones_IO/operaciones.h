#ifndef OPERACIONES_IO_H_
#define OPERACIONES_IO_H_

#include <commons/log.h>
#include <utils/protocolos.h>
#include <utils/hello.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>


void ejecutar_sleep(int socket_ks, t_log* logger);
void ejecutar_stdin(int socket_ks, t_log* logger);
void ejecutar_stdout(int socket_ks, t_log* logger);

#endif