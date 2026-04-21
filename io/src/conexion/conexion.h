#ifndef CONEXION_H_
#define CONEXION_H_

#include <commons/log.h>
#include <stdio.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <string.h>
#include <utils/protocolos.h>


int conectar_kernel_scheduler(char* ip, int puerto, t_log* logger, io_tipo tipo);


#endif