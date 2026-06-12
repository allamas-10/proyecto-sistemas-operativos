#ifndef KM_STICKS_H_
#define KM_STICKS_H_

#include <arpa/inet.h>
#include <commons/log.h>
#include <stdint.h>

typedef struct {
    char     ip[INET_ADDRSTRLEN];
    char     port[8];
    uint32_t offset;
    uint32_t tam;
} t_tramo_stick;

void     km_sticks_init(void);

uint32_t km_sticks_registrar(uint32_t mem_bytes, uint32_t listen_port,
                              const char *peer_ip, t_log *logger);

void km_sticks_desregistrar(uint32_t base, t_log *logger);

uint32_t km_sticks_total_bytes(void);

int km_sticks_resolver_direccion(uint32_t dir_fisica, uint32_t tam,
                                  char *out_ip, char *out_port,
                                  uint32_t *out_offset, t_log *logger);

/** Valida que [dir_fisica, dir_fisica+tam) esté cubierto por sticks conectados. */
int km_sticks_rango_valido(uint32_t dir_fisica, uint32_t tam, t_log *logger);

/**
 * Descompone un rango físico en tramos (uno por stick si cruza límites).
 * El caller debe free() el array retornado.
 */
t_tramo_stick *km_sticks_descomponer_rango(uint32_t dir_fisica, uint32_t tam,
                                            uint32_t *out_cant, t_log *logger);

int km_sticks_leer(uint32_t dir_fisica, uint32_t tam, void *out, t_log *logger);
int km_sticks_escribir(uint32_t dir_fisica, uint32_t tam, const void *data, t_log *logger);

/** Lectura/escritura que pueden cruzar varios Memory Sticks. */
int km_sticks_leer_rango(uint32_t dir_fisica, uint32_t tam, void *out, t_log *logger);
int km_sticks_escribir_rango(uint32_t dir_fisica, uint32_t tam, const void *data, t_log *logger);

/** Copia bytes entre dos rangos físicos (p. ej. durante compactación). */
int km_sticks_mover_rango(uint32_t src, uint32_t dst, uint32_t tam, t_log *logger);

#endif
