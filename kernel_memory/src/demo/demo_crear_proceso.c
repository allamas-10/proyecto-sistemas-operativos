#include "demo_crear_proceso.h"

#include <utils/hello.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    t_log *logger;
    t_config *cfg;
    uint32_t pid;
    char *ruta_rel;
} km_demo_args_t;

static void *km_hilo_demo_crear_proceso(void *p) {
    km_demo_args_t *a = (km_demo_args_t *)p;
    if (a == NULL) {
        return NULL;
    }

    /* Dar tiempo a que el hilo aceptador esté escuchando. */
    usleep(500000);

    if (!config_has_property(a->cfg, "PORT")) {
        log_error(a->logger, "Demo: falta PORT en configuración");
        free(a->ruta_rel);
        free(a);
        return NULL;
    }

    int puerto = config_get_int_value(a->cfg, "PORT");
    char puerto_str[16];
    snprintf(puerto_str, sizeof(puerto_str), "%d", puerto);

    int fd = crear_conexion("127.0.0.1", puerto_str);
    if (fd < 0) {
        log_error(a->logger, "Demo: no se pudo conectar a 127.0.0.1:%s", puerto_str);
        free(a->ruta_rel);
        free(a);
        return NULL;
    }

    if (enviar_handshake(fd, OP_SCH) < 0) {
        log_error(a->logger, "Demo: handshake OP_SCH falló");
        close(fd);
        free(a->ruta_rel);
        free(a);
        return NULL;
    }

    if (enviar_crear_contexto_proceso(fd, a->pid, a->ruta_rel) != 0) {
        log_error(a->logger, "Demo: enviar_crear_contexto_proceso falló (pid=%u)", a->pid);
        close(fd);
        free(a->ruta_rel);
        free(a);
        return NULL;
    }

    log_info(a->logger,
             "## Demo: enviado OP_CREAR_CONTEXTO_PROCESO (pid=%u, ruta relativa=«%s»). Revisar logs del hilo "
             "servidor.",
             a->pid, a->ruta_rel);

    close(fd);
    free(a->ruta_rel);
    free(a);
    return NULL;
}

void km_demo_lanzar_cliente_crear_proceso(t_log *logger, t_config *cfg, uint32_t pid, const char *ruta_relativa) {
    if (logger == NULL || cfg == NULL || ruta_relativa == NULL) {
        return;
    }

    km_demo_args_t *a = malloc(sizeof(*a));
    if (a == NULL) {
        log_error(logger, "Demo: malloc args");
        return;
    }

    a->logger = logger;
    a->cfg = cfg;
    a->pid = pid;
    a->ruta_rel = strdup(ruta_relativa);
    if (a->ruta_rel == NULL) {
        log_error(logger, "Demo: strdup ruta");
        free(a);
        return;
    }

    pthread_t thr;
    if (pthread_create(&thr, NULL, km_hilo_demo_crear_proceso, a) != 0) {
        log_error(logger, "Demo: pthread_create falló");
        free(a->ruta_rel);
        free(a);
        return;
    }
    pthread_detach(thr);
    log_info(logger, "## Demo: hilo cliente lanzado (creará proceso pid=%u en ~0,5 s)", pid);
}
