#ifndef CONTEXTO_PROCESO_H_
#define CONTEXTO_PROCESO_H_

#include <commons/config.h>
#include <commons/log.h>
#include <stdint.h>
#include <utils/protocolos.h>

/**
 * Implementación definitiva: abrir `ruta_absoluta_instrucciones`, cargar instrucciones en memoria y armar el PCB.
 * Hoy (MOCK) solo crea un `t_pcb` con estado NEW, prioridad 0 y **todos los registros en 0**.
 */
t_pcb *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta_absoluta_instrucciones, t_log *logger);

/** Libera el PCB devuelto por `km_crear_contexto_ejecucion_proceso`. */
void km_destruir_contexto_proceso(t_pcb *pcb);

/**
 * Arma la ruta absoluta con `PATH_BASE_INSTRUCCIONES` (o, si no está, `SCRIPTS_BASEPATH`) + ruta relativa
 * del scheduler y delega en `km_crear_contexto_ejecucion_proceso`.
 */
t_pcb *km_procesar_solicitud_crear_contexto_desde_scheduler(uint32_t pid, const char *ruta_relativa_instrucciones,
                                                            t_config *cfg, t_log *logger);

#endif
