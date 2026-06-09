#ifndef ATENCION_SCHEDULER_H_
#define ATENCION_SCHEDULER_H_

#include "config/config.h"

#include <commons/log.h>
#include <pthread.h>
#include <stdbool.h>
#include <utils/hello.h>

/**
 * Callback invocado cuando un contexto queda creado (OP_CREAR_CONTEXTO_PROCESO / INIT_PROC).
 * Lo define `atencion_cliente` para enviar OP_NOTIF_CONTEXTO_CREADO al scheduler.
 */
typedef void (*km_on_contexto_creado_fn)(uint32_t pid, t_log *logger);

/**
 * Bucle de atención al Kernel Scheduler sobre el socket ya handshakeado (OP_SCH).
 * Recibe operaciones con formato `enviar_paquete`: `[op_code][uint32 size][payload]`.
 */
void km_atencion_scheduler_atender(int fd, configKernelMemory *cfg, t_log *logger,
                                   km_on_contexto_creado_fn on_contexto_creado,
                                   pthread_mutex_t *mtx_envio_sch);

#endif
