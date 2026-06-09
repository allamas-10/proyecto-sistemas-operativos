#include "atencion_cpu.h"

#include "contexto_proceso/contexto_proceso.h"

void km_atencion_cpu_actualizar_registros(uint32_t pid, t_registros regs, t_log *logger) {
    km_actualizar_registros_contexto(pid, regs, logger);
}
