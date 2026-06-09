#ifndef CONTEXTO_PROCESO_H_
#define CONTEXTO_PROCESO_H_

#include "config/config.h"
#include <commons/log.h>
#include <stdbool.h>
#include <stdint.h>
#include <utils/protocolos.h>

/**
 * Entrada de la tabla de segmentos asociada a un proceso.
 * La dirección lógica base es `id_segmento * SEGMENT_MAX_SIZE`.
 */
typedef struct {
    uint32_t id_segmento;
    uint32_t base_fisica;
    uint32_t limite;
} t_segmento_proceso;

/**
 * Proceso en Kernel Memory: contexto de ejecución (registros + instrucciones)
 * y metadatos de segmentos para búsqueda por PID.
 */
typedef struct {
    uint32_t pid;
    t_ctx *contexto;
    uint32_t cant_segmentos;
} t_proceso_km;

void km_contexto_inicializar_almacen(void);
void km_contexto_finalizar_almacen(void);

t_proceso_km *km_obtener_proceso(uint32_t pid);
t_ctx *km_obtener_contexto(uint32_t pid);

t_proceso_km *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta_absoluta_instrucciones,
                                                  t_log *logger);

void km_destruir_contexto(uint32_t pid, t_log *logger);

t_proceso_km *km_procesar_solicitud_crear_contexto_desde_scheduler(uint32_t pid,
                                                                    const char *ruta_relativa_instrucciones,
                                                                    configKernelMemory *cfg, t_log *logger);

const char *km_fetch_instruccion_linea(uint32_t pid, uint32_t pc, t_log *logger);

bool km_actualizar_registros_contexto(uint32_t pid, t_registros regs, t_log *logger);

/** Registra un segmento en el proceso (tabla lógica + km_segmentos). */
bool km_proceso_registrar_segmento(uint32_t pid, uint32_t id_segmento, uint32_t base_fisica,
                                    uint32_t tam, uint32_t segment_max_size, t_log *logger);

/** Elimina un segmento del proceso. Libera memoria física si `liberar_fisica` es true. */
bool km_proceso_liberar_segmento(uint32_t pid, uint32_t id_segmento, const char *estrategia,
                                  t_log *logger, bool liberar_fisica);

/** Libera todos los segmentos y el contexto del proceso. Guarda estado final en archivo. */
void km_proceso_finalizar(uint32_t pid, configKernelMemory *cfg, t_log *logger);

uint32_t km_proceso_dir_logica_segmento(uint32_t pid, uint32_t id_segmento, uint32_t segment_max_size);

void km_set_instruction_delay_ms(uint32_t delay_ms);
uint32_t km_get_instruction_delay_ms(void);

#endif
