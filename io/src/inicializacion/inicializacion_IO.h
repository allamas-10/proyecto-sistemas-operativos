#ifndef INICIALIZACION_H_
#define INICIALIZACION_H_


#include <stdio.h>
#include <commons/config.h>
#include <commons/log.h>
#include <utils/protocolos.h>

void io_inicializar(char* ruta_config, t_config** config, t_log** logger);
void io_finalizar(t_config* config, t_log* logger);
io_tipo io_obtener_tipo(char* tipo_str, t_log* logger);


#endif    