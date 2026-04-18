#ifndef MEMORY_STICK_H
#define MEMORY_STICK_H

#include <commons/log.h>
#include <commons/config.h>
#include <utils/hello.h>

/* variables globales del modulo */
extern t_log* logger;
extern t_config* config;

/* inicializacion */
void iniciar_logger();
void iniciar_config(char* config_path);

/* ejecucion */
void iniciar_servidor_memory_stick();
void conectar_a_kernel_memory(); 

int crear_servidor(char* puerto);
int esperar_conexion_de_cliente(int socket_servidor);

int crear_conexion_con_servidor(char* ip, char* puerto);

/* finalizacion */
void terminar_programa();

#endif