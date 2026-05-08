#ifndef MEMORY_STICK_H
#define MEMORY_STICK_H

#include <commons/log.h>
#include <commons/config.h>
#include <stdint.h>
#include <utils/hello.h>

/* variables globales del modulo */
extern t_log *logger;
extern t_config *config;

/* inicializacion */
void iniciar_logger(void);
void iniciar_config(char *config_path);

/* ejecucion */
void iniciar_servidor_memory_stick(void);
void conectar_a_kernel_memory(uint32_t memoria_bytes);

int esperar_conexion_de_cliente(int socket_servidor);

/* finalizacion */
void terminar_programa(void);

#endif
