#ifndef CONEXION_H_
#define CONEXION_H_

#include <commons/log.h>
#include <stdio.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <string.h>


int conectar_kernel_scheduler(char* ip, int puerto, t_log* logger);



#endif