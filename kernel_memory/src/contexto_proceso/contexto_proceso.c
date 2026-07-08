#include "contexto_proceso.h"

#include "memoria/km_memoria_fisica.h"
#include "memoria/km_segmentos.h"
#include "memoria/km_swap.h"

#include <commons/collections/list.h>

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define KM_LOG_PROCESOS_TERMINADOS "procesos_terminados.log"

static char g_ruta_log_procesos_terminados[PATH_MAX] = KM_LOG_PROCESOS_TERMINADOS;

static t_list *g_procesos = NULL;
static pthread_mutex_t g_mtx_procesos = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t g_once_procesos = PTHREAD_ONCE_INIT;
static uint32_t g_instruction_delay_ms = 0;

static void km_procesos_asegurar_lista(void) {
    g_procesos = list_create();
}

void km_contexto_inicializar_almacen(void) {
    pthread_once(&g_once_procesos, km_procesos_asegurar_lista);
    km_segmentos_init();
    km_memoria_fisica_init();
    km_swap_init();

    const char *cwd = getcwd(NULL, 0);
    if (cwd != NULL) {
        snprintf(g_ruta_log_procesos_terminados, sizeof(g_ruta_log_procesos_terminados),
                 "%s/%s", cwd, KM_LOG_PROCESOS_TERMINADOS);
        free((void *)cwd);
    }
}

void km_contexto_finalizar_almacen(void) {
    pthread_mutex_lock(&g_mtx_procesos);
    if (g_procesos != NULL) {
        while (!list_is_empty(g_procesos)) {
            t_proceso_km *proc = list_remove(g_procesos, 0);
            if (proc->contexto != NULL) {
                ctx_destruir(proc->contexto);
            }
            free(proc);
        }
        list_destroy(g_procesos);
        g_procesos = NULL;
    }
    pthread_mutex_unlock(&g_mtx_procesos);
}

static int km_indice_proceso_por_pid(uint32_t pid) {
    int cant = list_size(g_procesos);
    for (int i = 0; i < cant; i++) {
        t_proceso_km *p = list_get(g_procesos, i);
        if (p != NULL && p->pid == pid) {
            return i;
        }
    }
    return -1;
}

static t_proceso_km *km_crear_proceso_vacio(uint32_t pid) {
    t_proceso_km *proc = calloc(1, sizeof(t_proceso_km));
    if (proc == NULL) {
        return NULL;
    }
    proc->pid = pid;
    proc->cant_segmentos = 0;
    return proc;
}

static void km_registrar_proceso(t_proceso_km *proc, t_log *logger) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_procesos);
    int idx = km_indice_proceso_por_pid(proc->pid);
    if (idx >= 0) {
        log_warning(logger, "Reemplazando proceso existente para pid=%u", proc->pid);
        t_proceso_km *viejo = list_remove(g_procesos, idx);
        if (viejo->contexto != NULL) {
            ctx_destruir(viejo->contexto);
        }
        km_segmentos_liberar_proceso(viejo->pid, logger);
        free(viejo);
    }
    list_add(g_procesos, proc);
    pthread_mutex_unlock(&g_mtx_procesos);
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

t_proceso_km *km_obtener_proceso(uint32_t pid) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_procesos);
    int idx = km_indice_proceso_por_pid(pid);
    t_proceso_km *proc = idx >= 0 ? list_get(g_procesos, idx) : NULL;
    pthread_mutex_unlock(&g_mtx_procesos);
    return proc;
}

t_ctx *km_obtener_contexto(uint32_t pid) {
    t_proceso_km *proc = km_obtener_proceso(pid);
    return proc != NULL ? proc->contexto : NULL;
}

