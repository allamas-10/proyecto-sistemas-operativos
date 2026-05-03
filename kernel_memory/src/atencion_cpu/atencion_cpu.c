#include "atencion_cpu.h"

#include <commons/collections/list.h>

#include <pthread.h>
#include <stdlib.h>

static t_list *g_pcbs_desde_cpu = NULL;
static pthread_mutex_t g_mtx_pcbs_cpu = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t g_once_cpu = PTHREAD_ONCE_INIT;

static void km_atencion_cpu_inicializar_lista(void) {
    g_pcbs_desde_cpu = list_create();
}

void km_atencion_cpu_procesar_pcb(t_pcb *pcb, t_log *logger) {
    if (pcb == NULL) {
        return;
    }

    pthread_once(&g_once_cpu, km_atencion_cpu_inicializar_lista);

    pthread_mutex_lock(&g_mtx_pcbs_cpu);
    list_add(g_pcbs_desde_cpu, pcb);
    int n = list_size(g_pcbs_desde_cpu);
    pthread_mutex_unlock(&g_mtx_pcbs_cpu);

    log_info(logger,
             "## PCB recibido desde CPU y registrado: pid=%u estado=%d prioridad=%u (total en lista: %d)",
             pcb->pid, (int)pcb->estado, pcb->prioridad, n);
}
