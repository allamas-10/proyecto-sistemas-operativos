#include "contexto_proceso.h"

#include <commons/collections/list.h>

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static t_list *g_contextos = NULL;
static pthread_mutex_t g_mtx_contextos = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t g_once_contextos = PTHREAD_ONCE_INIT;
static uint32_t g_instruction_delay_ms = 0;

static void km_contexto_asegurar_lista(void) {
    g_contextos = list_create();
}

void km_contexto_inicializar_almacen(void) {
    pthread_once(&g_once_contextos, km_contexto_asegurar_lista);
}

void km_contexto_finalizar_almacen(void) {
    pthread_mutex_lock(&g_mtx_contextos);
    if (g_contextos != NULL) {
        while (!list_is_empty(g_contextos)) {
            t_ctx *ctx = list_remove(g_contextos, 0);
            ctx_destruir(ctx);
        }
        list_destroy(g_contextos);
        g_contextos = NULL;
    }
    pthread_mutex_unlock(&g_mtx_contextos);
}

static int km_indice_por_pid(uint32_t pid) {
    int cant = list_size(g_contextos);
    for (int i = 0; i < cant; i++) {
        t_ctx *c = list_get(g_contextos, i);
        if (c != NULL && c->pid == pid) {
            return i;
        }
    }
    return -1;
}

static void km_registrar_contexto(t_ctx *ctx, t_log *logger) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_contextos);
    int idx = km_indice_por_pid(ctx->pid);
    if (idx >= 0) {
        log_warning(logger, "Reemplazando contexto existente para pid=%u", ctx->pid);
        t_ctx *viejo = list_remove(g_contextos, idx);
        ctx_destruir(viejo);
    }
    list_add(g_contextos, ctx);
    pthread_mutex_unlock(&g_mtx_contextos);
}

static void km_log_instrucciones_contexto(const t_ctx *ctx, t_log *logger) {
    if (ctx == NULL || logger == NULL) {
        return;
    }
    log_info(logger, "## Contexto pid=%u — %u instrucción(es):", ctx->pid, ctx->cant_instrucciones);
    for (uint32_t i = 0; i < ctx->cant_instrucciones; i++) {
        log_info(logger, "##   [%u] %s", i, ctx->instrucciones[i]);
    }
}

t_ctx *km_obtener_contexto(uint32_t pid) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_contextos);
    int idx = km_indice_por_pid(pid);
    t_ctx *ctx = idx >= 0 ? list_get(g_contextos, idx) : NULL;
    pthread_mutex_unlock(&g_mtx_contextos);
    return ctx;
}

t_ctx *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta_absoluta_instrucciones, t_log *logger) {
    if (ruta_absoluta_instrucciones == NULL) {
        log_error(logger, "Ruta de instrucciones nula (pid %u)", pid);
        return NULL;
    }

    t_ctx *ctx = ctx_crear(pid);
    if (ctx == NULL) {
        log_error(logger, "No hay memoria para crear contexto (pid %u)", pid);
        return NULL;
    }

    if (ctx_cargar_instrucciones_desde_archivo(ctx, ruta_absoluta_instrucciones, logger) != 0) {
        ctx_destruir(ctx);
        return NULL;
    }

    km_log_instrucciones_contexto(ctx, logger);
    km_registrar_contexto(ctx, logger);
    log_info(logger,
             "## Contexto de ejecución creado: pid=%u, %u instrucciones, PC=%u",
             ctx->pid, ctx->cant_instrucciones, ctx->registros.PC);
    return ctx;
}

void km_destruir_contexto(uint32_t pid, t_log *logger) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_contextos);
    int idx = km_indice_por_pid(pid);
    t_ctx *ctx = NULL;
    if (idx >= 0) {
        ctx = list_remove(g_contextos, idx);
    }
    pthread_mutex_unlock(&g_mtx_contextos);

    if (ctx != NULL) {
        ctx_destruir(ctx);
        log_info(logger, "## Contexto de ejecución liberado: pid=%u", pid);
    }
}

t_ctx *km_procesar_solicitud_crear_contexto_desde_scheduler(uint32_t pid, const char *ruta_relativa_instrucciones,
                                                            configKernelMemory *cfg, t_log *logger) {
    if (cfg == NULL || ruta_relativa_instrucciones == NULL) {
        log_error(logger, "Solicitud crear contexto: argumentos inválidos");
        return NULL;
    }

    const char *base = cfg->scriptsBasepath;
    if (base == NULL || base[0] == '\0') {
        log_error(logger, "Falta SCRIPTS_BASEPATH en la configuración de Kernel Memory");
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

const char *km_fetch_instruccion_linea(uint32_t pid, uint32_t pc, t_log *logger) {
    t_ctx *ctx = km_obtener_contexto(pid);
    if (ctx == NULL) {
        log_error(logger, "FETCH: no existe contexto para pid=%u", pid);
        return NULL;
    }

    const char *linea = ctx_obtener_instruccion(ctx, pc);
    if (linea == NULL) {
        log_warning(logger, "FETCH: pid=%u PC=%u fuera de rango (cant=%u)", pid, pc, ctx->cant_instrucciones);
        return NULL;
    }

    log_info(logger, "## PID: %u - FETCH - Program Counter: %u - Instrucción: «%s»", pid, pc, linea);
    return linea;
}

/*void km_actualizar_contexto_desde_pcb(t_pcb *pcb, t_log *logger) {
    if (pcb == NULL) {
        return;
    }
    t_ctx *ctx = km_obtener_contexto(pcb->pid);
    if (ctx == NULL) {
        log_warning(logger, "PCB recibido desde CPU sin contexto registrado (pid=%u)", pcb->pid);
        return;
    }
    //ctx_actualizar_registros(ctx, pcb->registros);
    log_info(logger, "## Contexto pid=%u actualizado desde CPU (PC=%u)", pcb->pid, ctx->registros.PC);
}*/

bool km_actualizar_registros_contexto(uint32_t pid, t_registros regs, t_log *logger) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_contextos);
    int idx = km_indice_por_pid(pid);
    t_ctx *ctx = idx >= 0 ? list_get(g_contextos, idx) : NULL;
    if (ctx != NULL) {
        ctx->registros = regs;
    }
    pthread_mutex_unlock(&g_mtx_contextos);

    if (ctx == NULL) {
        log_warning(logger, "Actualizar registros: no existe contexto para pid=%u", pid);
        return false;
    }
    log_info(logger, "## Contexto actualizado: pid=%u PC=%u", pid, regs.PC);
    return true;
}

void km_set_instruction_delay_ms(uint32_t delay_ms) {
    g_instruction_delay_ms = delay_ms;
}

uint32_t km_get_instruction_delay_ms(void) {
    return g_instruction_delay_ms;
}
