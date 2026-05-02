#ifndef DEMO_CREAR_PROCESO_H_
#define DEMO_CREAR_PROCESO_H_

#include <commons/config.h>
#include <commons/log.h>
#include <stdint.h>

/**
 * Lanza un hilo en detach que, tras un breve delay, se conecta a este mismo Kernel Memory (127.0.0.1:PORT),
 * hace handshake `OP_SCH` y envía `OP_CREAR_CONTEXTO_PROCESO` con `pid` y `ruta_relativa`.
 * Sirve para probar en ejecución sin el scheduler real.
 */
void km_demo_lanzar_cliente_crear_proceso(t_log *logger, t_config *cfg, uint32_t pid, const char *ruta_relativa);

#endif