t_proceso_km *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta_absoluta_instrucciones,
                                                   t_log *logger) {
    if (ruta_absoluta_instrucciones == NULL) {
        log_error(logger, "Ruta de instrucciones nula (pid %u)", pid);
        return NULL;
    }

    t_proceso_km *proc = km_crear_proceso_vacio(pid);
    if (proc == NULL) {
        log_error(logger, "No hay memoria para crear proceso (pid %u)", pid);
        return NULL;
    }

    proc->contexto = ctx_crear(pid);
    if (proc->contexto == NULL) {
        free(proc);
        log_error(logger, "No hay memoria para crear contexto (pid %u)", pid);
        return NULL;
    }

    if (ctx_cargar_instrucciones_desde_archivo(proc->contexto, ruta_absoluta_instrucciones, logger) != 0) {
        ctx_destruir(proc->contexto);
        free(proc);
        return NULL;
    }

    km_log_instrucciones_contexto(proc->contexto, logger);
    km_registrar_proceso(proc, logger);
    log_info(logger, "## PID: %u - Proceso Creado", proc->pid);
    log_info(logger,
             "## Proceso pid=%u: %u instrucciones, PC=%u, segmentos=%u",
             proc->pid, proc->contexto->cant_instrucciones, proc->contexto->registros.PC,
             proc->cant_segmentos);
    return proc;
}

void km_destruir_contexto(uint32_t pid, t_log *logger) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_procesos);
    int idx = km_indice_proceso_por_pid(pid);
    t_proceso_km *proc = NULL;
    if (idx >= 0) {
        proc = list_remove(g_procesos, idx);
    }
    pthread_mutex_unlock(&g_mtx_procesos);

    if (proc != NULL) {
        km_segmentos_liberar_proceso(pid, logger);
        if (proc->contexto != NULL) {
            ctx_destruir(proc->contexto);
        }
        free(proc);
        log_info(logger, "## Contexto de ejecución liberado: pid=%u", pid);
    }
}

t_proceso_km *km_procesar_solicitud_crear_contexto_desde_scheduler(uint32_t pid,
                                                                    const char *ruta_relativa_instrucciones,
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
    int n = snprintf(abs, sizeof(abs), "%s%s%s", base, base_termina_en_slash ? "" : "/",
                     ruta_relativa_instrucciones);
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

    log_info(logger, "## PID: %u - Obtener instrucción: %u - Instrucción: %s", pid, pc, linea);
    return linea;
}

bool km_actualizar_registros_contexto(uint32_t pid, t_registros regs, t_log *logger) {
    km_contexto_inicializar_almacen();

    pthread_mutex_lock(&g_mtx_procesos);
    int idx = km_indice_proceso_por_pid(pid);
    t_proceso_km *proc = idx >= 0 ? list_get(g_procesos, idx) : NULL;
    if (proc != NULL && proc->contexto != NULL) {
        proc->contexto->registros = regs;
    }
    pthread_mutex_unlock(&g_mtx_procesos);

    if (proc == NULL || proc->contexto == NULL) {
        log_warning(logger, "Actualizar registros: no existe contexto para pid=%u", pid);
        return false;
    }
    log_info(logger, "## Contexto actualizado: pid=%u PC=%u segmentos=%u", pid, regs.PC, proc->cant_segmentos);
    return true;
}

bool km_proceso_registrar_segmento(uint32_t pid, uint32_t id_segmento, uint32_t base_fisica,
                                    uint32_t tam, uint32_t segment_max_size, t_log *logger) {
    t_proceso_km *proc = km_obtener_proceso(pid);
    if (proc == NULL) {
        log_error(logger, "MEM_ALLOC: no existe proceso pid=%u", pid);
        return false;
    }

    if (tam == 0 || tam > segment_max_size) {
        log_error(logger, "MEM_ALLOC: tamaño inválido %u (max=%u) pid=%u", tam, segment_max_size, pid);
        return false;
    }

    uint32_t dir_logica = km_segmentos_crear(pid, id_segmento, tam, base_fisica, segment_max_size, logger);
    if (dir_logica == UINT32_MAX) {
        return false;
    }

    pthread_mutex_lock(&g_mtx_procesos);
    proc->cant_segmentos = km_segmentos_cantidad(pid);
    pthread_mutex_unlock(&g_mtx_procesos);

    log_info(logger, "## Proceso pid=%u: segmento %u alojado en dir_logica=%u (total segmentos=%u)",
             pid, id_segmento, dir_logica, proc->cant_segmentos);
    return true;
}

bool km_proceso_liberar_segmento(uint32_t pid, uint32_t id_segmento, const char *estrategia,
                                  t_log *logger, bool liberar_fisica) {
    (void)estrategia;

    uint32_t base = 0;
    uint32_t tam = 0;
    if (km_segmentos_liberar(pid, id_segmento, &base, &tam, logger) != 0) {
        return false;
    }

    if (liberar_fisica) {
        km_memoria_fisica_liberar(base, tam, logger);
    }

    t_proceso_km *proc = km_obtener_proceso(pid);
    if (proc != NULL) {
        proc->cant_segmentos = km_segmentos_cantidad(pid);
    }
    return true;
}

