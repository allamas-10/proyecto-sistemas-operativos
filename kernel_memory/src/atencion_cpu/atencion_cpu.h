#ifndef ATENCION_CPU_H_
#define ATENCION_CPU_H_

#include <commons/log.h>
#include <utils/protocolos.h>

/**
 * Registra un PCB enviado por la CPU (la memoria del kernel conserva la copia hasta liberación explícita).
 * Pendiente: enlazar con tablas de segmentos / contexto de ejecución real.
 */
void km_atencion_cpu_procesar_pcb(t_pcb *pcb, t_log *logger);

#endif
