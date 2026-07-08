#ifndef KM_COMPACTACION_H_
#define KM_COMPACTACION_H_

#include <commons/log.h>
#include <stdint.h>
#include <pthread.h>

/**
 * Notifica al Kernel Scheduler que hace falta compactar (para que desaloje todas
 * las CPUs), espera su confirmación, reordena los segmentos al inicio del espacio
 * físico actualizando las tablas de todos los procesos, y por último avisa al
 * Scheduler que la compactación terminó. Retorna 0 si OK.
 */
int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger,
                         int fd_scheduler, pthread_mutex_t *mtx_envio_sch);

#endif