static void liberar_rango_fisico(uint32_t base, uint32_t tam, void *ud) {
    t_log *logger = ud;
    km_memoria_fisica_liberar(base, tam, logger);
}

typedef struct {
    FILE *archivo;
    uint32_t segment_max_size;
} t_ctx_dump_segmentos;

static void dump_segmento_cb(const t_info_segmento *info, void *ud) {
    t_ctx_dump_segmentos *ctx = ud;
    if (ctx == NULL || ctx->archivo == NULL || info == NULL) {
        return;
    }
    uint32_t dir_logica = info->id_segmento * ctx->segment_max_size;
    fprintf(ctx->archivo,
            "    Segmento %u: tam=%u base_fisica=%u dir_logica=%u rango_fisico=[%u..%u)\n",
            info->id_segmento, info->limite, info->base_fisica, dir_logica,
            info->base_fisica, info->base_fisica + info->limite);
}

static void km_guardar_estado_final_en_archivo(t_proceso_km *proc, configKernelMemory *cfg,
                                                t_log *logger) {
    if (proc == NULL || proc->contexto == NULL) {
        return;
    }

    FILE *archivo = fopen(g_ruta_log_procesos_terminados, "a");
    if (archivo == NULL) {
        log_error(logger, "No se pudo abrir %s para guardar estado final del pid=%u",
                  g_ruta_log_procesos_terminados, proc->pid);
        return;
    }

    time_t ahora = time(NULL);
    struct tm *tm_info = localtime(&ahora);
    char timestamp[32] = "desconocido";
    if (tm_info != NULL) {
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", tm_info);
    }

    t_registros *r = &proc->contexto->registros;
    fprintf(archivo, "========================================\n");
    fprintf(archivo, "PROCESO TERMINADO\n");
    fprintf(archivo, "Timestamp   : %s\n", timestamp);
    fprintf(archivo, "PID         : %u\n", proc->pid);
    fprintf(archivo, "Estado      : FINALIZADO (SUCCESS)\n");
    fprintf(archivo, "Instrucciones cargadas: %u\n", proc->contexto->cant_instrucciones);
    fprintf(archivo, "Registros finales:\n");
    fprintf(archivo, "  PC=%u AX=%u BX=%u CX=%u DX=%u\n", r->PC, r->AX, r->BX, r->CX, r->DX);
    fprintf(archivo, "  EAX=%u EBX=%u ECX=%u EDX=%u SI=%u DI=%u\n",
            r->EAX, r->EBX, r->ECX, r->EDX, r->SI, r->DI);
    fprintf(archivo, "Segmentos (%u):\n", proc->cant_segmentos);

    t_ctx_dump_segmentos ctx_dump = {
        .archivo = archivo,
        .segment_max_size = cfg != NULL ? cfg->segmentMaxSize : 0,
    };
    km_segmentos_por_cada(proc->pid, dump_segmento_cb, &ctx_dump);
    fprintf(archivo, "========================================\n\n");
    fclose(archivo);

    log_info(logger, "## PID: %u - Estado final guardado en %s", proc->pid,
             g_ruta_log_procesos_terminados);
}

void km_proceso_finalizar(uint32_t pid, configKernelMemory *cfg, t_log *logger) {
    t_proceso_km *proc = km_obtener_proceso(pid);
    if (proc == NULL) {
        return;
    }

    km_guardar_estado_final_en_archivo(proc, cfg, logger);
    km_segmentos_liberar_proceso_fisico(pid, logger, liberar_rango_fisico, logger);
    km_destruir_contexto(pid, logger);
}

uint32_t km_proceso_dir_logica_segmento(uint32_t pid, uint32_t id_segmento, uint32_t segment_max_size) {
    return km_segmentos_dir_logica(pid, id_segmento, segment_max_size);
}

void km_set_instruction_delay_ms(uint32_t delay_ms) {
    g_instruction_delay_ms = delay_ms;
}

uint32_t km_get_instruction_delay_ms(void) {
    return g_instruction_delay_ms;
}
