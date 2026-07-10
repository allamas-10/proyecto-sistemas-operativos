#ifndef MEMORY_STICK_H
#define MEMORY_STICK_H

#include <commons/log.h>
#include <commons/config.h>
#include <stdint.h>
#include <utils/hello.h>

extern t_log    *logger;
extern t_config *config;

extern uint8_t  *buffer_fisico;
extern uint32_t  tam_total;
extern uint32_t  memory_delay_ms;

/* inicializacion */
void iniciar_logger(void);
void iniciar_config(char *config_path);

/* servidor para CPUs (puerto asignado por el SO) */
int abrir_servidor_puerto_dinamico(uint32_t *listen_port_out);

/* conexion a KM */
void conectar_a_kernel_memory(uint32_t memoria_bytes, uint32_t listen_port);

/* servidor para CPUs */
void atender_conexiones_cpu(int socket_servidor);
void *atender_cpu(void *arg);

/* finalizacion */
void terminar_programa(void);

#endif
