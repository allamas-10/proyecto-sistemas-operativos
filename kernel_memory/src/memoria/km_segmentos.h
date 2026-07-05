#ifndef KM_SEGMENTOS_H_
#define KM_SEGMENTOS_H_

#include <commons/log.h>
#include <stdbool.h>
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
 * Crea un segmento para el PID con el id solicitado, apuntando a base_fisica.
 * Devuelve la dirección lógica del segmento (id_segmento * segment_max_size)
 * o UINT32_MAX si el id ya existe.
 */
uint32_t km_segmentos_crear(uint32_t pid, uint32_t id_segmento, uint32_t tam,
                             uint32_t base_fisica, uint32_t segment_max_size, t_log *logger);

/** Libera un segmento concreto del PID y devuelve base/tam físicos liberados. Retorna 0 si OK. */
int km_segmentos_liberar(uint32_t pid, uint32_t id_segmento, uint32_t *out_base_fisica,
                          uint32_t *out_tam, t_log *logger);

/** Libera todos los segmentos del PID (EXIT / finalización). */
void km_segmentos_liberar_proceso(uint32_t pid, t_log *logger);

/** Libera todos los segmentos del PID invocando `cb` por cada rango físico antes de borrar la entrada. */
void km_segmentos_liberar_proceso_fisico(uint32_t pid, t_log *logger,
                                          void (*cb)(uint32_t base, uint32_t tam, void *ud),
                                          void *ud);

/** Cantidad de segmentos registrados para el PID. */
uint32_t km_segmentos_cantidad(uint32_t pid);

/** Devuelve la dirección lógica base del segmento o UINT32_MAX si no existe. */
uint32_t km_segmentos_dir_logica(uint32_t pid, uint32_t id_segmento, uint32_t segment_max_size);

typedef struct {
    uint32_t id_segmento;
    uint32_t base_fisica;
    uint32_t limite;
} t_info_segmento;

/** Invoca `fn` por cada segmento del PID (bajo mutex). */
void km_segmentos_por_cada(uint32_t pid, void (*fn)(const t_info_segmento *info, void *ud), void *ud);

typedef struct {
    uint32_t pid;
    uint32_t id_segmento;
    uint32_t base_fisica;
    uint32_t limite;
} t_segmento_info_global;

/** Invoca `fn` por cada segmento del sistema (bajo mutex). */
void km_segmentos_por_cada_global(void (*fn)(const t_segmento_info_global *info, void *ud), void *ud);

/** Actualiza la base física de un segmento (p. ej. tras compactación). */
void km_segmentos_set_base(uint32_t pid, uint32_t id_segmento, uint32_t nueva_base, t_log *logger);

/** Marca un segmento como residente en SWAP (libera su base física previa). */
void km_segmentos_marcar_en_swap(uint32_t pid, uint32_t id_segmento,
                                  uint32_t primer_bloque, uint32_t cant_bloques,
                                  t_log *logger);

bool km_segmentos_esta_en_swap(uint32_t pid, uint32_t id_segmento);

int km_segmentos_obtener_swap(uint32_t pid, uint32_t id_segmento,
                               uint32_t *out_primer, uint32_t *out_cant, uint32_t *out_limite);

#endif
