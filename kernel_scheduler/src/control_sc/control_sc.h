
#ifndef CONTROL_SC_H_
#define CONTROL_SC_H_

#include <commons/config.h>
#include <commons/log.h>
#include <stdio.h>
#include <unistd.h>



bool iniciar_sc(char* ruta_config, t_config** config_sc, t_log** log_sc);
void finalizar_sc(t_config** config_sc, t_log** log_sc, int fd_escucha, int fd_kernelmemory);

#endif