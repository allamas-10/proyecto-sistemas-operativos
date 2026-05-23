#ifndef SERVIDOR_H_
#define SERVIDOR_H_

#include "config/config.h"
#include <commons/log.h>
#include <stdbool.h>

typedef struct km_servidor_multihilo km_servidor_multihilo_t;

/**
 * Inicializa señales, abre el socket de escucha y lanza el hilo aceptador
 * (sigue aceptando conexiones mientras el proceso viva).
 * Por cada cliente se crea un hilo en detach que atiende el socket.
 */
bool km_servidor_multihilo_inicializar(t_log *logger, configKernelMemory *cfg, km_servidor_multihilo_t **out);

/** Bloquea hasta SIGINT/SIGTERM (g_corriendo = 0). */
void km_servidor_multihilo_esperar(km_servidor_multihilo_t *srv);

/** Join del hilo aceptador, cierra escucha y libera el contexto. */
void km_servidor_multihilo_finalizar(km_servidor_multihilo_t *srv);

#endif
