#include "contexto_proceso.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

t_pcb *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta_absoluta_instrucciones, t_log *logger) {
    (void)ruta_absoluta_instrucciones;

    /*
     * IMPLEMENTAR (no mock): validar que exista el archivo, leer instrucciones, reservar segmentos en el
     * espacio de direcciones del proceso, etc. Hoy no se interpreta el contenido del archivo.
     */

    t_pcb *pcb = calloc(1, sizeof(t_pcb));
    if (pcb == NULL) {
        log_error(logger, "No hay memoria para crear PCB (pid %u)", pid);
        return NULL;
    }

    pcb->pid = pid;
    pcb->estado = NEW;
    pcb->prioridad = 0;
    registros_inicializar_cero(&pcb->registros);

    log_info(logger,
             "## MOCK km_crear_contexto_ejecucion_proceso: pid=%u instrucciones=«%s» — PCB creado, registros en 0",
             pid, ruta_absoluta_instrucciones != NULL ? ruta_absoluta_instrucciones : "(null)");

    return pcb;
}

void km_destruir_contexto_proceso(t_pcb *pcb) { free(pcb); }

t_pcb *km_procesar_solicitud_crear_contexto_desde_scheduler(uint32_t pid, const char *ruta_relativa_instrucciones,
                                                            t_config *cfg, t_log *logger) {
    if (cfg == NULL || ruta_relativa_instrucciones == NULL) {
        log_error(logger, "Solicitud crear contexto: argumentos inválidos");
        return NULL;
    }

    const char *base = config_get_string_value(cfg, "PATH_BASE_INSTRUCCIONES");
    if (base == NULL || base[0] == '\0') {
        base = config_get_string_value(cfg, "SCRIPTS_BASEPATH");
    }
    if (base == NULL || base[0] == '\0') {
        log_error(logger, "Falta PATH_BASE_INSTRUCCIONES o SCRIPTS_BASEPATH en la configuración de Kernel Memory");
        return NULL;
    }

    char abs[PATH_MAX];
    size_t bl = strlen(base);
    bool base_termina_en_slash = bl > 0 && base[bl - 1] == '/';
    int n = snprintf(abs, sizeof(abs), "%s%s%s", base, base_termina_en_slash ? "" : "/", ruta_relativa_instrucciones);
    if (n < 0 || (size_t)n >= sizeof(abs)) {
        log_error(logger, "Ruta de instrucciones demasiado larga (pid %u)", pid);
        return NULL;
    }

    log_info(logger, "## Crear contexto: pid=%u rel=«%s» -> abs=«%s»", pid, ruta_relativa_instrucciones, abs);

    return km_crear_contexto_ejecucion_proceso(pid, abs, logger);
}
