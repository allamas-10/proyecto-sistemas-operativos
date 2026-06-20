#ifndef ATENCION_CPU_H_
#define ATENCION_CPU_H_

#include <commons/log.h>
#include <utils/protocolos.h>

void km_atencion_cpu_actualizar_registros(uint32_t pid, t_registros regs, t_log *logger);

/**
 * Responde OP_TRADUCIR_DIRECCION en formato multi-tramo:
 *   éxito: [uint32 cant][por tramo: ip[16] port[8] offset tam]
 *   error: [uint32 cant=0]
 */
int km_atencion_cpu_responder_traduccion(int fd, uint32_t pid, uint32_t dir_logica, uint32_t tam,
                                         uint32_t segment_max_size, t_log *logger);

#endif
