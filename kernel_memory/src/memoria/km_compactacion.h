#ifndef KM_COMPACTACION_H_
#define KM_COMPACTACION_H_

#include <commons/log.h>
#include <stdint.h>

/** Reordena segmentos al inicio del espacio físico y actualiza tablas. Retorna 0 si OK. */
int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger);

#endif
