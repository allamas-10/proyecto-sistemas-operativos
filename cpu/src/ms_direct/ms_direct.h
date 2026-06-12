#ifndef MS_DIRECT_H
#define MS_DIRECT_H

#include <stdint.h>
#include <arpa/inet.h>

typedef struct {
    char     ip[INET_ADDRSTRLEN];
    char     port[8];
    uint32_t offset;
    uint32_t tam;
} t_tramo_ms;

/*
 * Pide a Kernel Memory que traduzca una dirección lógica al Memory Stick
 * que la contiene: ip, puerto y offset dentro del stick.
 *
 * Protocolo (OP_TRADUCIR_DIRECCION):
 *   → [uint32 pid][uint32 dir_logica][uint32 tam]
 *   ← [int32 resultado][char ip[16]][char port[8]][uint32 offset]
 *
 * Retorna 0 en éxito, -1 si hay SEG_FAULT o el stick no está disponible.
 * Para MOV IN / MOV OUT - devuelve un solo tramo 
 */
int cpu_traducir_dir(int fd_km, uint32_t pid, uint32_t dir_logica, uint32_t tam,
                     char *out_ip, char *out_port, uint32_t *out_offset);

/*
 * Lee 'tam' bytes desde el Memory Stick en ip:port a partir de 'offset'
 * y los escribe en 'out'.
 *
 * La CPU se conecta directamente al MS (sin pasar por KM).
 * Retorna 0 en éxito, -1 en error.
 */
int cpu_ms_leer(const char *ip, const char *port, uint32_t offset,
                uint32_t tam, void *out, uint32_t cpu_id);

/*
 * Escribe 'tam' bytes de 'data' en el Memory Stick en ip:port a partir de 'offset'.
 *
 * La CPU se conecta directamente al MS (sin pasar por KM).
 * Retorna 0 en éxito, -1 en error.
 */
int cpu_ms_escribir(const char *ip, const char *port, uint32_t offset,
                    uint32_t tam, const void *data, uint32_t cpu_id);

<<<<<<< HEAD

// Para COPY_MEM — devuelve múltiples tramos
t_tramo_ms* cpu_traducir_dir_multi(int fd_km, uint32_t pid, uint32_t dir_logica,
                                    uint32_t tam, uint32_t *out_cant);
            

=======
>>>>>>> c7a624b34d6f607e2507a800244e829123552586
#endif
