#ifndef KM_SWAP_H_
#define KM_SWAP_H_

#include <commons/log.h>
#include <stdbool.h>
#include <stdint.h>

#define KM_BASE_EN_SWAP ((uint32_t)UINT32_MAX)

void km_swap_init(void);

/** Registra la conexión del módulo SWAP (fd ya aceptado por KM). */
int km_swap_registrar(int fd, uint32_t tam_swap, uint32_t tam_bloque, t_log *logger);

void km_swap_desregistrar(t_log *logger);

bool km_swap_disponible(void);

uint32_t km_swap_tam_bloque(void);

uint32_t km_swap_total_bloques(void);

/** Asigna `cant` bloques consecutivos libres. Devuelve el nro del primero o UINT32_MAX. */
uint32_t km_swap_asignar_bloques(uint32_t cant, t_log *logger);

void km_swap_liberar_bloques(uint32_t primer_bloque, uint32_t cant, t_log *logger);

/** Lee un bloque completo desde SWAP. Retorna 0 si OK. */
int km_swap_leer_bloque(uint32_t nro_bloque, void *out, t_log *logger);

/** Escribe hasta `tam` bytes en un bloque de SWAP. Retorna 0 si OK. */
int km_swap_escribir_bloque(uint32_t nro_bloque, const void *data, uint32_t tam, t_log *logger);

#endif
