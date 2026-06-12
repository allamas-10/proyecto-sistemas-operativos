#ifndef CPU_H
#define CPU_H

#include <commons/log.h>
#include <commons/config.h>
#include <utils/hello.h>
#include "ciclo/ciclo.h"
#include "actualizar_registros/actualizar_registros.h"

/* Logger y configuración globales.
 * Se inicializan en main() y se usan en todos los módulos de la CPU. */
extern t_log*    logger;
extern t_config* config;

/*
 * Variables globales de estado de la CPU.
 *
 * Se definen en cpu.c y se actualizan en main() antes de cada ciclo de
 * instrucción. Son necesarias porque las funciones execute del ciclo
 * solo reciben (t_instruccion, t_registros*) — no tienen acceso directo
 * al fd de KM ni al PID del proceso en ejecución.
 *
 * Uso:
 *   g_fd_km      → las instrucciones de memoria (MOV_IN, MOV_OUT) lo usan
 *                  para pedir la traducción de dirección lógica a KM.
 *   g_pid_actual → identifica a qué proceso pertenece la dirección lógica
 *                  que se quiere traducir.
 *   g_cpu_id     → identifica esta CPU en el handshake con el Memory Stick.
 */
extern int      g_fd_km;       // socket a Kernel Memory
extern uint32_t g_pid_actual;  // PID del proceso que se está ejecutando ahora
extern uint32_t g_cpu_id;      // identificador numérico de esta CPU

#endif
