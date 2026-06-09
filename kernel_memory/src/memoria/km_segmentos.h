#ifndef KM_SEGMENTOS_H_
#define KM_SEGMENTOS_H_

#include <commons/log.h>
#include <stdint.h>

void km_segmentos_init(void);

/**
 * Traduce una dirección lógica a física usando la tabla de segmentos del PID.
 *
 * Fórmula MMU (enunciado):
 *   num_segmento = dir_logica / segment_max_size
 *   desplazamiento = dir_logica % segment_max_size
 *   SEG_FAULT si (desplazamiento + tam_acceso > limite_segmento) o seg no existe
 *
 * Retorna 0 en éxito, -1 en SEG_FAULT.
 */
int km_segmentos_traducir(uint32_t pid, uint32_t dir_logica, uint32_t tam_acceso,
                           uint32_t segment_max_size, uint32_t *out_dir_fisica,
                           t_log *logger);

/**
 * Crea un segmento para el PID apuntando a base_fisica con tamaño tam.
 * Asigna el siguiente número de segmento libre para ese PID.
 * Devuelve la dirección lógica del segmento (num_seg * segment_max_size).
 */
uint32_t km_segmentos_crear(uint32_t pid, uint32_t tam, uint32_t base_fisica,
                             uint32_t segment_max_size, t_log *logger);

/** Libera todos los segmentos del PID (se llama en EXIT o MEM_FREE total). */
void km_segmentos_liberar_proceso(uint32_t pid, t_log *logger);

#endif
