#ifndef CONTEXTO_PROCESO_H_
#define CONTEXTO_PROCESO_H_

#include "config/config.h"
#include <commons/log.h>
#include <stdbool.h>
#include <stdint.h>
#include <utils/protocolos.h>

void km_contexto_inicializar_almacen(void);
void km_contexto_finalizar_almacen(void);

/**
 * Contexto de ejecución (`t_ctx`): registros + instrucciones del proceso en Kernel Memory.
 * La CPU obtiene instrucciones vía `OP_FETCH_INSTRUCCION` (pid + PC); el scheduler solo intercambia PIDs/PCBs.
 *
 * Crea un `t_ctx`, carga instrucciones desde `ruta_absoluta_instrucciones` y registra el PID.
 */
t_ctx *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta_absoluta_instrucciones,
                                           t_log *logger);

/** Elimina el contexto asociado al PID (instrucciones + registros). */
void km_destruir_contexto(uint32_t pid, t_log *logger);

t_ctx *km_obtener_contexto(uint32_t pid);

/**
 * Arma la ruta absoluta con `SCRIPTS_BASEPATH` + ruta relativa del scheduler.
 */
t_ctx *km_procesar_solicitud_crear_contexto_desde_scheduler(uint32_t pid, const char *ruta_relativa_instrucciones,
                                                            configKernelMemory *cfg, t_log *logger);

/** Devuelve la línea de pseudocódigo en `pc` o NULL si está fuera de rango. */
const char *km_fetch_instruccion_linea(uint32_t pid, uint32_t pc, t_log *logger);

/** Actualiza los registros del contexto de un proceso. Retorna true si el PID existe. */
bool km_actualizar_registros_contexto(uint32_t pid, t_registros regs, t_log *logger);

/** Sincroniza los registros del `t_ctx` con los del PCB recibido desde la CPU. */
//void km_actualizar_contexto_desde_pcb(t_pcb *pcb, t_log *logger);

void km_set_instruction_delay_ms(uint32_t delay_ms);
uint32_t km_get_instruction_delay_ms(void);

#endif
