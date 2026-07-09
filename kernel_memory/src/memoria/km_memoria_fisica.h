#ifndef KM_MEMORIA_FISICA_H_
#define KM_MEMORIA_FISICA_H_

#include <commons/log.h>
#include <stdbool.h>
#include <stdint.h>

void km_memoria_fisica_init(void);

/** Registra un hueco libre al conectar un Memory Stick (base global + tamaño). */
void km_memoria_fisica_registrar_stick(uint32_t base, uint32_t tam, t_log *logger);

/** Quita el rango físico de un stick desconectado. */
void km_memoria_fisica_desregistrar_stick(uint32_t base, uint32_t tam, t_log *logger);

/**
 * Reserva `tam` bytes contiguos en la memoria física global.
 * `estrategia` debe ser "BEST" o "WORST".
 * Devuelve la dirección física base o UINT32_MAX si no hay espacio.
 */
uint32_t km_memoria_fisica_asignar(uint32_t tam, const char *estrategia, t_log *logger);

/** Marca como libre el rango [base, base+tam). */
void km_memoria_fisica_liberar(uint32_t base, uint32_t tam, t_log *logger);

uint32_t km_memoria_fisica_total_libre(void);

/** Mayor hueco libre contiguo disponible. */
uint32_t km_memoria_fisica_mayor_hueco_libre(void);

/**
 * Simula reservar cada tamaño en orden (sin modificar el estado real).
 * Retorna true si todos los segmentos caben con la estrategia indicada.
 */
bool km_memoria_fisica_caben_asignaciones(const uint32_t *tams, uint32_t cant,
                                          const char *estrategia);

/** Deja un único hueco libre al final tras compactar. */
void km_memoria_fisica_reconstruir_huecos(uint32_t fin_ocupado, uint32_t total_mem, t_log *logger);

/** Loguea (nivel DEBUG-ish vía info) el estado de la lista de huecos, para diagnóstico. */
void km_memoria_fisica_dump_huecos(t_log *logger);

#endif
