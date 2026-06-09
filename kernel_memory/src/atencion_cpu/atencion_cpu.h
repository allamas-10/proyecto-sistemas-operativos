#ifndef ATENCION_CPU_H_
#define ATENCION_CPU_H_

#include <commons/log.h>
#include <utils/protocolos.h>

/** Sincroniza el `t_ctx` del pid con los registros enviados por la CPU. */
void km_atencion_cpu_actualizar_registros(uint32_t pid, t_registros regs, t_log *logger);

#endif
