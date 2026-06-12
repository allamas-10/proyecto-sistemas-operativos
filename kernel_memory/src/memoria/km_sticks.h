#ifndef KM_STICKS_H_
#define KM_STICKS_H_

#include <commons/log.h>
#include <stdbool.h>
#include <stdint.h>

void     km_sticks_init(void);

/**
 * Registra un nuevo Memory Stick.
 * Devuelve la dirección física base asignada (extremo inferior del rango que cubre).
 */
uint32_t km_sticks_registrar(uint32_t mem_bytes, uint32_t listen_port,
                              const char *peer_ip, t_log *logger);

/** Desregistra el stick con base dada (retornada por km_sticks_registrar). */
void km_sticks_desregistrar(uint32_t base, t_log *logger);

/**
 * Lee tam bytes desde la dirección física dir_fisica hacia el buffer out.
 * Abre una conexión efímera al stick correspondiente.
 * Retorna 0 en éxito, -1 en error.
 */
int km_sticks_leer(uint32_t dir_fisica, uint32_t tam, void *out, t_log *logger);

/**
 * Escribe tam bytes desde data hacia la dirección física dir_fisica.
 * Retorna 0 en éxito, -1 en error.
 */
int km_sticks_escribir(uint32_t dir_fisica, uint32_t tam, const void *data, t_log *logger);

/** Total de bytes físicos disponibles en todos los sticks registrados. */
uint32_t km_sticks_total_bytes(void);

/**
 * Dado una dirección física y un tamaño, resuelve qué Memory Stick la cubre
 * y devuelve los datos de conexión directa.
 *
 * out_ip     → IP del stick (buffer de al menos INET_ADDRSTRLEN bytes)
 * out_port   → puerto del stick (buffer de al menos 8 bytes)
 * out_offset → offset dentro del stick (dir_fisica - base del stick)
 *
 * Uso principal: permite que la CPU sepa a qué stick conectarse para hacer
 * OP_MS_LEER / OP_MS_ESCRIBIR directamente, sin pasar por KM como proxy.
 *
 * Retorna 0 en éxito, -1 si la dirección no cae en ningún stick registrado.
 */
int km_sticks_resolver_direccion(uint32_t dir_fisica, uint32_t tam,
                                  char *out_ip, char *out_port,
                                  uint32_t *out_offset, t_log *logger);

#endif
